#pragma once
#include "obf2/core/math.h"
#include "body_axis_rotation.h"
#include <cmath>

struct AircraftBodyForces {
    obf2::Vec3f acceleration, angularAcceleration;
    obf2::Vec3f impulse, angularImpulse;
    obf2::Vec3f externalAcceleration, externalAngularAcceleration;
};

struct AircraftBody {
    obf2::Vec3f position, velocity, angularVelocity;
    obf2::Mat4 orientation = obf2::Mat4::identity();

    obf2::Vec3f velocityAt(obf2::Vec3f worldPoint) const {
        return velocity + trim(bodyRotation::crossPrecise(angularVelocity, worldPoint - position));
    }

    obf2::Vec3f advance(const AircraftBodyForces& forces, obf2::Vec3f inverseBoxInertia,
                 obf2::Vec3f inertiaModifier, float seconds) {
        const auto previousOrientation = orientation;
        auto projectedTorque = [&](obf2::Vec3f torque,float timeScale) {
            const float inverse[]={inverseBoxInertia.x,inverseBoxInertia.y,inverseBoxInertia.z};
            const float modifiers[]={inertiaModifier.x,inertiaModifier.y,inertiaModifier.z};
            obf2::Vec3f result{};
            // The stock solver weights each body-axis projection in Z, Y, X order.
            for(int i=2;i>=0;--i){
                const float* column=previousOrientation.m+4*i;
                const obf2::Vec3f axis{column[0],column[1],column[2]};
                const double squared=bodyRotation::dotPrecise(axis,axis);
                if(squared<=std::numeric_limits<float>::epsilon())continue;
                const double scale=bodyRotation::dotPrecise(torque,axis)/squared;
                const obf2::Vec3f projected{float(scale*axis.x),float(scale*axis.y),float(scale*axis.z)};
                const float weight=float(double(inverse[i])/(1.5f*modifiers[i])*timeScale);
                result={float(double(projected.x)*weight+result.x),
                        float(double(projected.y)*weight+result.y),
                        result.z+projected.z*weight};
            }
            return result;
        };
        const auto torque = limited(forces.angularAcceleration, 1000.f)
            + rejectedAbove(forces.externalAngularAcceleration,200.f);
        auto startAngular = trim(angularVelocity + projectedTorque(forces.angularImpulse,1.f));
        angularVelocity = trim(startAngular + projectedTorque(torque,seconds)) * .99f;
        const auto angularAverage = trim((startAngular + angularVelocity) * .5f);
        bodyRotation::advance(orientation,angularAverage,seconds);
        const auto acceleration=limited(forces.acceleration,1000.f);
        const auto external=rejectedAbove(forces.externalAcceleration,250.f);
        const obf2::Vec3f deltaVelocity{
            float((double(acceleration.x)+external.x)*seconds),
            float((double(acceleration.y)+external.y)*seconds),
            (acceleration.z+external.z)*seconds};
        auto impulse = forces.impulse;
        impulse.y *= .5f;
        const auto startVelocity = trim(limited(velocity+impulse,1500.f));
        velocity = trim(trim(limited(startVelocity+deltaVelocity,1500.f))*.99f);
        const auto average = trim((startVelocity+velocity)*.5f);
        position={float(double(average.x)*seconds+position.x),position.y+average.y*seconds,
                  position.z+average.z*seconds};
        return average;
    }
    // Native moving bodies clear sub-micro components after accumulating each force.
    static obf2::Vec3f trim(obf2::Vec3f v) {
        if (std::abs(v.x)<1.e-6f) v.x=0;
        if (std::abs(v.y)<1.e-6f) v.y=0;
        if (std::abs(v.z)<1.e-6f) v.z=0;
        return v;
    }
private:
    static obf2::Vec3f limited(obf2::Vec3f v, float limit) {
        const double squared=bodyRotation::dotPrecise(v,v);
        if(squared<=double(limit)*limit)return v;
        const double scale=double(limit)/std::sqrt(squared);
        return {float(v.x*scale),float(v.y*scale),float(v.z*scale)};
    }
    static obf2::Vec3f rejectedAbove(obf2::Vec3f v, float maximum) {
        return bodyRotation::dotPrecise(v,v)>double(maximum)*maximum ? obf2::Vec3f{} : v;
    }

};
