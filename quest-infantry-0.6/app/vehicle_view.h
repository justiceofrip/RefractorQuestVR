#pragma once
#include <algorithm>
#include <cmath>
#include <iterator>
#include <cstdint>
#include <string_view>
#include "pcvr/VrPoseMath.h"

inline bool pcvrLandLookSeat(std::string_view seat){
    static constexpr std::string_view seats[]{
#include "pcvr/LandLookProfiles.inl"
    };
    return std::binary_search(std::begin(seats),std::end(seats),seat);
}

// r194 captures a land seat's heading at entry. Subsequent hull pitch and
// roll carry the seat, including when the driver looks around on a slope.
struct GroundSeatCamera {
    std::uint64_t key=0;
    CleanVR::Mat attachment{};

    CleanVR::Mat view(std::uint64_t seatKey,const CleanVR::Mat& native,const CleanVR::Mat& hull){
        using namespace CleanVR;
        if(key!=seatKey){
            const auto offset=Position(Mul(native,Inverse(hull)));
            attachment=Mul(Level(native),Inverse(Level(hull)));
            SetPosition(attachment,offset);
            key=seatKey;
        }
        return Mul(attachment,hull);
    }
};

struct VehicleFreeLook {
    float yaw=0,pitch=0;
    bool armed=false;

    void sample(float x,float y,float degreesPerSecond,double elapsed,bool controlsAllowed=true){
        constexpr float deadzone=.22f;
        if(std::abs(x)<deadzone && std::abs(y)<deadzone)armed=true;
        if(!controlsAllowed||!armed||!std::isfinite(elapsed)||elapsed<=0||elapsed>.15)return;
        auto step=[degreesPerSecond,elapsed](float v){
            if(!std::isfinite(v)||std::abs(v)<=deadzone)return 0.f;
            const float axis=std::copysign((std::min(std::abs(v),1.f)-deadzone)/(1-deadzone),v);
            return std::clamp(axis*degreesPerSecond*.01745329252f*float(std::min(elapsed,.05)),-.175f,.175f);
        };
        yaw=std::remainder(yaw+step(x),6.283185307f);
        pitch=std::clamp(pitch+step(y),-1.3962634f,1.3962634f);
    }

    CleanVR::Mat apply(const CleanVR::Mat& seat)const{
        using namespace CleanVR;
        if(!yaw&&!pitch)return seat;
        auto tilt=Identity();
        tilt.m[1][1]=tilt.m[2][2]=std::cos(pitch);
        tilt.m[1][2]=-std::sin(pitch);tilt.m[2][1]=std::sin(pitch);
        auto result=Mul(Mul(tilt,Yaw(yaw)),seat);
        SetPosition(result,Position(seat));
        return result;
    }
};

enum class VehicleRole { Infantry, Vehicle, Aimed, PitchAimed, Pilot };
inline VehicleRole pcvrSeatRole(std::string_view seat){
    struct Entry { std::string_view name; VehicleRole role; };
    static constexpr Entry seats[]{
#include "pcvr/VehicleProfiles.inl"
    };
    for(const auto& entry:seats){
        if(entry.name==seat)return entry.role;
    }
    return VehicleRole::Vehicle;
}
inline bool pcvrAimedSeat(std::string_view seat){
    const auto role=pcvrSeatRole(seat);
    return role==VehicleRole::Aimed || role==VehicleRole::PitchAimed;
}

// r194 BeginEye removes the head's displacement in tracking space. Each
// eye retains its own orientation and its rotated offset from that center.
template<class Pose, class Vector>
Pose gunnerEyePose(Pose eye,Vector head,Vector reference,bool lockPosition){
    if(lockPosition){
        eye.position.x=reference.x+(eye.position.x-head.x);
        eye.position.y=reference.y+(eye.position.y-head.y);
        eye.position.z=reference.z+(eye.position.z-head.z);
    }
    return eye;
}
