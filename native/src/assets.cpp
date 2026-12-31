#include "assets.hpp"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

Assets::Assets(std::filesystem::path fallback):directory(std::move(fallback)) {
    const auto payload=embeddedAssets();
    if(payload.empty())return;
    if(payload.size()<8||std::memcmp(payload.data(),"NKZA",4)!=0)throw std::runtime_error("Invalid built-in assets.");
    std::size_t offset=4;
    auto readLength=[&] {
        if(offset+4>payload.size())throw std::runtime_error("Incomplete built-in assets.");
        std::uint32_t value{};
        std::memcpy(&value,payload.data()+offset,4);offset+=4;
        return std::size_t(value);
    };
    auto count=readLength();
    if(count>512)throw std::runtime_error("Invalid built-in asset count.");
    for(std::size_t i=0;i<count;i++) {
        const auto n=readLength(),size=readLength();
        if(n>128||offset+n+size>payload.size())throw std::runtime_error("Invalid built-in asset entry.");
        std::string name(reinterpret_cast<const char*>(payload.data()+offset),n);
        offset+=n;
        embedded.emplace(std::move(name),payload.subspan(offset,size));
        offset+=size;
    }
}
std::vector<unsigned char> Assets::read(const std::string& name) const {
    if(const auto found=embedded.find(name);found!=embedded.end())return {found->second.begin(),found->second.end()};
    std::ifstream input(directory/name,std::ios::binary|std::ios::ate);
    if(!input)throw std::runtime_error("Asset could not be opened: "+name);
    const auto size=input.tellg();
    if(size<0||size>64*1024*1024)throw std::runtime_error("Invalid asset size: "+name);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(bytes.data()),size))throw std::runtime_error("Incomplete asset: "+name);
    return bytes;
}
Texture2D Assets::texture(const std::string& name)const {
    const auto bytes=read(name);
    const auto extension=std::filesystem::path(name).extension().string();
    auto image=LoadImageFromMemory(extension.c_str(),bytes.data(),static_cast<int>(bytes.size()));
    const auto texture=LoadTextureFromImage(image);
    UnloadImage(image);
    return texture;
}
Font Assets::font(const std::string& name,int size,int* codepoints,int count)const {
    const auto bytes=read(name);
    return LoadFontFromMemory(".ttf",bytes.data(),static_cast<int>(bytes.size()),size,codepoints,count);
}
