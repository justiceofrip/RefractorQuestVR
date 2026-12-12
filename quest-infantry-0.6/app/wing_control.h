#pragma once
#include "wing_lift.h"
#include <algorithm>
#include <cmath>

struct WingActuator {
    float minimum=0, maximum=0, maxRate=0, acceleration=0;
    bool autoReset=false;
};

struct WingControl {
    float pitch=0, rate=0, regulatorDemand=0;
    void advance(const WingActuator& spec,float input) {
        if(spec.acceleration==0)return;
        constexpr float step=1.f/30.f;
        const double increment=double(std::abs(spec.acceleration))*step;
        const double signedInput=spec.acceleration<0?-double(input):double(input);
        const double target=signedInput*(spec.autoReset?spec.maximum:spec.maxRate);
        auto& current=spec.autoReset?pitch:rate;
        if(target>current){
            current=std::min(float(target),float(double(current)+increment));
        }else if(target<current){
            current=std::max(float(target),float(double(current)-increment));
        }
        if(!spec.autoReset)pitch=float(double(rate)*step+pitch);
        pitch=std::clamp(pitch,spec.minimum,spec.maximum);
    }
    void regulate(const WingMount& mount,const WingAcceleration& wing,const obf2::Mat4& hull,
                  obf2::Vec3f airVelocity,float downwardGravity) {
        const float coefficient=float(double(downwardGravity)*(double(mount.wingLift)+mount.flapLift)*.101833f);
        const auto rest=composeAircraftMount(hull,composeAircraftMount(mount.rotation,
                    wingPitchRotation(-mount.pitchOffset)));
        const obf2::Vec3f normal{rest.m[4],rest.m[5],rest.m[6]};
        const double speed=std::sqrt((double(airVelocity.z)*airVelocity.z+double(airVelocity.y)*airVelocity.y)
                                      +double(airVelocity.x)*airVelocity.x);
        const obf2::Vec3f projected{float(speed*hull.m[8]),float(speed*hull.m[9]),float(speed*hull.m[10])};
        // The first lift is stored before BF2 evaluates the neutral flap. The sum is
        // stored once before the regulator applies its original offset and gain.
        const float tiltedLift=float(wingLiftScalar(wing.normal,projected,coefficient));
        const float combined=float(tiltedLift+wingLiftScalar(normal,projected,coefficient));
        regulatorDemand=float(std::clamp((double(combined)+4.91f)*(-downwardGravity)*.101833f,-1.,1.));
    }
};

struct JetPilotAxes {float yaw=0,pitch=0,roll=0;};
