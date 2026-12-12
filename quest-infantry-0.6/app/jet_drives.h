#pragma once
#include "fixed_wing_engine.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <cstdint>
#include <vector>

struct JetBoostSprite {
    std::string bundle;
    obf2::Mat4 mount;
    std::uint64_t serial=0;
    unsigned ageTicks=0;
};

struct JetDrive {
    FixedWingEngineSpec spec;
    FixedWingEngine engine;
    EnginePointAcceleration contribution{};
    std::string name;
    std::vector<JetBoostSprite> boostSprites;
    obf2::Mat4 soundPose(const obf2::Mat4& hull)const{
        return hull*spec.attachment*obf2::rotationYawPitchRoll(0,0,engine.roll);
    }
};

inline std::vector<JetDrive> loadJetDrives(const obf2::game::Registry& registry,
                                           const obf2::game::ObjectTemplate& plane) {
    std::vector<JetDrive> drives;
    for(const auto& child : plane.children){
        const auto* engine = registry.find(child.name);
        if(!engine || obf2::normalizeAssetPath(engine->className) != "engine" ||
           obf2::normalizeAssetPath(engine->text("setEngineType")) != "c_etplane")continue;
        const auto* min = engine->property("setMinRotation");
        const auto* max = engine->property("setMaxRotation");
        const auto* acceleration = engine->property("setAcceleration");
        if(!min || !max || !acceleration)continue;
        const auto lower = min->asVec3(), upper = max->asVec3(), ramp = acceleration->asVec3();
        const auto speed = engine->number("noPropellerEffectAtSpeed"), torque = engine->number("setTorque");
        const auto differential = engine->number("setDifferential");
        if(!lower || !upper || !ramp || !speed || !torque || !differential ||
           *speed<=0 || *torque<=0 || upper->z<=0 || lower->z>0 || ramp->z<=0 ||
           obf2::normalizeAssetPath(engine->text("setInputToRoll")) != "pithrottle" ||
           engine->number("setAutomaticReset").value_or(0)!=1)continue;
        const auto& p = child.position;
        const auto& r = child.rotation;
        drives.push_back({{lower->z,upper->z,ramp->z,*speed,*differential,*torque,
            obf2::translation({p.x,p.y,p.z}) * obf2::rotationYawPitchRoll(r.x,r.y,r.z)}, {}, {}, obf2::normalizeAssetPath(engine->name)});

        for(const auto& childEffect:engine->children){
            const auto* effect=registry.find(childEffect.name);
            if(!effect || effect->className!="EffectBundle")continue;
            const int starts=int(effect->number("setStartOnEffects").value_or(0));
            const int stops=int(effect->number("setStopOnEffects").value_or(0));
            if(!(starts&128) || !(stops&256))continue;
            const bool hasSprite=std::any_of(effect->children.begin(),effect->children.end(),[&](const auto& child){
                const auto* layer=registry.find(child.name);
                return layer && layer->className=="SpriteParticleSystem";
            });
            if(!hasSprite)continue;
            const auto p=childEffect.position,r=childEffect.rotation;
            drives.back().boostSprites.push_back({effect->name,obf2::translation({p.x,p.y,p.z})*obf2::rotationYawPitchRoll(r.x,r.y,r.z)});
        }
    }
    return drives;
}
