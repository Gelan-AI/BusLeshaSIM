#pragma once
#include "raylib.h"
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

class Assets {
    std::filesystem::path directory;
    std::unordered_map<std::string,std::span<const unsigned char>> embedded;
public:
    explicit Assets(std::filesystem::path fallback);
    std::vector<unsigned char> read(const std::string& name)const;
    Texture2D texture(const std::string& name)const;
    Font font(const std::string& name,int size,int* codepoints,int count)const;
};

std::span<const unsigned char> embeddedAssets();
