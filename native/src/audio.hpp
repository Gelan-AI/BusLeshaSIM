#pragma once
#include "assets.hpp"
#include "traffic.hpp"
#include <array>
#include <deque>
#include <unordered_map>

class GameAudio {
public:
    explicit GameAudio(const Assets& assets);
    ~GameAudio();
    bool muted() const { return silent; }
    void toggleMute();
    void update(const Trip* trip,const Traffic* traffic,bool active);
    void reset();
    void message(const std::string& phrase,const std::string& stop={});
    void doors(bool open);
private:
    AudioStream engine{};
    bool valid{},silent{},paused{};
    float crank{}, hum{}, sirenPhase{}, sirenWail{}, noise{}, filtered{}, tire{}, impact{}, impactStrength{}, air{};
    std::array<float,3> hornPhase{}, hornLevel{};
    unsigned seed=0x518a9c3;
    unsigned lastCrash{};
    std::array<short,1024> waveform{};
    std::unordered_map<std::string,Sound> speech;
    std::deque<std::string> waiting;
    const Sound* current{};
    void enqueue(const std::string& key);
};
