#pragma once
#include "obf2/core/math.h"
#include <algorithm>
#include <cmath>
#include <limits>

struct SpringContactProjection {
    obf2::Vec3f normal, offset;
};

// BF2's stock spring response projects wheel separation relative to its parent's separation.
inline SpringContactProjection projectSpringContact(obf2::Vec3f averageNormal,
        obf2::Vec3f correction,obf2::Vec3f parentCorrection) {
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    const float squared=float(double(averageNormal.x)*averageNormal.x +
                              double(averageNormal.y)*averageNormal.y +
                              double(averageNormal.z)*averageNormal.z);
    if(squared<epsilon)averageNormal={0,1,0};
    else if(std::abs(squared-1.f)>=epsilon){
        const double inverseLength=1.0/std::sqrt(double(squared));
        averageNormal={float(averageNormal.x*inverseLength),float(averageNormal.y*inverseLength),
                       float(averageNormal.z*inverseLength)};
    }
    auto alongNormal=[&](obf2::Vec3f delta){
        return double(delta.y)*averageNormal.y + double(delta.z)*averageNormal.z +
               double(delta.x)*averageNormal.x;
    };
    const double travel=std::clamp(alongNormal(correction)-alongNormal(parentCorrection),0.0,1.0);
    return {averageNormal,{float(averageNormal.x*travel),float(averageNormal.y*travel),
                           float(averageNormal.z*travel)}};
}
