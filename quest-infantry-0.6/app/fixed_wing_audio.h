#pragma once
#include "aircraft_sound_tick.h"
#include "car_audio_stream.h"
#include "round_asset.h"
#include <memory>
#include <string_view>

struct FixedWingSoundBank {
    struct Engine { CarEngineRecordings sounds; bool relativeToHull=false; };
    struct Site { std::size_t spawner; std::string vehicle, engine; };
    std::map<std::string,Engine,std::less<>> engines;
    std::vector<Site> sites;
    void add(obf2::FileSystem&,const obf2::game::Registry&,const VehicleSoundTweaks&,std::size_t,std::string vehicle);
};

class FixedWingAudio {
public:
    static float envelope(float signedRpm);
    void configure(const FixedWingSoundBank*);
    void sync(const std::vector<RoundAsset>& assets);
    void tick(const AircraftSoundTick&,obf2::Vec3f listener,obf2::Vec3f earRight,std::optional<obf2::Vec3f> listenerVelocity);
    void mute();
    void mix(std::span<float> stereo,int rate);
private:
    struct Voice {
        const FixedWingSoundBank::Site* site;
        const FixedWingSoundBank::Engine* engine;
        CarAudioStream stream;
        bool active=false;
    };
    std::vector<std::unique_ptr<Voice>> voices;
};
