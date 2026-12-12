#pragma once
#include "wing_control.h"
#include <array>
#include <algorithm>
#include <cmath>

struct PilotMouseMap {
    std::array<float,2> scale{.03f,.03f};
    std::array<float,2> factor{1.f,1.f};
    float sensitivity=1.f;
    bool invertPitch=false;
    int pitchAxis=-1,rollAxis=-1;

    float axis(const std::array<int,2>& counts,int index)const {
        if(index<0||index>=2)return 0.f;
        float result=float(counts[index])*scale[index];
        if(index==1&&invertPitch)result=-result;
        result*=sensitivity;
        if(factor[index]>factor[1-index]&&factor[1-index]>0.f)
            result*=factor[index]/factor[1-index];
        return result;
    }
};

// r194 submits whole relative mouse counts each display frame. BF2 sums the
// queued counts for its next input tick. Only the fractional remainder stays
// on the VR side after a move is submitted.
struct PilotMouse {
    std::array<float,2> fraction{};
    std::array<int,2> pending{};
    bool armed=false;

    void sample(float seconds,float rightX,float rightY,float speed,bool inhibited=false) {
        constexpr float deadzone=.22f;
        if(std::abs(rightX)<deadzone && std::abs(rightY)<deadzone)armed=true;
        if(!armed || inhibited){
            fraction={};
            pending={};
            return;
        }
        // r194 caps the pilot's relative mouse distance for a single input frame.
        // The aircraft simulation advances by the full round interval independently.
        seconds=std::clamp(seconds,0.f,.05f);
        const std::array stick{rightX,-rightY};
        for(size_t axis=0;axis<stick.size();++axis){
            const float value=stick[axis];
            if(!std::isfinite(value)||std::abs(value)<=deadzone){
                fraction[axis]=0.f;
                continue;
            }
            const float rate=std::copysign((std::min(std::abs(value),1.f)-deadzone)/(1.f-deadzone),value)*speed;
            fraction[axis]+=rate*seconds;
            const int whole=int(fraction[axis]);
            fraction[axis]-=float(whole);
            pending[axis]+=whole;
        }
    }
    JetPilotAxes consume(const PilotMouseMap& map,float yaw) {
        const auto counts=pending;
        pending={};
        return {yaw,map.axis(counts,map.pitchAxis),map.axis(counts,map.rollAxis)};
    }
};
