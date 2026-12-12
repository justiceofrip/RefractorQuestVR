#pragma once
#include "car_engine_recordings.h"
#include "ground_engine_telemetry.h"
#include <atomic>
#include <optional>
#include <random>

// One simulation producer, one sound callback consumer. The recording bank
// outlives the game stream. Control messages carry no owning allocations.
class CarAudioStream {
public:
    struct Placement : std::array<CarEngineVoiceMix::Placement,CarEngineRecordings::Count> {
        CarEngineVoiceMix::Placement ground{};
    };
    void tick(const CarEngineRecordings& bank, std::size_t vehicle, bool powered,
              const CarEngineSoundInput& input, const Placement&, std::minstd_rand& takes, GroundSoundTick ground={});
    static Placement place(const CarEngineSoundPose& pose, obf2::Vec3f listener, obf2::Vec3f right,
                           obf2::Vec3f sourceVelocity={}, std::optional<obf2::Vec3f> listenerVelocity={});
    void tick(const CarEngineRecordings& bank,const GroundDriveAudioTick& step,
              const Placement& placement,std::minstd_rand& takes);
    void helicopterTick(const CarEngineRecordings& bank,std::size_t source,bool powered,float envelope,const Placement& placement){
        legacyEngineTick(bank,source,powered,envelope,placement);
    }
    void legacyEngineTick(const CarEngineRecordings&,std::size_t source,bool powered,float envelope,const Placement&);
    void mute();
    void mix(std::span<float> stereo, int rate);
private:
    struct Tick {
        const CarEngineRecordings* bank = nullptr;
        CarEngineSoundLevels levels{};
        Placement placement{};
        unsigned generation = 0;
        int take = -1;
        bool powered = false;
        GroundSoundTick ground{};
    };
    void enqueue(const CarEngineRecordings&,const Placement&,CarEngineSoundLevels,int take,bool powered,GroundSoundTick);
    void consume(const Tick&);
    std::array<Tick,64> queue{};
    std::atomic<unsigned> write{0},read{0},generation{0};
    std::optional<std::size_t> selected;
    bool producerPowered = false;
    CarEngineSoundControl control;
    CarSoundRandom random;
    unsigned playingGeneration = 0;
    int remaining = 0, fractionalFrames = 0;
    bool playingPowered = false;
    CarEngineVoiceMix voices;
    Tick current;
    double groundFrame=0;
};
