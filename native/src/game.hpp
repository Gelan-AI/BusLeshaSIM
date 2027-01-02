#pragma once
#include "raylib.h"
#include <array>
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
inline constexpr std::array<float,7> roadWidths{1.4f,5.4f,7.3f,9.3f,13.2f,16.3f,4.f};
constexpr int lanesPerDirection(int kind) { return kind>=4&&kind<=5?2:1; }
constexpr float laneWidth(int kind) { return roadWidths[kind]/(2.f*lanesPerDirection(kind)); }

struct Stop {
    std::string name;
    float at{};
    Point road{}, platform{};
    Point shelter(Point forward) const;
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
    Route reversed() const;
};
inline constexpr float trolleyLane=1.8f, contactWireHeight=5.45f;
struct ElectricService { Route path; bool tram{}; };
struct MappedSignal { Point center,along; float halfWidth{},phase{},stopOffset{}; };
struct Label { std::string name; Point point; };
struct StreetSign {
    std::string name;
    Point point;
    float yaw{},height{},width{3.f};
    bool mounted{};
    std::uint8_t theme{};
};
struct Terrain {
    int x{},z{},step{},width{},height{};
    std::vector<std::int16_t> samples;
    float at(Point p) const;
};
struct Map {
    Terrain terrain;
    std::vector<Feature> land, water, roads, localLand, localWater, localRoads, buildings, props;
    std::vector<Feature> walkways, grounds, extraRoads;
    std::vector<Label> labels,cityStops;
    std::vector<StreetSign> signs;
    std::vector<Route> routes;
    std::vector<Feature> rails, trolleyWires;
    std::vector<ElectricService> electricServices;
    std::vector<MappedSignal> signals;
    void loadSignals(std::span<const unsigned char> bytes);
    void loadElectric(std::span<const unsigned char> bytes);
    explicit Map(std::span<const unsigned char> bytes);
};
enum class DayPhase { Day, Evening, Night };

enum class BusBody { Standard, LiazClassic, PazClassic, Minibus };
struct Bus {
    const char* name;
    const char* type;
    const char* photo;
    float length, width, height, wheelbase, rearAxle, frontSection, topSpeed, engine, mass;
    int capacity;
    Color paint, roof, accent;
    BusBody body{};
    bool articulated() const { return frontSection>0; }
    float cabLength() const { return articulated()?frontSection:length; }
    float trailerLength() const { return length-cabLength(); }
};
extern const std::array<Bus,26> buses;
int doorBayCount(float length);
float doorBayCenter(float length,int bay);
bool doorBay(float length,bool cab,bool tail,int bay);
float frontDoorWidth(float cabLength);
struct Inputs { bool gas{}, brake{}; float steer{}; bool reverseRequest{}; float wet{}; };

struct RiderWalk {
    Point inside, door, shelter, street, platform;
    float start{}, duration{};
    int style{};
    bool leaving{}, counted{};
};


class Trip {
public:
    const Route& route;
    const Bus& bus;
    Point position{};
    float yaw{}, trailerYaw{}, speed{}, steering{}, progress{}, elapsed{}, doorAnimation{};
    float damage{},shake{},collisionYaw{},routeOffset{};
    float lateralSpeed{},directionHold{},height{},verticalSpeed{};
    float tireSlip{},roll{},rollSpeed{};
    bool tipped{};
    bool elevated{},falling{},heightKnown{},headlights{},horn{};
    std::vector<RiderWalk> riders;
    std::array<float,4> dents{},tailDents{};
    Point slideVelocity{};
    int index{}, passengers{}, transported{}, boarded{};
    bool doors{}, ready{}, parked{true}, finished{}, reverse{}, missed{};
    int remainingOff{},remainingOn{}, totalOff{},totalOn{};
    bool exchanging{};
    Trip(const Route& r,const Bus& b);
    void update(float dt,Inputs inputs);
    const Stop& stop() const;
    float remaining() const;
    float signedSpeed() const { return reverse?-speed:speed; }
    float limit() const;
    Point hitch() const;
    Point trailerPosition() const;
    bool atStop() const;
    int queued() const;
    int alightCount() const;
    std::string toggleDoors(std::span<const Point> waiting={},std::span<const Point> exits={});
    Point waitingRider(int i) const;
    float approachRemaining(int i) const;
    bool recover();
    bool skipTo(int stopIndex);
    float ice() const;
    bool righting() const { return recoveryTime>0.f; }
    bool rightBus();
    void applyContact(Point correction,Point deltaV,float spin);
private:
    Point lastProjection{};
    float timeNearStop{},recoveryTime{},recoveryRoll{},recoveryTrailerAngle{};
    void updateNavigation();
};
