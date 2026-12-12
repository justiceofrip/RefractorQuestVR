#pragma once
#include "aircraft_sound_tick.h"
#include "car_audio_stream.h"
#include "round_asset.h"
#include <memory>

struct HelicopterSoundEngine {
    CarEngineRecordings bank;
    obf2::Mat4 mount;
    std::string name;
    float defaultAngle=0, maximumAngle=20, angleSpeed=0, relaxSpeed=0, verticalThreshold=0;
    float maximumRoll=0, rollAcceleration=0;
    bool yaw=false, rootRelative=false, relax=false;
};
struct HelicopterSoundState {
    float angle=0, roll=0;
    float step(const HelicopterSoundEngine&,float input,float verticalVelocity,bool powered);
};
struct HelicopterSoundBank {
    struct Site { std::size_t spawner; std::string vehicle; };
    std::vector<Site> sites;
    std::map<std::string,std::vector<HelicopterSoundEngine>,std::less<>> engines;
    void add(obf2::FileSystem&, const obf2::game::Registry&,const VehicleSoundTweaks&,
             std::size_t spawner,std::string vehicle);
};
class HelicopterAudio {
public:
    void configure(const HelicopterSoundBank*);
    void advance(float elapsed,const std::vector<RoundAsset>&,std::optional<std::size_t> pilot,
                 float throttle,float yaw,obf2::Vec3f listener,obf2::Vec3f earRight,
                 std::optional<obf2::Vec3f> listenerVelocity);
    void tick(const AircraftSoundTick&,obf2::Vec3f listener,obf2::Vec3f earRight,
              std::optional<obf2::Vec3f> listenerVelocity);
    void mix(std::span<float> stereo,int rate);
    void mute();
private:
    struct Source {
        const HelicopterSoundBank::Site* site;
        const HelicopterSoundEngine* definition;
        HelicopterSoundState state;
        CarAudioStream stream;
        bool started=false, drivenByPhysics=false;
    };
    std::vector<std::unique_ptr<Source>> sources;
    double elapsedSeconds=0;
};
