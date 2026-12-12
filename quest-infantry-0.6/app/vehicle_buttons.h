#pragma once
#include <cmath>
#include <cstdint>
#include <optional>

// r194 routes B to Use with an empty hand on foot and when driving with a physical wheel.
inline bool vehicleUseFromB(bool pressed,bool seated,bool wheelDriver,bool armed,bool inhibited){
    return pressed && !inhibited && (seated ? wheelDriver : !armed);
}

struct VehicleButtonEvents { bool nextWeapon=false,countermeasure=false; };
class VehicleButtons {
    bool gripWas=false,gripArmed=false,clickWas=false,clickArmed=false,delivered=false,consumed=false;
    std::uint64_t since=0,pulseUntil=0;
public:
    VehicleButtonEvents update(bool gameplayActive,bool leftGripAvailable,bool inhibit,float leftSqueeze,
                               std::optional<bool> rightClickState,std::uint64_t now){
        VehicleButtonEvents out;
        if(!gameplayActive){*this={};return out;}
        if(!leftGripAvailable||!std::isfinite(leftSqueeze)){gripArmed=gripWas=false;}
        else{
            bool down=leftSqueeze>(gripWas?.45f:.65f);
            if(leftSqueeze<.45f)gripArmed=true;
            out.nextWeapon=down&&!gripWas&&gripArmed&&!inhibit;
            gripWas=down;
        }
        if(!rightClickState.has_value()){
            // An unavailable OpenXR action supplies no release edge.
            clickArmed=clickWas=delivered=consumed=false;
            since=pulseUntil=0;
            return out;
        }
        const bool rightClick=*rightClickState;
        if(!clickArmed && !rightClick)clickArmed=true;
        if(!clickArmed)return out;
        if(rightClick&&!clickWas){since=now;delivered=false;consumed=inhibit;}
        if(inhibit){consumed=true;pulseUntil=0;}
        const bool held=rightClick&&!inhibit&&!consumed&&now>=since&&now-since>=80;
        if(held)delivered=true;
        if(!rightClick&&clickWas&&!delivered&&!consumed&&!inhibit)pulseUntil=now+120;
        clickWas=rightClick;out.countermeasure=held||now<pulseUntil;
        return out;
    }
};
