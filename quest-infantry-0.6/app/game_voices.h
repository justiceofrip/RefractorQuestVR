#pragma once
#include "weapon_state.h"
#include "stereo_gains.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <span>

// One render thread posts gameplay cues. The audio callback consumes immutable clips.
class GameVoices {
public:
    enum class Group : unsigned { World, HeldItem, Menu };

    void play(const PcmClip& clip,Group group,float gain=1,float pan=0,int delayTicks=0,unsigned handlingSource=0,float pitch=1){
        const bool audible=!clip.samples.empty() && clip.channels>=1 && clip.channels<=2 && clip.rate>0;
        if(!audible && !handlingSource)return;
        const auto w=write.load(std::memory_order_relaxed);
        if(w-read.load(std::memory_order_acquire)>=events.size())return;
        auto& event=events[w%events.size()];
        event={audible?&clip:nullptr,std::clamp(gain,0.f,1.f),std::clamp(pan,-1.f,1.f),std::max(0,delayTicks),
               group,generations[unsigned(group)].load(std::memory_order_relaxed),handlingSource,pitch};
        write.store(w+1,std::memory_order_release);
    }
    void cancel(Group group){generations[unsigned(group)].fetch_add(1,std::memory_order_release);}
    // Called while the stream is stopped.
    void reset(){read=0;write=0;voices={};}

    void mix(std::span<float> stereo,int rate){
        const unsigned end=write.load(std::memory_order_acquire);
        const std::array generation={generations[0].load(std::memory_order_acquire),
                                     generations[1].load(std::memory_order_acquire),
                                     generations[2].load(std::memory_order_acquire)};
        auto current=[&](const Event& event){return generation[unsigned(event.group)]==event.generation;};
        for(auto& voice:voices)if(voice.event.clip && !current(voice.event))voice.event.clip=nullptr;
        unsigned start=read.load(std::memory_order_relaxed);
        while(start!=end){
            const auto& event=events[start++%events.size()];
            if(!current(event))continue;
            const int delay=int(std::lround(event.delayTicks*double(rate)/30.0));
            if(event.handlingSource){
                for(auto& voice:voices)if(voice.event.clip && voice.event.handlingSource==event.handlingSource){
                    if(!delay)voice.event.clip=nullptr;
                    else if(voice.stopFrames<0 || delay<voice.stopFrames)voice.stopFrames=delay;
                }
            }
            if(!event.clip)continue;
            Voice* target=nullptr;
            for(auto& voice:voices)if(!voice.event.clip){target=&voice;break;}
            if(!target){
                // Steal the quietest / most-finished non-HeldItem voice instead of thrashing slot 0.
                float bestScore=1e30f;
                for(auto& voice:voices){
                    const float heldBonus=(voice.event.group==Group::HeldItem||voice.event.group==Group::Menu)?10.f:0.f;
                    const float score=heldBonus+voice.event.gain-float(voice.frame)*1e-6f;
                    if(score<bestScore){bestScore=score;target=&voice;}
                }
            }
            *target={event,0,delay,-1};
        }
        read.store(start,std::memory_order_release);
        const int frames=int(stereo.size()/2);
        for(auto& voice:voices){
            if(!voice.event.clip)continue;
            const auto& clip=*voice.event.clip;
            const size_t length=clip.samples.size()/clip.channels;
            const int limit=voice.stopFrames<0?frames:std::min(frames,voice.stopFrames);
            const int begin=std::min(limit,voice.waitFrames);
            voice.waitFrames-=begin;
            const bool spatialMono=voice.event.group==Group::World && clip.spatial && clip.channels==1;
            const auto balance=dryStereoGains(voice.event.pan,spatialMono);
            for(int i=begin;i<limit;++i){
                const size_t a=size_t(voice.frame);
                if(a>=length){voice.event.clip=nullptr;break;}
                const size_t b=std::min(a+1,length-1);
                const float blend=float(voice.frame-a);
                for(int c=0;c<2;++c){
                    const int channel=std::min(c,clip.channels-1);
                    const float sample=std::lerp(clip.samples[a*clip.channels+channel],
                                                 clip.samples[b*clip.channels+channel],blend);
                    stereo[i*2+c]+=sample*clip.volume*voice.event.gain*balance[c];
                }
                voice.frame+=double(clip.rate)*clip.pitch*voice.event.pitch/rate;
            }
            if(voice.stopFrames>=0){
                voice.stopFrames-=limit;
                if(!voice.stopFrames)voice.event.clip=nullptr;
            }
        }
    }
private:
    struct Event {
        const PcmClip* clip=nullptr;
        float gain=1,pan=0;
        int delayTicks=0;
        Group group=Group::World;
        unsigned generation=0,handlingSource=0;
        float pitch=1;
    };
    struct Voice {Event event;double frame=0;int waitFrames=0,stopFrames=-1;};
    std::array<Event,64> events{};
    std::array<Voice,16> voices{};
    std::array<std::atomic<unsigned>,3> generations{};
    std::atomic<unsigned> read{0},write{0};
};
