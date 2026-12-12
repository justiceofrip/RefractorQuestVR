#pragma once
#include "map_ambience.h"
#include "vehicle_sound_tweaks.h"
#include "obf2/level/level.h"
#include <set>
#include <tuple>

// A placed Bundle can own a start-at-creation EffectBundle. Its spatial Start sound
// has a separate lifetime and gain from the 2D Sound.addTrigger regions.
inline void loadPlacedAmbience(MapAmbience& bank,obf2::FileSystem& files,
    const obf2::game::Registry& registry,const std::vector<obf2::level::StaticObject>& scenery,
    const VehicleSoundTweaks& tweaks){
    using namespace obf2;
    std::map<std::string,size_t> tracks;
    std::map<size_t,std::shared_ptr<const PlacedSoundPitch>> pitchCurves;
    std::uint32_t random=1;
    for(const auto& placement:scenery){
        const auto* owner=registry.find(placement.templateName);
        if(!owner || owner->className!="Bundle")continue;
        const auto matrix=placement.hasTransform?placement.transform:
            translation(placement.position)*rotationYawPitchRoll(placement.rotation.x,placement.rotation.y,placement.rotation.z);
        std::set<std::tuple<std::string,float,float,float,float,float,float>> mounts;
        for(const auto& attachment:owner->children){
            const auto* effect=registry.find(attachment.name);
            if(!effect || effect->className!="EffectBundle" || effect->number("startAtCreation")!=1 ||
               normalizeAssetPath(effect->file).find("effects/ambient/staticfx/")==std::string::npos)continue;
            const auto p=attachment.position,r=attachment.rotation;
            if(!mounts.emplace(effect->name,p.x,p.y,p.z,r.x,r.y,r.z).second)continue;
            const auto mount=matrix*translation({p.x,p.y,p.z})*rotationYawPitchRoll(r.x,r.y,r.z);
            std::set<std::tuple<float,float,float,float,float,float>> sounds;
            for(const auto& child:effect->children){
                const auto name=normalizeAssetPath(child.name);
                if(name!="s_"+normalizeAssetPath(effect->name)+"_start")continue;
                const auto* sound=registry.find(name);
                if(!sound || sound->className!="Sound" || sound->number("loopCount")!=0 ||
                   sound->number("is3dSound")!=1 ||
                   !sound->text("volumeEnvelope").empty())continue;
                const auto path=normalizeAssetPath(sound->text("soundFilename"));
                if(path.find(',')!=std::string::npos || !files.exists(path))continue;
                const auto sp=child.position,sr=child.rotation;
                if(!sounds.emplace(sp.x,sp.y,sp.z,sr.x,sr.y,sr.z).second)continue;
                auto [track,added]=tracks.try_emplace(name,bank.effects.size());
                if(added){
                    auto samples=loadVoiceBank(files,*sound,tweaks.forSound(name));
                    if(samples.clips.size()!=1 || samples.clips[0].channels!=1)
                        throw std::runtime_error("Invalid original spatial ambient loop "+name);
                    const auto envelope=std::string(sound->text("pitchEnvelope"));
                    if(!envelope.empty()){
                        auto curve=PlacedSoundPitch::load(envelope,random);
                        if(!curve || samples.clips.front().rate!=44100 || samples.clips.front().sustainRegion){tracks.erase(track);continue;}
                        pitchCurves.emplace(track->second,std::move(curve));
                    }
                    bank.effects.push_back(std::move(samples.clips.front()));
                }
                Vec3f offset{};
                if(auto* property=sound->property("position"))if(auto v=property->asVec3())offset={v->x,v->y,v->z};
                const auto frame=mount*translation({sp.x,sp.y,sp.z})*rotationYawPitchRoll(sr.x,sr.y,sr.z);
                const auto curve=pitchCurves.find(track->second);
                const auto pitch=curve==pitchCurves.end()?nullptr:curve->second;
                const unsigned variation=pitch?(PlacedSoundPitch::randomDraw(random)&63u):0u;
                bank.placed.push_back({track->second,transformPoint(frame,offset),pitch,variation});
            }
        }
    }
}
