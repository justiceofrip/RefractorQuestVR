#pragma once
#include "wing_lift.h"

// BF2's stock phy-wing-water-mod value. The dry branch uses the original map wind and density.
inline WingAcceleration boatWing(const WingMount& wing, const obf2::Mat4& hull,
        float pitch, obf2::Vec3f velocity, obf2::Vec3f wind, float downwardGravity,
        float densityZeroHeight, float waterHeight, float waterLiftModifier) {
    const auto point = wingPressurePoint(hull, wing);
    if (point.y >= waterHeight) return airborneWing(wing, hull, pitch, velocity, wind, downwardGravity, densityZeroHeight);
    const float angle = wingDeflection(wing,pitch);
    const auto axis = composeAircraftMount(hull, composeAircraftMount(wing.rotation,
        obf2::rotationYawPitchRoll(0.f, std::clamp(angle, -360.f, 360.f), 0.f)));
    const auto normal = obf2::transformDirection(axis, {0,1,0});
    const float coefficient = float(double(downwardGravity) * (double(wing.wingLift) + wing.flapLift) * .101833f);
    const float scalar = float(wingLiftScalar(normal, velocity, coefficient));
    const double liftInWater = double(scalar) * waterLiftModifier;
    return {normal, point, normal * float(-std::clamp(liftInWater, -200., 200.))};
}
