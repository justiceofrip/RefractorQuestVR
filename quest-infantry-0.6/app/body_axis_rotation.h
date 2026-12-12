#pragma once
#include "obf2/core/math.h"
#include <array>
#include <cmath>
#include <limits>

namespace bodyRotation {
using Vector=obf2::Vec3f;
using Axes=std::array<Vector,3>;

inline double dotPrecise(Vector a,Vector b){
    return double(a.x)*b.x+double(a.y)*b.y+double(a.z)*b.z;
}
inline Vector crossPrecise(Vector a,Vector b){
    return {float(double(a.y)*b.z-double(a.z)*b.y),float(double(a.z)*b.x-double(a.x)*b.z),
            float(double(a.x)*b.y-double(a.y)*b.x)};
}
inline Vector normalized(Vector v){
    const float squared=float(dotPrecise(v,v));
    if(std::abs(squared-1.f)<std::numeric_limits<float>::epsilon())return v;
    const double inverse=1./std::sqrt(double(squared));
    return {float(v.x*inverse),float(v.y*inverse),float(v.z*inverse)};
}
inline Vector snapped(Vector v){
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    return {std::abs(v.x)<epsilon?0.f:v.x,std::abs(v.y)<epsilon?0.f:v.y,std::abs(v.z)<epsilon?0.f:v.z};
}
inline Axes transpose(const Axes& a){
    return {{{a[0].x,a[1].x,a[2].x},{a[0].y,a[1].y,a[2].y},{a[0].z,a[1].z,a[2].z}}};
}
inline Axes multiply(const Axes& a,const Axes& b){
    const auto columns=transpose(b);
    Axes result{};
    for(size_t i=0;i<a.size();++i)
        result[i]={float(dotPrecise(a[i],columns[0])),float(dotPrecise(a[i],columns[1])),float(dotPrecise(a[i],columns[2]))};
    return result;
}
inline void rotate(obf2::Mat4& orientation,Vector axis,float degrees){
    if(std::abs(degrees)<=std::numeric_limits<float>::epsilon())return;
    // The PC constructs a frame relative to the rotation axis. Each intermediate
    // basis is stored at single precision before it is multiplied into the hull.
    const Vector seed=std::abs(axis.x)<.1f && std::abs(axis.y)<.1f? Vector{0,1,0}: Vector{0,0,1};
    axis=normalized(axis);
    const auto right=normalized(crossPrecise(axis,seed));
    const auto up=normalized(crossPrecise(right,axis));
    const Axes frame{snapped(right),snapped(up),snapped(normalized(crossPrecise(up,right)))};
    const float radians=float(double(degrees)*0.01745329238474369);
    const float cosine=float(std::cos(double(radians))), sine=float(std::sin(double(radians)));
    const Axes spin{{{cosine,-sine,0},{sine,cosine,0},{0,0,1}}};
    const Axes worldRotation=multiply(multiply(transpose(frame),spin),frame);
    const Axes original{{{orientation.m[0],orientation.m[1],orientation.m[2]},
                         {orientation.m[4],orientation.m[5],orientation.m[6]},
                         {orientation.m[8],orientation.m[9],orientation.m[10]}}};
    const auto result=multiply(original,worldRotation);
    for(size_t i=0;i<result.size();++i){
        float* row=orientation.m+4*i;
        row[0]=result[i].x;row[1]=result[i].y;row[2]=result[i].z;
    }
}
inline void advance(obf2::Mat4& orientation,Vector angularAverage,float seconds){
    const double squared=dotPrecise(angularAverage,angularAverage);
    if(squared<=double(.001f*.001f))return;
    const float speed=float(std::sqrt(squared));
    const double inverse=1./double(speed);
    const Vector axis{float(angularAverage.x*inverse),float(angularAverage.y*inverse),float(angularAverage.z*inverse)};
    rotate(orientation,axis,float(double(57.2957763671875f)*speed*seconds));
}
}
