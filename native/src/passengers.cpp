#include "passengers.hpp"
#include <cstdint>
#include <cstring>
#include <stdexcept>

Passengers::Passengers(const Assets& assets) {
    // Each dressed model stores XYZ, smooth normal, UV and a 16-bit triangle list.
    const auto data=assets.read("commuters.bin");
    std::size_t offset=0;
    auto read=[&](void* target,std::size_t size) {
        if(size>data.size()-offset)throw std::runtime_error("Incomplete passenger mesh");
        std::memcpy(target,data.data()+offset,size);
        offset+=size;
    };
    for(std::size_t i=0;i<people.size();++i) {
        auto& person=people[i];
        auto& mesh=person.mesh;
        std::uint32_t count,indices;
        read(&count,4);
        read(&indices,4);
        if(!count||count>65535||indices%3||indices>500000)throw std::runtime_error("Invalid passenger mesh");
        mesh.vertexCount=count;
        mesh.triangleCount=indices/3;
        mesh.vertices=static_cast<float*>(MemAlloc(count*3*sizeof(float)));
        mesh.normals=static_cast<float*>(MemAlloc(count*3*sizeof(float)));
        mesh.texcoords=static_cast<float*>(MemAlloc(count*2*sizeof(float)));
        mesh.indices=static_cast<unsigned short*>(MemAlloc(indices*sizeof(unsigned short)));
        for(unsigned j=0;j<count;++j) {
            read(mesh.vertices+3*j,3*sizeof(float));
            read(mesh.normals+3*j,3*sizeof(float));
            read(mesh.texcoords+2*j,2*sizeof(float));
        }
        read(mesh.indices,indices*sizeof(unsigned short));
        UploadMesh(&mesh,false);
        person.texture=assets.texture("person"+std::to_string(i)+".png");
        GenTextureMipmaps(&person.texture);
        SetTextureFilter(person.texture,TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(person.texture,TEXTURE_WRAP_CLAMP);
    }
}

Passengers::~Passengers() {
    for(auto& person:people) {
        UnloadMesh(person.mesh);
        UnloadTexture(person.texture);
    }
}

void Passengers::draw(int style,Material& material,Matrix transform) const {
    const auto& person=people[style%people.size()];
    auto& diffuse=material.maps[MATERIAL_MAP_DIFFUSE];
    const auto old=diffuse.texture;
    diffuse.texture=person.texture;
    DrawMesh(person.mesh,material,transform);
    diffuse.texture=old;
}
