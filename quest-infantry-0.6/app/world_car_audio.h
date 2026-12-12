#pragma once
#include "car_audio_stream.h"
#include <memory>

// One continuous source per stock gameplay spawner. Allocation happens before
// opening the audio device, never as a result of an XR or AAudio callback.
class WorldCarAudio {
    struct Source {
        CarAudioStream stream;
        bool started=false;
        const CarEngineRecordings* bank=nullptr;
    };
    std::unique_ptr<Source[]> sources;
    std::size_t count=0;
public:
    void configure(std::size_t spawners) {
        sources=spawners ? std::make_unique<Source[]>(spawners) : nullptr;
        count=spawners;
    }
    std::size_t capacity() const { return count; }
    void mute() {
        for (std::size_t i=0;i<count;++i) {
            auto& s=sources[i];
            s.stream.mute();
            s.started=false;
            s.bank=nullptr;
        }
    }
    void tick(const CarEngineSoundPose& pose,const GroundDriveAudioTick& clock,
              obf2::Vec3f listener,obf2::Vec3f right,std::minstd_rand& takes,
              std::optional<obf2::Vec3f> listenerVelocity={}) {
        if (!pose.bank || clock.spawner>=count) return;
        auto& source=sources[clock.spawner];
        if (source.bank!=pose.bank) {
            source.stream.mute();
            source.started=false;
            source.bank=pose.bank;
        }
        source.started|=clock.engine.powered || clock.ground.recording!=nullptr;
        if (!source.started) return;
        source.stream.tick(*pose.bank,clock,CarAudioStream::place(pose,listener,right,clock.velocity,listenerVelocity),takes);
    }
    void mix(std::span<float> stereo,int rate) {
        for (std::size_t i=0;i<count;++i) sources[i].stream.mix(stereo,rate);
    }
};
