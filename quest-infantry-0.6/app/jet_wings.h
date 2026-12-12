#pragma once
#include "wing_control.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include <string>
#include <vector>

struct JetWing {
    std::string name, pitchInput;
    WingMount mount;
    bool regulated;
    int geometryPart;
    WingActuator actuator;
    WingControl control{};
    WingAcceleration contribution{};

    void advance(const obf2::Mat4& hull,const JetPilotAxes& pilot,obf2::Vec3f velocity,
                 obf2::Vec3f wind,float gravity,float ceiling) {
        float input=0;
        if(regulated)input=control.regulatorDemand;
        else if(pitchInput=="piyaw")input=pilot.yaw;
        else if(pitchInput=="pipitch")input=pilot.pitch;
        else if(pitchInput=="piroll")input=pilot.roll;
        control.advance(actuator,input);
        contribution=airborneWing(mount,hull,control.pitch,velocity,wind,gravity,ceiling);
        if(regulated)control.regulate(mount,contribution,hull,velocity-wind,gravity);
    }
};

inline std::vector<JetWing> loadJetWings(const obf2::game::Registry& registry,
                                         const obf2::game::ObjectTemplate& plane) {
    std::vector<JetWing> wings;
    for (const auto& child : plane.children) {
        const auto* surface = registry.find(child.name);
        if (!surface || obf2::normalizeAssetPath(surface->className) != "wing") continue;
        const auto wingLift = surface->number("setWingLift");
        const auto flapLift = surface->number("setFlapLift");
        if (!wingLift || !flapLift || *wingLift + *flapLift <= 0.f) continue;
        obf2::Vec3f offset{};
        if (const auto* property = surface->property("setPositionOffset")) {
            const auto value = property->asVec3();
            if (!value) continue;
            offset = {value->x, value->y, value->z};
        }
        const auto& p = child.position;
        const auto& r = child.rotation;
        WingMount mount{{p.x,p.y,p.z}, offset, wingOrientation(r.x,r.y,r.z),
                        *wingLift, *flapLift, surface->number("setPitchOffset").value_or(0)};
        auto pitch=[&](const char* key){
            const auto* prop=surface->property(key);
            if(prop)if(auto vec=prop->asVec3())return vec->y;
            return 0.f;
        };
        WingActuator actuator{pitch("setMinRotation"),pitch("setMaxRotation"),pitch("setMaxSpeed"),
                              pitch("setAcceleration"),surface->number("setAutomaticReset").value_or(0)!=0};
        wings.push_back({obf2::normalizeAssetPath(child.name),
                         obf2::normalizeAssetPath(surface->text("setInputToPitch")), mount,
                         surface->number("setLiftRegulated").value_or(0) != 0,
                         int(surface->number("geometryPart").value_or(-1)),actuator});
    }
    return wings;
}
