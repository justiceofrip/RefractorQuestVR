#pragma once
#include <algorithm>
#include "obf2/game/scene.h"
#include "obf2/server/soldier_sprint.h"

// The retail controllable jet uses the same reserve state and messages as a soldier.
// The engine consumes its active multiplier after it computes torque feedback.
struct JetAfterburner {
    obf2::server::SprintState reserve;
    float factor=0;
    bool previousRequest=false;

    void load(const obf2::game::ObjectTemplate& root) {
        factor=root.number("sprintFactor").value_or(0.f);
        reserve.dissipationTime=root.number("sprintDissipationTime").value_or(0.f);
        reserve.recoverTime=root.number("sprintRecoverTime").value_or(0.f);
        reserve.limit=std::clamp(root.number("sprintLimit").value_or(0.f),0.f,1.f);
    }

    float advance(float throttle,bool held,float seconds) {
        if(!(factor>0))return 1.f;
        const bool request=held && throttle>0;
        if(request)obf2::server::sprintMessage(reserve,previousRequest);
        previousRequest=request;
        obf2::server::updateSprint(reserve,false,0.f,seconds);
        return reserve.sprinting?factor:1.f;
    }
};
