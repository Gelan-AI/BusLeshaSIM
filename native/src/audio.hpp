#pragma once
#include "assets.hpp"
#include "traffic.hpp"
#include <array>
#include <deque>
#include <unordered_map>

class GameAudio {
public:
    explicit GameAudio(const Assets& assets,bool disabled=false);
    ~GameAudio();
    bool muted() const { return silent; }
    void toggleMute();
    void update(const Trip* trip,const Traffic* traffic,bool driving,bool allowSpeech,float rain,float listenerHeading);
    void reset();
    void message(const std::string& phrase,const std::string& stop={},bool repeat=false);
    void doors(bool open);
private:
    AudioStream engine{};
    bool valid{},silent{},paused{};
    float crank{}, hum{}, noise{}, filtered{}, tire{}, impact{}, impactStrength{}, air{}, rainTap{};
    float rollingLow{}, skidTone{}, skidSlow{}, skidLevel{}, skidPhase{};
    std::uint64_t sampleClock{};
    unsigned seed=0x518a9c3;
    unsigned lastCrash{};
    std::array<short,2048> waveform{};
    std::unordered_map<std::string,Sound> speech;
    struct Announcement {
        const Sound* phrase{};
        const Sound* stop{};
        bool operator==(const Announcement&) const = default;
    };
    std::deque<Announcement> waiting;
    Announcement announcement{};
    const Sound* current{};
    const Sound* nextClip{};
};
