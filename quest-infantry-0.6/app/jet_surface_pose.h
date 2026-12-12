#pragma once
#include "obf2/core/math.h"
#include <map>

using JetSurfacePoses = std::map<std::pair<size_t,int>,obf2::Mat4>;

inline obf2::Mat4 rigidPartDelta(const obf2::Mat4& rest,const obf2::Mat4& rotation){
    auto inverseAxes=obf2::Mat4::identity();
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)inverseAxes.m[i*4+j]=rest.m[j*4+i];
    return rest*rotation*inverseAxes*obf2::translation({-rest.m[12],-rest.m[13],-rest.m[14]});
}

// Bundled vertices already have the original child-to-hull transform baked in.
inline obf2::Mat4 surfaceDelta(const obf2::Vec3f& position,const obf2::Mat4& axes,float pitch){
    auto transpose=obf2::Mat4::identity();
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)transpose.m[i*4+j]=axes.m[j*4+i];
    return obf2::translation(position)*axes*obf2::rotationYawPitchRoll(0,pitch,0)*
           transpose*obf2::translation(position*(-1.f));
}
