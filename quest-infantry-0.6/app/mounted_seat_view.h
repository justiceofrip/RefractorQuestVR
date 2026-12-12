#pragma once
#include "vehicle_view.h"
#include "pcvr/TurretControl.h"
#include <cstdint>
#include <array>

// The game supplies a moving camera attachment. In head mode r194 keeps
// the view centered on the chassis and takes the position from that camera.
struct MountedSeatView {
    VehicleFreeLook center;
    std::uint64_t key=0;
    bool headAim=false,pitchOnly=false;

    CleanVR::Mat base(std::uint64_t seatKey,bool aim,bool pitchRestricted,
                      const CleanVR::Mat& native,const CleanVR::Mat& hull,bool aircraft=true) {
        using namespace CleanVR;
        if(key!=seatKey || aim!=headAim) {
            const bool changedMode=key==seatKey && aim!=headAim;
            const auto local=Mul(native,Inverse(hull));
            const auto heading=aircraft?local:Mul(Level(native),Inverse(Level(hull)));
            const auto forward=Row(heading,2);
            center={};
            center.yaw=std::atan2(forward.x,forward.z);
            if(changedMode){
                const auto direction=Row(local,2);
                center.pitch=std::atan2(direction.y,std::hypot(direction.x,direction.z));
            }
            key=seatKey;headAim=aim;pitchOnly=pitchRestricted;
        }
        if(!headAim)return native;
        auto view=center.apply(hull);
        SetPosition(view,Position(native));
        return view;
    }

    std::array<float,2> cameraMouse(const CleanVR::Mat& native,const CleanVR::Mat& headWorld,
                                    const CleanVR::Mat& body,float x,float y,float turnSpeed)const{
        using namespace CleanVR;
        if(!headAim){
            auto axis=[](float value){
                constexpr float dead=.22f;
                if(!std::isfinite(value) || std::abs(value)<=dead)return 0.f;
                return std::copysign((std::min(std::abs(value),1.f)-dead)/(1.f-dead),value);
            };
            return {axis(x)*turnSpeed,-axis(y)*turnSpeed};
        }
        const auto inverse=Inverse(body);
        const auto from=Row(Mul(native,inverse),2),to=Row(Mul(headWorld,inverse),2);
        const float yaw=std::remainder(std::atan2(to.x,to.z)-std::atan2(from.x,from.z),6.283185307f);
        const float pitch=std::atan2(to.y,std::hypot(to.x,to.z))-std::atan2(from.y,std::hypot(from.x,from.z));
        // These three non-menu values are the stock r194 configuration defaults.
        auto speed=[](float e){return std::abs(e)<.003f?0.f:std::clamp(e*4000.f,-900.f,900.f);};
        return {pitchOnly?0.f:speed(yaw),-speed(pitch)};
    }
    void sample(float x,float y,float degreesPerSecond,double elapsed,bool allowed) {
        if(!headAim)return;
        const float previousYaw=center.yaw;
        center.sample(x,y,degreesPerSecond,elapsed,allowed);
        if(pitchOnly)center.yaw=previousYaw;
    }
};
