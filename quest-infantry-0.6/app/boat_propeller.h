#pragma once
#include "helicopter_drive.h"

inline bool boatPropellerEngaged(float waterHeight,float mountHeight,float& rpm) {
    if (waterHeight > mountHeight || std::abs(rpm) <= .02f) return true;
    rpm = 1.f;
    return false;
}

inline FixedWingDrive boatPropellerDrive(const obf2::Vec3f& forward, const obf2::Vec3f& velocity,
        float rpm, float height, float zeroDensityHeight, float referenceSpeed,
        float differential, float torque) {
    const double density = 1. - std::clamp(height / zeroDensityHeight, 0.f, 1.f);
    const float speed = float(bodyRotation::dotPrecise(forward, velocity));
    const double relative = rpm - density * (double(speed) / referenceSpeed);
    const float drag = float(relative * std::abs(relative) + double(.1f) * std::abs(rpm));
    const auto effective = forward * drag;
    const double gain = double(3.5f * differential) / .94f;
    const double push = gain * drag;
    const obf2::Vec3f acceleration{float(push * forward.x), float(push * forward.y), float(push * forward.z)};

    // The engine measures axial drag at its current attachment before applying the outboard force.
    const float axial = float(bodyRotation::dotPrecise(effective, forward));
    const float driveTorque = float(gain * axial);
    const float ratio = float(driveTorque / (torque * helicopterTorqueCurve(rpm)));
    const float load = .99f * ratio;
    return {acceleration, std::abs(load) < .001f ? 0.f : load};
}
