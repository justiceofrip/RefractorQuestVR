#pragma once
#include "aircraft_mount.h"
#include <array>
#include <cmath>

inline obf2::Mat4 wingPitchRotation(float degrees) {
    constexpr float radians=.01745329238474369f;
    const double angle=degrees*radians;
    const float sine=float(std::sin(angle)),cosine=float(std::cos(angle));
    auto m=obf2::Mat4::identity();
    m.m[5]=m.m[10]=cosine;m.m[6]=sine;m.m[9]=-sine;
    return m;
}

// Stock authored angles are converted to single-precision radians; sine and
// cosine are rounded after evaluation. The game stores the yaw/pitch product
// before composing roll. This matters for compound-rotated jet flap mounts.
inline obf2::Mat4 wingOrientation(float yaw,float pitch,float roll) {
    constexpr float radians=.01745329238474369f;
    const auto pair=[&](float degrees){
        const double angle=degrees*radians;
        return std::array<float,2>{float(std::cos(angle)),float(std::sin(angle))};
    };
    const auto [cy,sy]=pair(yaw);
    const auto [cx,sx]=pair(pitch);
    const auto [cz,sz]=pair(roll);
    auto y=obf2::Mat4::identity(),x=y,z=y;
    y.m[0]=y.m[10]=cy;y.m[2]=-sy;y.m[8]=sy;
    x.m[5]=x.m[10]=cx;x.m[6]=sx;x.m[9]=-sx;
    z.m[0]=z.m[5]=cz;z.m[1]=sz;z.m[4]=-sz;
    return composeAircraftMount(composeAircraftMount(y,x),z);
}

