#pragma once
#include "obf2/core/math.h"
#include <cmath>

// BF2 keeps radians and the sine/cosine coefficients in single precision.
// Each of the yaw-pitch and roll matrix products rounds only on storage.
inline obf2::Mat4 vehicleRotation(float yaw,float pitch,float roll) {
    struct Trig {float s,c;};
    const auto trig=[](float degrees){
        constexpr float radiansPerDegree=0.01745329238474369f;
        const double radians=double(degrees*radiansPerDegree);
        return Trig{float(std::sin(radians)),float(std::cos(radians))};
    };
    const auto y=trig(yaw);
    auto matrix=obf2::Mat4::identity();
    if(pitch==0.f && roll==0.f){
        matrix.m[0]=y.c; matrix.m[2]=-y.s;
        matrix.m[8]=y.s; matrix.m[10]=y.c;
        return matrix;
    }
    const auto x=trig(pitch), z=trig(roll);
    const float sxsy=x.s*y.s, sxcy=x.s*y.c;
    matrix.m[0]=float(double(y.c)*z.c+double(sxsy)*z.s);
    matrix.m[1]=x.c*z.s;
    matrix.m[2]=float(-double(y.s)*z.c+double(sxcy)*z.s);
    matrix.m[4]=float(-double(y.c)*z.s+double(sxsy)*z.c);
    matrix.m[5]=x.c*z.c;
    matrix.m[6]=float(double(y.s)*z.s+double(sxcy)*z.c);
    matrix.m[8]=x.c*y.s; matrix.m[9]=-x.s; matrix.m[10]=x.c*y.c;
    return matrix;
}
