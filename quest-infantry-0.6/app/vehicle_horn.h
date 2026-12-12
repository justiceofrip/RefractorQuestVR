#pragma once
#include "ground_driver_input.h"
#include "round_asset.h"
#include "vehicle_sound_tweaks.h"
#include <atomic>
#include <span>

class VehicleHornControl {
    bool armed=false, trigger=false;
public:
    // PCVR r194 Mouse(0) is the native driving horn OR the ordinary primary
    // action when immersive pedals do not own the triggers.
    bool sample(bool active, bool inhibited, bool tracked, float rightTrigger,
                const GroundDriverCommand& driving, bool triggerPedals) {
        if (!active) { armed=trigger=false; return false; }
        if (std::isfinite(rightTrigger) && rightTrigger<.4f) armed=true;
        trigger=armed && std::isfinite(rightTrigger) && rightTrigger>(trigger?.4f:.55f);
        return !inhibited && (driving.horn ||
               (tracked && trigger && !(driving.immersive && triggerPedals)));
    }
};

struct VehicleHornBank {
    enum class View : std::size_t { Interior, Outdoor, External };
    void load(obf2::FileSystem&, const obf2::game::Registry&,const VehicleSoundTweaks&);
    // The position uses the seated object's transform in its vehicle hull.
    std::optional<obf2::Vec3f> mount(const RoundAsset&, int seat) const;
    const PcmClip* recording(View view) const;
private:
    std::array<std::optional<PcmClip>,3> clips;
    std::map<std::string,obf2::Vec3f,std::less<>> seats;
};

class VehicleHornAudio {
public:
    // Single game-thread producer and single device callback. The bank stays
    // immutable until the audio device stops. Input timestamps are monotonic ms.
    void publish(const PcmClip* clip, std::size_t vehicle, bool held, float distance,
                 float pan, std::uint64_t milliseconds);
    void drive(const VehicleHornBank&,const RoundAsset* vehicle,int seat,bool inhibited,
               bool tracked,float rightTrigger,const GroundDriverCommand&,bool triggerPedals,
               std::uint64_t milliseconds);
    void mute();
    void mix(std::span<float> stereo, int outputRate);
private:
    struct Event {
        const PcmClip* clip=nullptr;
        float distance=0,pan=0;
        std::uint64_t milliseconds=0;
        std::size_t vehicle=0;
        unsigned generation=0;
        bool held=false;
    };
    void consume(const Event&);
    void render(std::span<float> stereo,int rate);
    std::array<Event,64> queue{};
    std::atomic<unsigned> written{0},read{0},generation{0};
    VehicleHornControl control;
    std::optional<std::size_t> driverSpawner;
    Event posted{},playing{};
    std::uint64_t releaseUntil=0;
    double sourceFrame=0,clockMs=0;
    bool enabled=false,holding=false,clockRunning=false;
    unsigned playingGeneration=0;
};
