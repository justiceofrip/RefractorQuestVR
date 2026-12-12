#pragma once
#include "wing_control.h"
#include <array>

struct JetLandingGearSettings {
    float downHeight=30,upHeight=20,downSpeed=60,upSpeed=70;
    float upDelay=0,downDelay=0;
    bool inverted=false;
    std::array<WingActuator,3> axes{};
};

struct JetLandingGearMotion {
    bool raised=false;
    float upTimer=0,downTimer=0,demand=0;
    std::array<WingControl,3> axes{};

    void advance(const JetLandingGearSettings& spec,float clearance,float speedSquared,
                 bool catchUp=false,bool forceRaised=false) {
        constexpr float seconds=1.f/30.f;
        // Both decisions run on every original tick. The speed and height bands can overlap.
        if(raised && !forceRaised && clearance<spec.downHeight && speedSquared<spec.downSpeed*spec.downSpeed){
            raised=false;
            downTimer=spec.downDelay;
        }
        if(!raised && (forceRaised || (clearance>spec.upHeight && speedSquared>spec.upSpeed*spec.upSpeed))){
            raised=true;
            upTimer=spec.upDelay;
        }
        auto& timer=raised?upTimer:downTimer;
        if(timer>0.f)timer-=seconds;
        else demand=raised!=spec.inverted?1.f:-1.f;
        for(size_t i=0;i<axes.size();++i){
            const auto& control=spec.axes[i];
            if(control.maxRate==0.f)continue;
            if(catchUp && control.maxRate*control.acceleration!=0.f){
                const bool towardMaximum=(raised!=spec.inverted)==(control.maxRate*control.acceleration>0.f);
                axes[i].pitch=towardMaximum?control.maximum:control.minimum;
            }
            axes[i].advance(control,demand);
        }
    }
};
