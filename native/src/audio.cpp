#include "audio.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

GameAudio::GameAudio(const Assets& assets) {
    InitAudioDevice();
    if(!IsAudioDeviceReady())return;
    SetAudioStreamBufferSizeDefault(1024);
    engine=LoadAudioStream(22050,16,1);
    valid=IsAudioStreamValid(engine);
    try {
        const auto contents=assets.read("voice-index.tsv");
        std::istringstream rows(std::string(contents.begin(),contents.end()));
        std::string line;
        while(std::getline(rows,line)) {
            const auto tab=line.find('\t');
            if(tab==std::string::npos)continue;
            const auto key=line.substr(0,tab);
            const auto bytes=assets.read(line.substr(tab+1));
            const auto wave=LoadWaveFromMemory(".wav",bytes.data(),int(bytes.size()));
            if(!IsWaveValid(wave))continue;
            const auto sound=LoadSoundFromWave(wave);
            UnloadWave(wave);
            if(IsSoundValid(sound)) {
                SetSoundVolume(sound,.77f);
                speech.emplace(key,sound);
            }
        }
    } catch(const std::exception& e) {
        TraceLog(LOG_WARNING,"Announcements: %s",e.what());
    }
}

GameAudio::~GameAudio() {
    if(valid)UnloadAudioStream(engine);
    for(const auto& [key,sound]:speech)UnloadSound(sound);
    if(IsAudioDeviceReady())CloseAudioDevice();
}
void GameAudio::reset() {
    if(current)StopSound(*current);
    current=nullptr;
    paused=false;
    waiting.clear();
    impact=impactStrength=air=0;
    lastCrash=0;
}
void GameAudio::toggleMute() {
    silent=!silent;
    if(silent){reset();if(valid)PauseAudioStream(engine);}
}
void GameAudio::enqueue(const std::string& key) {
    if(!silent&&waiting.size()<7&&speech.contains(key))waiting.push_back(key);
}
void GameAudio::message(const std::string& phrase,const std::string& stop) {
    enqueue(phrase);
    if(!stop.empty())enqueue(stop);
}
void GameAudio::doors(bool open) {
    air=open?.30f:.53f;
}
void GameAudio::update(const Trip* trip,const Traffic* traffic,bool active) {
    if(!valid&&!current&&speech.empty())return;
    if(!active||!trip||silent) {
        if(valid&&IsAudioStreamPlaying(engine))PauseAudioStream(engine);
        if(current&&!paused){PauseSound(*current);paused=true;}
        return;
    }
    if(current&&paused){ResumeSound(*current);paused=false;}
    if(!current||!IsSoundPlaying(*current)) {
        current=nullptr;
        if(!waiting.empty()) {
            current=&speech.at(waiting.front());
            waiting.pop_front();
            PlaySound(*current);
        }
    }
    if(!valid)return;
    if(!IsAudioStreamPlaying(engine))ResumeAudioStream(engine);
    if(!IsAudioStreamPlaying(engine))PlayAudioStream(engine);
    if(!IsAudioStreamProcessed(engine))return;
    const auto hit=traffic?traffic->latestCrash():Crash{};
    if(hit.id&&hit.id!=lastCrash) {
        lastCrash=hit.id;
        impact=.33f+std::min(.28f,hit.force*.021f);
        impactStrength=std::min(1.0f,.26f+hit.force*.075f);
    }
    const float speed=std::abs(trip->signedSpeed());
    const float police=traffic?traffic->siren(trip->position):0;
    const auto horn=traffic?traffic->horns(trip->position):std::array<float,3>{};
    constexpr float pitches[]{276.f,426.f,592.f};
    constexpr float wrapping=6.283185307f, sample=1.f/22050;
    const float speaking=current?.61f:1.f;
    for(auto& pcm:waveform) {
        crank=std::fmod(crank+wrapping*(31.f+speed*3.55f)*sample,wrapping);
        hum=std::fmod(hum+wrapping*(16.3f+speed*1.72f)*sample,wrapping);
        sirenWail=std::fmod(sirenWail+wrapping*.67f*sample,wrapping);
        sirenPhase=std::fmod(sirenPhase+wrapping*(970.f+355.f*std::sin(sirenWail))*sample,wrapping);
        seed=1664525u*seed+1013904223u;
        const float random=float(int(seed>>16)-32768)/32768;
        const float old=noise;
        noise=std::lerp(noise,random,.14f);
        tire=std::lerp(tire,random, .19f);
        filtered=std::lerp(filtered,random,.027f);
        const float drive=(std::sin(crank)*.56f+std::sin(crank*2)*.24f+std::sin(hum)*.21f+filtered*.43f)*(630.f+speed*66.f)+tire*speed*37.f;
        const float impactAmplitude=impactStrength*impact*impact;
        const float crush=impactAmplitude*(filtered*23000.f+random*7700.f+std::sin(hum*1.31f)*4900.f);
        const float doors=air*((random-old)*1000.f+filtered*2400.f);
        const float siren=police*(std::sin(sirenPhase)*.77f+std::sin(sirenPhase*2)*.20f)*2850.f;
        float horns=0;
        for(int i=0;i<3;i++) {
            hornPhase[i]=std::fmod(hornPhase[i]+wrapping*pitches[i]*sample,wrapping);
            hornLevel[i]=std::lerp(hornLevel[i],horn[i],horn[i]>hornLevel[i]?.013f:.005f);
            const float tone=std::sin(hornPhase[i])*.59f+std::sin(hornPhase[i]*2)*.24f+std::sin(hornPhase[i]*3)*.10f;
            horns+=hornLevel[i]*tone*(i==0?4500.f:3400.f);
        }
        impact=std::max(0.f,impact-sample);
        air=std::max(0.f,air-sample);
        pcm=short(std::clamp(drive*speaking+crush+doors+(siren+horns)*speaking,-32000.f,32000.f));
    }
    UpdateAudioStream(engine,waveform.data(),int(waveform.size()));
}
