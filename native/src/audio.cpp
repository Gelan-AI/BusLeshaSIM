#include "audio.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

GameAudio::GameAudio(const Assets& assets,bool disabled) {
    if(disabled)return;
    InitAudioDevice();
    if(!IsAudioDeviceReady())return;
    SetAudioStreamBufferSizeDefault(1024);
    engine=LoadAudioStream(22050,16,2);
    valid=IsAudioStreamValid(engine);
    try {
        const auto contents=assets.read("voice-index.tsv");
        std::istringstream rows(std::string(contents.begin(),contents.end()));
        std::string line;
        while(std::getline(rows,line)) {
            const auto tab=line.find('\t');
            if(tab==std::string::npos)continue;
            const auto key=line.substr(0,tab);
            try {
                const auto bytes=assets.read(line.substr(tab+1));
                const auto wave=LoadWaveFromMemory(".wav",bytes.data(),int(bytes.size()));
                if(!IsWaveValid(wave))continue;
                const auto sound=LoadSoundFromWave(wave);
                UnloadWave(wave);
                if(IsSoundValid(sound)) {
                    SetSoundVolume(sound,.87f);
                    if(!speech.emplace(key,sound).second)UnloadSound(sound);
                }
            } catch(const std::exception& e) {
                TraceLog(LOG_WARNING,"Announcement %s: %s",key.c_str(),e.what());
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
    current=nextClip=nullptr;
    announcement={};
    paused=false;
    waiting.clear();
    impact=impactStrength=air=rainTap=0;
    rollingLow=skidTone=skidSlow=skidLevel=skidPhase=0;
    lastCrash=0;
}
void GameAudio::toggleMute() {
    silent=!silent;
    if(silent){reset();if(valid)PauseAudioStream(engine);}
}
void GameAudio::message(const std::string& phrase,const std::string& stop,bool repeat) {
    if(silent)return;
    const auto find=[this](const std::string& key) -> const Sound* {
        const auto found=speech.find(key);
        return found==speech.end()?nullptr:&found->second;
    };
    const Announcement line{find(phrase),stop.empty()?nullptr:find(stop)};
    if(!line.phrase||(!stop.empty()&&!line.stop))return;
    if(repeat&&((current&&announcement==line)||std::find(waiting.begin(),waiting.end(),line)!=waiting.end()))return;
    waiting.push_back(line);
}
void GameAudio::doors(bool open) {
    air=open?.30f:.53f;
}
void GameAudio::update(const Trip* trip,const Traffic* traffic,bool driving,bool allowSpeech,float rain,float listenerHeading) {
    if(!valid&&!current&&speech.empty())return;
    if((!driving||silent)&&valid&&IsAudioStreamPlaying(engine))PauseAudioStream(engine);
    if(!allowSpeech||!trip||silent) {
        if(current&&!paused){PauseSound(*current);paused=true;}
        return;
    }
    if(current&&paused){ResumeSound(*current);paused=false;}
    if(!current||!IsSoundPlaying(*current)) {
        current=nextClip;
        nextClip=nullptr;
        if(!current&&!waiting.empty()) {
            announcement=waiting.front();
            waiting.pop_front();
            current=announcement.phrase;
            nextClip=announcement.stop;
        }
        if(current)PlaySound(*current);
    }
    if(!valid||!driving)return;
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
    const float rolling=trip->falling||trip->tipped?0.f:std::clamp(speed/16.f,0.f,1.f);
    const float skidTarget=trip->falling?0.f:std::clamp(trip->tireSlip*.66f+
        (std::abs(trip->lateralSpeed)-.8f)*.13f,0.f,1.f);
    std::array<TrafficNoise,32> sources{};
    auto count=traffic?traffic->audible(trip->position,sources,listenerHeading):0u;
    if(trip->horn&&count<sources.size())sources[count++]={1.12f,0.f,304.f,0.f,0};
    std::array<float,32> phase{};
    for(std::size_t i=0;i<count;++i)
        phase[i]=float(std::fmod(double(sampleClock)*sources[i].pitch/22050.,1.)*6.283185307+sources[i].phase);
    constexpr float wrapping=6.283185307f, sample=1.f/22050;
    const float speaking=current?.44f:1.f;
    for(std::size_t frame=0;frame<waveform.size();frame+=2) {
        crank=std::fmod(crank+wrapping*(31.f+speed*3.55f)*sample,wrapping);
        hum=std::fmod(hum+wrapping*(16.3f+speed*1.72f)*sample,wrapping);
        seed=1664525u*seed+1013904223u;
        const float random=float(int(seed>>16)-32768)/32768;
        const float old=noise;
        noise=std::lerp(noise,random,.14f);
        tire=std::lerp(tire,random, .19f);
        filtered=std::lerp(filtered,random,.027f);
        const float drive=(std::sin(crank)*.56f+std::sin(crank*2)*.24f+std::sin(hum)*.21f+filtered*.43f)*(675.f+speed*77.f);
        rollingLow=std::lerp(rollingLow,random,.065f);
        const float roadSound=rolling*(rollingLow*1260.f+(tire-rollingLow)*(565.f+rain*310.f));
        skidLevel=std::lerp(skidLevel,skidTarget,skidTarget>skidLevel?.0008f:.00045f);
        skidTone=std::lerp(skidTone,random,.32f);
        skidSlow=std::lerp(skidSlow,skidTone,.16f);
        skidPhase=std::fmod(skidPhase+wrapping*(490.f+420.f*skidLevel+skidTone*105.f)*sample,wrapping);
        const float scrape=std::max(0.f,(skidLevel-.37f)/.63f);
        const float skidSound=skidLevel*((skidTone-skidSlow)*2080.f+std::sin(skidPhase)*245.f)+
            scrape*(filtered*1740.f+(tire-rollingLow)*2860.f+
                    std::sin(skidPhase*2.f)*(240.f+std::abs(skidSlow)*700.f))*(1.f-rain*.22f);
        const float impactAmplitude=impactStrength*impact*impact;
        const float crush=impactAmplitude*(filtered*23000.f+random*7700.f+std::sin(hum*1.31f)*4900.f);
        const float doors=air*((random-old)*1000.f+filtered*2400.f);
        if((seed&1023u)<2u)rainTap=.65f+float((seed>>10)&31u)*.023f;
        const float weather=rain*(tire*(520.f+speed*21.f)+random*(170.f+rainTap*440.f));
        rainTap*=.991f;
        float left=0,right=0;
        const float t=float(sampleClock++%2205000)*sample;
        for(std::size_t i=0;i<count;++i) {
            const auto& source=sources[i];
            float signal=0.f;
            if(source.horn>0) {
                phase[i]+=wrapping*source.pitch*sample;
                const float tone=std::sin(phase[i])*.72f+std::sin(phase[i]*2.f)*.21f;
                signal+=source.horn*tone*3210.f;
            }
            if(source.siren>0) {
                const float cycle=wrapping*(t*(.61f+float(source.id%9)*.025f))+source.phase;
                const float sirenPhase=wrapping*(t*(830.f+float(source.id%13)*15.f))+400.f*std::sin(cycle);
                signal+=source.siren*(std::sin(sirenPhase)*.78f+std::sin(sirenPhase*2)*.15f)*2240.f;
            }
            left+=signal*(1.f-.72f*source.pan);
            right+=signal*(1.f+.72f*source.pan);
        }
        impact=std::max(0.f,impact-sample);
        air=std::max(0.f,air-sample);
        const float inside=drive+roadSound+skidSound+crush+doors+weather;
        waveform[frame]=short(std::clamp((inside+left)*speaking,-32000.f,32000.f));
        waveform[frame+1]=short(std::clamp((inside+right)*speaking,-32000.f,32000.f));
    }
    UpdateAudioStream(engine,waveform.data(),int(waveform.size()/2));
}
