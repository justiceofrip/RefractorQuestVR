#pragma once
#include "obf2/core/math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

struct AircraftOpticsAxis {
    obf2::Mat4 rest=obf2::Mat4::identity();
    obf2::Vec3f pivot{};
    float minimum=0, maximum=0, speed=0, acceleration=0;
    std::array<float,2> regulation{};
    int geometryPart=-1;
};

struct AircraftOptics {
    std::array<AircraftOpticsAxis,2> joints;
    std::optional<std::array<AircraftOpticsAxis,2>> returningCamera;
};

struct AircraftOpticsMotion {
    struct Axis {float angle=0,rate=0;};
    std::array<Axis,2> axes{};
    std::array<float,2> cameraAngles{};

    static obf2::Mat4 pose(const AircraftOpticsAxis& joint,int axis,float degrees) {
        const auto rotation=obf2::rotationYawPitchRoll(axis==0?degrees:0,axis==1?degrees:0,0);
        return joint.rest*obf2::translation(joint.pivot)*rotation*obf2::translation(joint.pivot*-1.f);
    }

    std::array<obf2::Mat4,2> mountPoses(const AircraftOptics& optics) const {
        const auto yaw=pose(optics.joints[0],0,axes[0].angle);
        return {yaw,yaw*pose(optics.joints[1],1,axes[1].angle)};
    }

    obf2::Mat4 camera(const AircraftOptics& optics)const {
        const auto pitch=mountPoses(optics)[1];
        if(!optics.returningCamera)return pitch;
        const auto& camera=(*optics.returningCamera)[0];
        const auto rotation=obf2::rotationYawPitchRoll(cameraAngles[0],cameraAngles[1],0);
        return pitch*camera.rest*obf2::translation(camera.pivot)*rotation*obf2::translation(camera.pivot*-1.f);
    }

    void advance(const AircraftOptics& optics,const obf2::Mat4& body,obf2::Vec3f angularVelocity,
                 const std::array<float,2>& input,float dt) {
        if(!(dt>0))return;
        // BF2 resolves both angular demands from the last published camera and
        // mount, then advances the two rotational bundles at the simulation rate.
        const auto local=mountPoses(optics);
        for(int i=0;i<2;++i){
            const auto& joint=optics.joints[i];
            auto& axis=axes[i];
            const auto rotation=obf2::transformDirection(local[i],angularVelocity);
            const auto worldAxis=obf2::transformDirection(body,i==0?obf2::Vec3f{0,1,0}:obf2::Vec3f{1,0,0});
            const float projected=obf2::dot(rotation,worldAxis);
            const float projectedRate=obf2::dot(rotation*(1.f/dt),worldAxis);
            const auto [gain,coefficient]=joint.regulation;
            const float stabilizer=std::clamp((projected+coefficient*projectedRate)*gain,-1.f,1.f);
            float demand=input[i];
            if(demand==0 || (demand*stabilizer>0 && std::abs(demand)<std::abs(stabilizer)))demand=stabilizer;
            const float rateStep=std::abs(joint.acceleration)*dt;
            const float target=joint.speed*(joint.acceleration<0?-demand:demand);
            axis.rate+=std::clamp(target-axis.rate,-rateStep,rateStep);
            axis.angle=std::clamp(axis.angle+axis.rate*dt,joint.minimum,joint.maximum);
            if(optics.returningCamera){
                const auto& camera=(*optics.returningCamera)[i];
                const float desired=(camera.acceleration<0?-input[i]:input[i])*camera.maximum;
                const float travel=std::abs(camera.acceleration)*dt;
                auto& current=cameraAngles[i];
                current=std::clamp(current+std::clamp(desired-current,-travel,travel),camera.minimum,camera.maximum);
            }
        }
    }
};
