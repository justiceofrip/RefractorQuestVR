#pragma once
#include "weapon_state.h"
#include "placed_sound_pitch.h"
#include <span>
#include <atomic>
#include <memory>
#include <cstdint>

PcmClip readVorbisClip(obf2::FileSystem& files,const std::string& path);

struct MapAmbience {
    struct Region {
        std::string name;
        size_t track;
        obf2::Vec3f center;
        float minDistance, verticalRadius, volume;
        bool oneShot=false, finishOnRelease=false;
        bool contains(obf2::Vec3f point) const;
    };
    struct PlacedLoop {
        size_t track;
        obf2::Vec3f position;
        std::shared_ptr<const PlacedSoundPitch> pitch;
        unsigned initialVariation=0;
    };
    std::vector<PcmClip> effects;
    std::vector<PlacedLoop> placed;
    std::vector<PcmClip> tracks;
    std::vector<Region> regions;
    int fadeTicks=0,fallbackFadeTicks=0;
    void load(obf2::FileSystem& files,const std::string& level);
    const Region* select(obf2::Vec3f listener) const;
    void gains(obf2::Vec3f listener,std::span<float> levels)const;
};

// This mixer also runs in the host comparison, including loop seams and stereo resampling.
void mixAmbientLoop(const PcmClip& clip,double& cursor,float gain,int outputRate,std::span<float> stereo,float pitch=1.f);

class MapAmbientPlayer {
public:
    void configure(const MapAmbience* source);
    const MapAmbience* source() const { return bank; }
    void listener(obf2::Vec3f position,obf2::Vec3f right={1,0,0});
    void mute();
    void mix(int rate,std::span<float> stereo);
private:
    static constexpr uint32_t NoVoice=UINT32_MAX;
    struct Voice {
        uint32_t region=NoVoice;
        double cursor=0;
    };
    const MapAmbience* bank=nullptr;
    std::atomic<uint64_t> command{NoVoice};
    uint32_t lastEpoch=0;
    struct PlacedVoice {
        std::atomic<std::uint64_t> levels{0};
        double cursor=0;
        PlacedPitchClock pitch;
    };
    std::unique_ptr<PlacedVoice[]> placedVoices;
    Voice current,incoming;
    std::vector<Voice> finishing;
    uint32_t pending=NoVoice;
    int age=0,duration=0,untilTick=0;
    void reset();
    void advance(uint32_t target);
    void begin(uint32_t target);
    bool render(Voice& voice,float gain,int rate,std::span<float> stereo);
};
