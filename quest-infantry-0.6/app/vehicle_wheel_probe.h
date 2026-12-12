#pragma once
#include "obf2/core/math.h"

struct VehicleWheelProbe { obf2::Vec3f origin, delta; };

// Three-vertex vehicle colliders use a diagonal, side-aware probe for each contact.
inline VehicleWheelProbe vehicleWheelProbe(unsigned index, float radius, obf2::Vec3f hullPosition,
        obf2::Vec3f hullRight, obf2::Vec3f center, obf2::Vec3f up, obf2::Vec3f forward) {
    const float rise=index==0?radius:radius+.1f;
    auto origin=center+up*rise;
    if(index)origin=origin+forward*(index==1?.1f:-.1f);
    auto delta=up*(-2.f*radius);
    const double side=(double(center.y)-hullPosition.y)*hullRight.y
                     +(double(center.z)-hullPosition.z)*hullRight.z
                     +(double(center.x)-hullPosition.x)*hullRight.x;
    const float inset=side<=-.5f?.5f:side>=.5f?-.5f:0.f;
    return {origin+hullRight*inset,delta-hullRight*inset};
}
