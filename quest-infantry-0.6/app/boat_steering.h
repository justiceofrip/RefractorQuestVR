#pragma once
#include "driver_rig.h"
#include "aircraft_mount.h"
#include <algorithm>
#include <cmath>

struct BoatSteeringMotion {
    float degrees = 0;
    float regulation = 0;
    float effectiveInput = 0;

    // Automatic-reset bundles rotate about the axis bound to steering in the PC template.
    // The body angular velocity uses BF2 world axes, in radians per second.
    void advance(const DriverRig& rig, float input, float seconds,
                 const obf2::Mat4& body, obf2::Vec3f angularVelocity) {
        if (seconds <= 0 || rig.inputAxis < 0 || rig.inputAxis > 2 || !rig.acceleration || !rig.minRotation || !rig.maxRotation) return;
        const float acceleration = *rig.acceleration;
        const auto [regulateGain,regulateTime] = rig.wheelRegulator;
        const auto local = composeAircraftMount(rig.wheel, rig.wheelRotation(degrees));
        const auto world = composeAircraftMount(body, local);
        auto inverse = obf2::Mat4::identity();
        for (size_t col=0; col<3; ++col)
            for (size_t row=0; row<3; ++row) inverse.m[col*4+row]=body.m[row*4+col];
        const auto relative = composeAircraftMount(inverse, world);
        auto project=[](obf2::Vec3f a, obf2::Vec3f b) {
            return float((double(a.z)*b.z+double(a.y)*b.y)+double(a.x)*b.x);
        };
        const obf2::Vec3f omega{
            project({relative.m[0],relative.m[4],relative.m[8]}, angularVelocity),
            project({relative.m[1],relative.m[5],relative.m[9]}, angularVelocity),
            project({relative.m[2],relative.m[6],relative.m[10]}, angularVelocity)};
        const int start = rig.inputAxis==0 ? 4 : rig.inputAxis==1 ? 0 : 8;
        const obf2::Vec3f axis{body.m[start],body.m[start+1],body.m[start+2]};
        const obf2::Vec3f rate{float(double(omega.x)/seconds),float(double(omega.y)/seconds),float(double(omega.z)/seconds)};
        regulation = std::clamp(float((double(project(rate,axis))*regulateTime+project(omega,axis))*regulateGain), -1.f, 1.f);
        effectiveInput = input;
        if (input == 0 || (input * regulation > 0 && std::abs(regulation) > std::abs(input)))
            effectiveInput = regulation;
        const float target = std::clamp((acceleration < 0 ? -*rig.maxRotation : *rig.maxRotation) * effectiveInput,
                                        *rig.minRotation, *rig.maxRotation);
        const double limit = std::abs(double(acceleration)) * seconds;
        degrees = float(degrees + std::clamp(double(target) - degrees, -limit, limit));
    }
};

