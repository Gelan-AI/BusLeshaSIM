#pragma once
#include "game.hpp"
#include <cstdint>
#include <deque>
#include <span>
#include <unordered_map>

enum class VehicleKind { Hatchback, Sedan, Crossover, Van, Truck, CityBus, Motorcycle, Patrol,
                         Wagon, Coupe, Pickup, Minibus, Taxi, Ambulance, Flatbed, Count };
struct VehicleSpec { float length, width, height, mass, speed; };
const VehicleSpec& vehicleSpec(VehicleKind kind);
struct Vehicle {
    VehicleKind kind{};
    Color paint{};
    Point position{}, slide{}, momentum{};
    float yaw{}, speed{}, progress{}, wanted{}, spin{}, damage{}, spinVelocity{};
    float roll{}, rollSpeed{}, detachedTime{}, hornTime{}, hornCooldown{}, waitBehind{};
    std::array<float,4> dents{};
    bool detached{};
    int direction{1};
    const Feature* road{};
    float roadStart{}, roadLength{};
    bool braking{};
    bool patrol() const { return kind==VehicleKind::Patrol; }
};
struct Body { Point position; float yaw, halfWidth, halfLength; };
struct Contact { Point normal; float overlap{}; Point point{}; };
Contact overlap(Body a,Body b);
void vehicleImpact(Vehicle& car,Point impulse,Point point);
void updateWreck(Vehicle& car,float dt);
void updateHorn(Vehicle& car,bool blocked,float dt);
struct Crash {
    unsigned id{};
    float force{};
    bool traffic{};
};

class Traffic {
public:
    enum class Police { None, EnRoute, Following };
    Traffic(const Map& map,const Route& route);
    void update(Trip& trip,float dt);
    std::span<const Vehicle> all() const { return vehicles; }
    Police police() const {return policeState;}
    float eta() const {return responseTime;}
    float siren(Point ear) const;
    std::array<float,3> horns(Point ear) const;
    const Crash& latestCrash()const{return recent;}
private:
    const Map& map_;
    const Route& route_;
    std::vector<Vehicle> vehicles;
    std::unordered_map<std::uint64_t,std::vector<const Feature*>> staticCells;
    std::vector<const Feature*> crossingRoads;
    std::vector<const Feature*> nearbyBuildings;
    std::deque<Point> history, pursuit;
    std::uint32_t pattern{};
    Crash recent{};
    float incidentCooldown{},crossingTimer{}, responseTime{},stopTime{};
    Police policeState=Police::None;
    Point lastCheck{1e6f,1e6f};
    unsigned serial{};
    void seedTraffic(float progress);
    float random();
    void spawn(float progress,int direction);
    void spawnCrossing(const Trip& trip);
    void position(Vehicle& car) const;
    void move(Vehicle& car,const Trip& trip,float dt);
    void patrol(const Trip& trip,float dt);
    void obstacles(Trip& trip);
    void wreckContacts();
    bool resolve(Trip& trip, Body other, Vehicle* vehicle);
};
