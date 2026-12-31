#pragma once
#include "game.hpp"
#include <cstdint>
#include <span>

enum class Ground : std::uint8_t { Grass, Park, Industrial, Asphalt, Sidewalk, Rail, Water, Rubber };
class GroundMask {
public:
    static constexpr int resolution=768;
    explicit GroundMask(Bounds bounds);
    void polygon(std::span<const Point> vertices,Ground material);
    void road(Point a,Point b,float halfWidth,Ground material);
    const std::vector<std::uint8_t>& bytes() const { return pixels; }
private:
    Bounds extent;
    std::vector<std::uint8_t> pixels;
};
