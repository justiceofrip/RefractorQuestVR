#pragma once
#include "boat_propeller.h"
#include "fixed_wing_engine.h"

struct BoatDrive {
    float roll=0, rpm=0, load=0;
    bool propellerEngaged=false;

    EnginePointAcceleration step(const FixedWingEngineSpec& spec,const obf2::Mat4& enginePose,
            const obf2::Vec3f& hullVelocity,float waterHeight,float zeroDensityHeight,
            bool powered,float throttle) {
        const double increment=std::abs(double(spec.acceleration))*(1.f/30.f);
        const float target=powered?std::clamp(throttle*spec.upperLimit,spec.lowerLimit,spec.upperLimit):0.f;
        roll=float(roll+std::clamp(double(target)-roll,-increment,increment));
        const float control=roll/spec.upperLimit;
        const double next=rpm+.05f*(double(control)-load-.5*rpm);
        rpm=powered && std::abs(next)>=.01f ? float(std::clamp(next,-1.,double(1.2f))):0.f;
        const auto point=obf2::transformPoint(enginePose,{});
        propellerEngaged=boatPropellerEngaged(waterHeight,point.y,rpm);
        if(!propellerEngaged){
            load=0;
            return {point,{}};
        }
        const auto forward=obf2::transformDirection(enginePose,{0,0,1});
        const auto drive=boatPropellerDrive(forward,hullVelocity,rpm,point.y,zeroDensityHeight,
                                       spec.referenceSpeed,spec.differential,spec.torque);
        load=drive.load;
        return {point,drive.acceleration};
    }
};
