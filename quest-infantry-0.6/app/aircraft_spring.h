#pragma once
#include "obf2/core/math.h"

// BF2's spring uses the displacement between the parent's rest attachment and
// the wheel's actual collision-corrected position, measured in world space.
inline obf2::Vec3f aircraftSpringAcceleration(obf2::Vec3f displacement,
    obf2::Vec3f previousDisplacement, float seconds, float signedGravity,
    float strength, float damping) {
    const float rate=1.f/seconds;
    const float stiffness=float(-.10183300077915192 * double(signedGravity) * strength);
    const obf2::Vec3f change{
        float((double(displacement.x)-previousDisplacement.x)*rate),
        float((double(displacement.y)-previousDisplacement.y)*rate),
        (displacement.z-previousDisplacement.z)*rate};
    return {float(-(double(displacement.x)*stiffness+double(change.x)*damping)),
            -(displacement.y*stiffness+change.y*damping),-(displacement.z*stiffness+change.z*damping)};
}
