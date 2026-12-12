#pragma once
#include "map_ambience.h"
#include "round_asset.h"
#include "vehicle_sound_tweaks.h"
#include <atomic>
#include <cstdint>

struct VehicleCabinBank {
 struct Track {
  std::size_t recording;
  float volume,pitch;
  std::vector<std::pair<float,float>> envelope;
  float gain(float speed)const;
 };
 void load(obf2::FileSystem&,const obf2::game::Registry&,const VehicleSoundTweaks&);
 std::uint16_t trackFor(const RoundAsset& vehicle,int seat)const;
 std::vector<PcmClip> recordings;
 std::vector<Track> tracks;
 std::map<std::string,std::uint16_t,std::less<>> seats;
};

// The bank is immutable for the lifetime of the stream. The render thread
// publishes one coherent selection/gain and the audio thread owns its cursor.
class VehicleCabinPlayer {
public:
 void publish(const VehicleCabinBank&,const std::vector<RoundAsset>&,std::optional<std::size_t> vehicle,int seat,std::optional<float> chassisSpeed);
 void mute();
 void mix(const VehicleCabinBank&,int outputRate,std::span<float> stereo);
private:
 void post(std::uint16_t track,float gain);
 std::optional<std::size_t> occupied;
 int occupiedSeat=-1;
 std::uint16_t generation=0;
 std::atomic<std::uint64_t> target{0};
 unsigned playing=0;
 double cursor=0;
};
