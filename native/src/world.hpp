#pragma once
#include "game.hpp"
#include "assets.hpp"
#include "traffic.hpp"
#include <memory>

class World {
    struct Data;
    std::unique_ptr<Data> data;
public:
    World(const Map& map,const Assets& assets,bool compatibility=false,bool basic=false);
    ~World();
    World(const World&)=delete;
    bool cockpit() const;
    bool basicGraphics() const;
    void changeCamera();
    void resetCamera();
    void look(Vector2 movement,float zoom);
    float viewHeading(float busYaw) const;
    Camera3D prepareView(const Trip& trip,float dt);
    float surfaceHeight(Point point,bool allowDeck) const;
    void resetSnowbanks();
    void applySnowResistance(Trip& trip);
    void followRoadHeight(Trip& trip,float dt) const;
    void drawBusPreview(RenderTexture2D target,const Route& route,std::size_t model);
    void draw(const Trip& trip,const Traffic& traffic,float dt,float viewDistance,Font signFont,bool highQuality,float rain=0.f,DayPhase phase=DayPhase::Day,bool winter=false);
};
