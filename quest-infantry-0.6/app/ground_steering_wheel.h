#pragma once
#include "driver_rig.h"
#include <algorithm>
#include <cmath>

struct GroundSteeringWheelMotion {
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
        const auto wheelLocal = rig.wheel * rig.wheelRotation(degrees);
        const auto wheelVelocity = obf2::transformDirection(wheelLocal, angularVelocity);
        const obf2::Vec3f axes[]{{0,1,0},{1,0,0},{0,0,1}};
        const auto axis = obf2::transformDirection(body, axes[rig.inputAxis]);
        const float projected = obf2::dot(wheelVelocity, axis);
        const float projectedRate = obf2::dot(wheelVelocity * (1.f / seconds), axis);
        regulation = std::clamp((projected + projectedRate * regulateTime) * regulateGain, -1.f, 1.f);
        effectiveInput = input;
        if (input == 0 || (input * regulation > 0 && std::abs(regulation) > std::abs(input)))
            effectiveInput = regulation;
        const float target = std::clamp((acceleration < 0 ? -*rig.maxRotation : *rig.maxRotation) * effectiveInput,
                                        *rig.minRotation, *rig.maxRotation);
        const float limit = std::abs(acceleration) * seconds;
        degrees += std::clamp(target - degrees, -limit, limit);
    }
};

