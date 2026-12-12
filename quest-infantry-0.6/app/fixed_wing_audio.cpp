#include "fixed_wing_audio.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <cmath>

void FixedWingSoundBank::add(obf2::FileSystem& files,const obf2::game::Registry& registry,
                             const VehicleSoundTweaks& tweaks,std::size_t spawner,std::string vehicle){
    vehicle=obf2::normalizeAssetPath(vehicle);
    const auto* hull=registry.find(vehicle);
    if(!hull)return;
    for(const auto& mount:hull->children){
        const auto* source=registry.find(mount.name);
        if(!source || source->className!="Engine" || source->text("setEngineType")!="c_ETPlane")continue;
        const auto name=obf2::normalizeAssetPath(source->name);
        if(!engines.contains(name)){
            auto recordings=CarEngineRecordings::load(files,registry,*source,tweaks,CarEngineRecordings::Style::FixedWing);
            if(!recordings)continue;
            bool relative=false;
            if(const auto* config=source->component("Audio")){
                const auto p=config->properties.find("transformationrelativeroot");
                relative=p!=config->properties.end() && !p->second.empty() && p->second.back().asFloat()==1.f;
            }
            engines.emplace(name,Engine{std::move(*recordings),relative});
        }
        if(std::none_of(sites.begin(),sites.end(),[&](const Site& s){return s.spawner==spawner && s.vehicle==vehicle && s.engine==name;}))
            sites.push_back({spawner,vehicle,name});
    }
}

float FixedWingAudio::envelope(float signedRpm){
    const float level=std::min(std::abs(signedRpm),1.f)*(1.f/1.2f);
    return level<.0001f?0.f:level;
}
void FixedWingAudio::configure(const FixedWingSoundBank* bank){
    voices.clear();
    if(!bank)return;
    for(const auto& site:bank->sites){
        auto voice=std::make_unique<Voice>();
        voice->site=&site;
        voice->engine=&bank->engines.at(site.engine);
        voices.push_back(std::move(voice));
    }
}
void FixedWingAudio::mute(){
    for(auto& voice:voices){voice->stream.mute();voice->active=false;}
}
void FixedWingAudio::sync(const std::vector<RoundAsset>& assets){
    for(auto& voice:voices){
        if(!voice->active)continue;
        const auto& site=*voice->site;
        if(std::none_of(assets.begin(),assets.end(),[&](const RoundAsset& asset){
            return asset.spawner==site.spawner && asset.templateName==site.vehicle;
        })){voice->stream.mute();voice->active=false;}
    }
}
void FixedWingAudio::tick(const AircraftSoundTick& tick,obf2::Vec3f listener,obf2::Vec3f earRight,
                          std::optional<obf2::Vec3f> listenerVelocity){
    if(tick.bladeRadians)return;
    for(auto& voice:voices){
        const auto& site=*voice->site;
        if(tick.spawner!=site.spawner || tick.vehicle!=site.vehicle || tick.engine!=site.engine)continue;
        if(!tick.powered && !voice->active)return;
        voice->active=true;
        const auto& source=*voice->engine;
        const auto pose=source.relativeToHull?tick.hull:tick.enginePose;
        const auto placement=CarAudioStream::place({&source.sounds,pose},listener,earRight,tick.velocity,listenerVelocity);
        voice->stream.legacyEngineTick(source.sounds,site.spawner,tick.powered,envelope(tick.rpm),placement);
        return;
    }
}
void FixedWingAudio::mix(std::span<float> stereo,int rate){
    for(auto& voice:voices)voice->stream.mix(stereo,rate);
}
