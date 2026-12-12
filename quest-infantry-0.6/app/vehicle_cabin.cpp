#include "vehicle_cabin.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

#include "sound_envelope.h"

float VehicleCabinBank::Track::gain(float speed)const{
 const float x=std::clamp((std::abs(speed)-.1f)/30.f,0.f,1.f);
 return volume*soundEnvelopeAt(envelope,x);
}
void VehicleCabinBank::load(obf2::FileSystem& files,const obf2::game::Registry& registry,const VehicleSoundTweaks& tweaks){
 VehicleCabinBank result;
 std::map<std::string,std::size_t> ids;
 for(const auto* seat:registry.all()){
  if(seat->className!="PlayerControlObject")continue;
  const auto key=obf2::normalizeAssetPath(seat->name);
  const auto expected="s_"+key+"_ambient";
  for(const auto& child:seat->children){
   if(obf2::normalizeAssetPath(child.name)!=expected)continue;
   const auto* sound=registry.find(child.name);
   if(!sound||sound->className!="Sound")continue;
   const auto file=obf2::normalizeAssetPath(sound->text("soundFilename"));
   if(!file.ends_with(".ogg")||!files.exists(file))continue;
   if(sound->number("is3dSound")!=0||sound->number("loopCount")!=0||
      sound->number("pan").value_or(.5f)!=.5f||sound->number("stopType").value_or(0)!=0||
      !sound->text("pitchEnvelope").empty())continue;
   if(result.tracks.size()>=std::numeric_limits<std::uint16_t>::max())throw std::runtime_error("Too many vehicle sound tracks");
   auto [it,first]=ids.try_emplace(file,result.recordings.size());
   if(first)result.recordings.push_back(readVorbisClip(files,file));
   const auto tweak=tweaks.forSound(sound->name);
   result.tracks.push_back({it->second,std::clamp(sound->number("volume").value_or(1)*tweak.volume,0.f,1.f),
                            std::clamp(sound->number("pitch").value_or(1)*tweak.pitch,.3f,2.f),
                            readSoundEnvelope(std::string(sound->text("volumeEnvelope")))});
   result.seats.emplace(key,static_cast<std::uint16_t>(result.tracks.size()));
   break;
  }
 }
 *this=std::move(result);
}
std::uint16_t VehicleCabinBank::trackFor(const RoundAsset& vehicle,int seat)const{
 if(!vehicle.driver||seat<0||std::size_t(seat)>vehicle.driver->passengers.size())return 0;
 const auto& key=seat==0?vehicle.templateName:vehicle.driver->passengers[seat-1].name;
 auto found=seats.find(obf2::normalizeAssetPath(key));
 return found==seats.end()?0:found->second;
}
void VehicleCabinPlayer::post(std::uint16_t track,float gain){
 const auto selection=(std::uint32_t(generation)<<16)|track;
 target.store((std::uint64_t(selection)<<32)|std::bit_cast<std::uint32_t>(gain),std::memory_order_release);
}
void VehicleCabinPlayer::mute(){
 if(occupied)++generation;
 occupied.reset();occupiedSeat=-1;post(0,0);
}
void VehicleCabinPlayer::publish(const VehicleCabinBank& bank,const std::vector<RoundAsset>& assets,
                                 std::optional<std::size_t> vehicle,int seat,std::optional<float> speed){
 if(!vehicle||*vehicle>=assets.size()){mute();return;}
 const auto track=bank.trackFor(assets[*vehicle],seat);
 if(!track){mute();return;}
 if(occupied!=vehicle||occupiedSeat!=seat)++generation;
 occupied=vehicle;occupiedSeat=seat;
 const auto& def=bank.tracks.at(track-1);
 const bool measured=speed&&std::isfinite(*speed);
 post(track,measured?def.gain(*speed):def.envelope.empty()?def.volume:0.f);
}
void VehicleCabinPlayer::mix(const VehicleCabinBank& bank,int outputRate,std::span<float> stereo){
 const auto state=target.load(std::memory_order_acquire);
 const auto selector=static_cast<std::uint32_t>(state>>32);
 const auto track=static_cast<std::uint16_t>(selector);
 if(playing!=selector){cursor=0;playing=selector;}
 if(!track)return;
 const auto& def=bank.tracks[track-1];
 const float gain=std::bit_cast<float>(static_cast<std::uint32_t>(state));
 mixAmbientLoop(bank.recordings[def.recording],cursor,gain,outputRate,stereo,def.pitch);
}
