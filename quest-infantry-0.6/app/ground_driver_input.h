#pragma once
#include "pcvr/DrivingControls.h"
#include <array>
#include <cstdint>

struct GroundDriverHand {
    bool tracked=false;
    float squeeze=0,trigger=0;
    CleanVR::Vec hullPosition{};
};

struct GroundDriverWheel {
    CleanVR::Vec center{},axis{},zero{};
    std::array<CleanVR::Vec,2> contact{};
    float lockRadians=0;
    bool horn=false;
};

struct GroundDriverCommand {
    bool immersive=false,horn=false,boost=false;
    std::array<bool,2> grabbed{};
    float steer=0,throttle=0;
};

class GroundDriverInput {
    CleanVR::DrivingControls::Wheel grip;
    std::array<bool,2> pedalArmed{};
    std::uint64_t origin=0;
    int seat=-1;
    bool triggerPedals=true;
    std::uint64_t lastSample=0;
public:
    void reset(){*this={};}
    bool ownsWheelGrip(int seatKey,std::uint64_t trackingOrigin,std::uint64_t now,float left,float right)const{
        return seat==seatKey&&origin==trackingOrigin&&lastSample&&now>=lastSample&&now-lastSample<=150&&
               ((std::isfinite(left)&&left>.4f)||(std::isfinite(right)&&right>.4f));
    }

    GroundDriverCommand sample(const GroundDriverWheel* wheel,const std::array<GroundDriverHand,2>& hands,
                               int seatKey,std::uint64_t trackingOrigin,bool triggers,bool usable,bool chord,
                               float stickX,float stickY,bool rightClick,bool leftClick,std::uint64_t now){
        GroundDriverCommand out;
        if(!usable||seatKey<0){reset();return out;}
        if(!wheel){
            reset();
            if(!chord){
                auto direction=[](float v){return v>.25f?1.f:v<-.25f?-1.f:0.f;};
                out.steer=direction(stickX);out.throttle=direction(stickY);out.boost=leftClick;
            }
            return out;
        }
        if(seat!=seatKey||origin!=trackingOrigin||triggers!=triggerPedals){
            reset();seat=seatKey;origin=trackingOrigin;triggerPedals=triggers;
        }
        out.immersive=true;
        if(chord){grip={};pedalArmed={};lastSample=0;return out;}
        lastSample=now;
        for(size_t h=0;h<hands.size();++h){
            const auto& hand=hands[h];
            out.grabbed[h]=grip.Update(int(h),hand.tracked,hand.squeeze,hand.hullPosition,wheel->contact[h],
                                       wheel->center,wheel->axis,wheel->zero,wheel->lockRadians);
            if(!hand.tracked||!std::isfinite(hand.trigger))pedalArmed[h]=false;
            else if(hand.trigger<.1f)pedalArmed[h]=true;
        }
        if(grip.Resolve(wheel->axis,wheel->zero,wheel->lockRadians)){
            const float brake=pedalArmed[0]?CleanVR::DrivingControls::Pedal(hands[0].trigger):0;
            const float gas=pedalArmed[1]?CleanVR::DrivingControls::Pedal(hands[1].trigger):0;
            if(triggers)out.throttle=brake>0?-brake:gas;
            else if(std::isfinite(stickY)&&std::abs(stickY)>.15f)out.throttle=std::clamp(stickY,-1.f,1.f);
        }
        out.steer=grip.steer;
        out.horn=rightClick&&wheel->horn;
        out.boost=leftClick;
        return out;
    }
};
