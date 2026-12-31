#pragma once
#include "game.hpp"
#include "assets.hpp"
#include "traffic.hpp"
#include <memory>

class World {
    struct Data;
    std::unique_ptr<Data> data;
public:
    World(const Map& map,const Assets& assets,bool compatibility=false);
    ~World();
    World(const World&)=delete;
    bool cockpit() const;
    void changeCamera();
    void resetCamera();
    void look(Vector2 movement,float zoom);
    float viewHeading(float busYaw) const;
    void draw(const Trip& trip,const Traffic& traffic,float dt,float viewDistance,Font signFont,bool highQuality);
};
