#pragma once
#include "car_engine_sound.h"
#include "sound_envelope.h"
#include "vehicle_sound_tweaks.h"
#include <array>
#include <optional>
#include <span>

struct CarGroundRecording {
    PcmClip clip;
    SoundEnvelope volume, pitch;
};

struct CarEngineLayer {
    std::vector<PcmClip> takes;
    obf2::Vec3f position{};
    SoundEnvelope volume, pitch;
    bool playRelease = true;
    obf2::Vec3f coneDirection{};
    float coneInner=360.f, coneOuter=360.f, coneOuterGain=0.f;
};

struct CarEngineRecordings {
    enum class Style { NewCar, Helicopter, FixedWing };
    enum Slot { Idle, Unloaded, Loaded, Shift, Count };
    std::array<CarEngineLayer, Count> layers;
    static std::optional<CarEngineRecordings> load(obf2::FileSystem&,
        const obf2::game::Registry&, const obf2::game::ObjectTemplate& engine,const VehicleSoundTweaks&,Style style=Style::NewCar);
};

struct CarEngineSoundPose {
    const CarEngineRecordings* bank;
    obf2::Mat4 worldFromHull;
};

// Cursors belong to the audio thread. The game supplies actual listener-relative
// gain/pan and a selected original shift take for each accepted Play event.
struct CarEngineVoiceMix {
    struct Placement { float distance=0, pan=0, doppler=1, coneGain=1; };
    std::array<Placement,CarEngineRecordings::Count> placement;
    void start(const CarEngineRecordings&, bool includeIntro);
    void playShift(const CarEngineRecordings&, std::size_t authoredTake);
    void release(const CarEngineRecordings&);
    void stop();
    void mix(const CarEngineRecordings&, CarEngineSoundLevels levels,
             std::span<float> stereo, int outputRate);
private:
    struct Voice { double frame=0.; std::size_t take=0; bool enabled=false, loop=false; };
    std::array<Voice,CarEngineRecordings::Count> voices;
};
