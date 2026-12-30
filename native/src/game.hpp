#pragma once
#include "raylib.h"
#include <cstdint>
#include <span>
#include <string>
#include <vector>

struct Point {
    float x{}, z{};
    Point operator+(Point b) const { return {x+b.x,z+b.z}; }
    Point operator-(Point b) const { return {x-b.x,z-b.z}; }
    Point operator*(float s) const { return {x*s,z*s}; }
};
float length(Point v);
float dot(Point a, Point b);
Point unit(Point v);
Point rightOf(Point v);
float angleDiff(float from, float to);
struct Bounds {
    float left{}, top{}, right{}, bottom{};
    bool touches(Bounds b) const;
    bool contains(Point p) const;
};

struct Feature {
    std::uint8_t kind{}, detail{};
    float height{};
    std::vector<Point> points;
    Bounds bounds{};
};

struct Stop {
    std::string name;
    float at{};
    Point road{}, platform{};
};
struct Street { float at{}; std::string name; };
struct Route {
    std::string number, start, end, description;
    std::vector<Point> shape;
    std::vector<Stop> stops;
    std::vector<Street> streets;
    std::vector<float> distances;
    Bounds bounds{};
    std::size_t segment(float distance) const;
    Point point(float at) const;
    float heading(float at, float smoothing = 5) const;
    float nearest(Point point, float near, float range) const;
    std::string street(float at) const;
};
struct Label { std::string name; Point point; };
struct Terrain {
    int x{},z{},step{},width{},height{};
    std::vector<std::int16_t> samples;
    float at(Point p) const;
};
struct Map {
    Terrain terrain;
    std::vector<Feature> land, water, roads, localLand, localWater, localRoads, buildings, props;
    std::vector<Label> labels;
    std::vector<Route> routes;
    explicit Map(std::span<const unsigned char> bytes);
};

struct Bus {
    const char* name;
    const char* type;
    const char* photo;
    float length, topSpeed, engine;
    int capacity;
    Color paint, roof, accent;
};
extern const Bus buses[3];
struct Inputs { bool gas{}, brake{}; int steer{}; };

class Trip {
public:
    const Route& route;
    const Bus& bus;
    Point position{};
    float yaw{}, speed{}, progress{}, elapsed{}, lane{}, doorAnimation{};
    float damage{},shake{},collisionYaw{};
    Point slideVelocity{},collisionOffset{};
    int index{}, passengers{}, transported{}, boarded{};
    bool doors{}, ready{}, parked{true}, finished{}, assist{true}, missed{};
    int remainingOff{},remainingOn{}, totalOff{},totalOn{};
    float exchangeTimer{};
    bool exchanging{};
    Trip(const Route& r,const Bus& b,bool assistMode);
    void update(float dt,Inputs inputs);
    const Stop& stop() const;
    float remaining() const;
    bool atStop() const;
    int queued() const;
    int alightCount() const;
    std::string toggleDoors();
    bool recover();
    void applyContact(Point correction,Point deltaV,float spin);
};
