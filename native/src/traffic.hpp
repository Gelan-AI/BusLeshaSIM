#pragma once
#include "game.hpp"
#include <cstdint>
#include <algorithm>
#include <deque>
#include <span>
#include <optional>
#include <unordered_map>

enum class VehicleKind { Hatchback, Sedan, Crossover, Van, Truck, CityBus, Motorcycle, Patrol,
                         Wagon, Coupe, Pickup, Minibus, Taxi, Ambulance, Flatbed, FireEngine, Count };
struct VehicleSpec { float length, width, height, mass, speed; };
const VehicleSpec& vehicleSpec(VehicleKind kind);
struct TrafficModel { const char* name; VehicleKind kind; VehicleSpec sizes; };
std::span<const TrafficModel> trafficModels();
struct Vehicle {
    VehicleKind kind{};
    int model=-1;
    Color paint{};
    Point position{}, slide{}, momentum{};
    float yaw{}, speed{}, progress{}, wanted{}, spin{}, damage{}, spinVelocity{};
    float roll{}, rollSpeed{}, detachedTime{}, hornTime{}, hornCooldown{}, waitBehind{};
    float laneOffset{},pursuitDelay{},blockYaw{};
    int tactic{};
    Point blockPoint{};
    std::array<float,4> dents{};
    bool detached{};
    unsigned audioId{};
    int direction{1},roadClass{2};
    const Feature* road{};
    float roadStart{}, roadLength{};
    float departure{};
    Point departureTarget{};
    bool braking{},contraflow{},yielding{},keepLaneOnYield{};
    float passEnd{},passCooldown{},bypassOffset{};
    float sinceBusContact=2.f;
    float chaseFlash{},chaseEventDelay{};
    bool patrol() const { return kind==VehicleKind::Patrol; }
    bool emergency() const { return kind==VehicleKind::Ambulance||kind==VehicleKind::FireEngine; }
};
const VehicleSpec& vehicleSpec(const Vehicle& car);
struct Body { Point position; float yaw, halfWidth, halfLength; };
struct ElectricVehicle {
    const ElectricService* service{};
    Body body{};
    float progress{},speed{},layover{};
    bool inService=true;
    bool tram() const { return service->tram; }
};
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

struct Crossing {
    Point center,along;
    float halfWidth{},phase{};
    bool controlled{};
    bool pedestrian=true;
    float stopOffset=2.35f;
    bool red(float time) const;
    bool walk(float time) const;
};
struct PropMotion { Point displacement{},velocity{}; float yaw{}, tilt{}, angularSpeed{}; };
bool movableProp(const Feature& feature);
enum class StreetActivity { Walk, Talk, Phone, Carry, Smoke, Dance, Sit, Lean, Photo, Umbrella, Breakdance };
enum class WalkPhase { AlongPath, Approach, Cross, Leave };
struct StreetPerson {
    Point position{},curb{},finish{},exit{},velocity{};
    float yaw{},step{},down{};
    unsigned style{};
    std::size_t crossing{};
    WalkPhase phase{};
    StreetActivity activity{};
    bool dog{};
    float idleTime{};
};
enum class Violation { None, Collision, Pedestrian, RedLight };
struct TrafficNoise {
    float horn{},siren{},pitch{},phase{};
    unsigned id{};
    float pan{};
};
struct PoliceOfficer {
    Point position{};
    float yaw{},step{};
    bool writing{};
};

class World;

class Traffic {
public:
    enum class Police { None, EnRoute, Following, Checking };
    static constexpr unsigned pursuitThreshold=3, loudspeakerThreshold=5, blockThreshold=6;
    static constexpr unsigned closeBlockThreshold=10, chaseFireThreshold=11, helicopterThreshold=16;
    static constexpr unsigned patrolLimit=7;
    static constexpr float patrolWreckLifetime=18.f;
    Traffic(const Map& map,const Route& route);
    void relocate(const Trip& trip);
    void update(Trip& trip,float dt,const World* world=nullptr);
    std::span<const Vehicle> all() const { return vehicles; }
    std::span<const ElectricVehicle> electric() const { return electricVehicles; }
    Police police() const {return policeState;}
    unsigned activePatrols() const;
    static constexpr unsigned patrolsFor(unsigned violations) {
        return violations<pursuitThreshold?0:std::min(patrolLimit,violations-pursuitThreshold+1);
    }
    const std::optional<Point>& helicopter() const { return airSupport; }
    float eta() const {return responseTime;}
    std::span<const Crossing> crossings() const { return crosswalks; }
    const Crossing* approachingSignal(const Trip& trip) const;
    std::span<const StreetPerson> people() const { return pedestrians; }
    bool onCarriageway(Point point) const;
    const PropMotion* propMotion(const Feature* feature) const;
    Point stopFootway(const Trip& trip,Point desired) const;
    std::size_t audible(Point ear,std::span<TrafficNoise> output,float listenerHeading=0.f) const;
    unsigned violations() const { return citationCount; }
    unsigned lastFine() const {return fine;}
    unsigned tickets() const {return ticketCount;}
    const PoliceOfficer* officer() const {return inspection?&inspection->officer:nullptr;}
    unsigned inspectionCar() const {return inspection?inspection->patrol:0u;}
    Violation latestViolation() const { return citation; }
    const Crash& latestCrash()const{return recent;}
private:
    const Map& map_;
    const Route& route_;
    std::vector<Vehicle> vehicles;
    std::vector<ElectricVehicle> electricVehicles;
    void updateElectric(const Trip& trip,float dt);
    std::unordered_map<std::uint64_t,std::vector<const Feature*>> staticCells;
    struct WalkSpan { Point a,b; float halfWidth{}; int kind{}; bool elevated{}; };
    struct StreetCell { std::vector<WalkSpan> roads, paths; };
    std::unordered_map<std::uint64_t,StreetCell> pedestrianCells;
    std::vector<const Feature*> crossingRoads;
    std::vector<const Feature*> nearbyBuildings;
    std::unordered_map<const Feature*,PropMotion> movedProps;
    std::deque<Point> history, pursuit;
    std::vector<Crossing> crosswalks;
    std::vector<StreetPerson> pedestrians;
    std::optional<Point> previousNose;
    float peopleTimer{};
    unsigned nextVehicleId{},citationCount{};
    unsigned fine{},ticketCount{};
    Violation citation=Violation::None;
    void cite(Violation reason);
    void checkSignals(const Trip& trip,float dt);
    void updatePeople(const Trip& trip,float dt);
    void spawnPedestrians(const Trip& trip,int walkers,float nearDistance);
    bool clearFootpath(Point a,Point b) const;
    int roadKind(Point p,Point tangent) const;
    bool bypassShoulder(Vehicle& car,const Trip& trip,Point center,Point forward,float& target);
    std::uint32_t pattern{};
    Crash recent{};
    float incidentCooldown{},crossingTimer{}, responseTime{},stopTime{};
    Police policeState=Police::None;
    struct Inspection {
        PoliceOfficer officer;
        std::array<Point,4> walk{};
        Point busPosition{};
        unsigned patrol{};
        int next{},last{};
        float paperwork{},walkingSpeed{1.8f};
        bool returning{};
    };
    std::optional<Inspection> inspection;
    std::optional<Point> airSupport;
    Point lastCheck{1e6f,1e6f}, lastPlayer{1e6f,1e6f};
    unsigned serial{};
    void seedTraffic(float progress);
    float random();
    void spawn(float progress,int direction,const Trip* avoid=nullptr);
    void spawnCrossing(const Trip& trip);
    void position(Vehicle& car,float dt=0.f) const;
    void move(Vehicle& car,const Trip& trip,float dt);
    void patrol(const Trip& trip,float dt);
    std::optional<Point> roadside(const Trip& trip) const;
    void startInspection(const Trip& trip,const Vehicle& car);
    void updateInspection(const Trip& trip,float dt);
    void obstacles(Trip& trip);
    void wreckContacts();
    bool resolve(Trip& trip, Body other, Vehicle* vehicle);
};
