#pragma once
#include "assets.hpp"
#include <array>

class Passengers {
    struct Person {
        Mesh mesh{};
        Texture2D texture{};
    };
    std::array<Person,10> people{};
public:
    explicit Passengers(const Assets& assets);
    ~Passengers();
    Passengers(const Passengers&) = delete;
    Passengers& operator=(const Passengers&) = delete;
    void draw(int style, Material& material, Matrix transform) const;
};
