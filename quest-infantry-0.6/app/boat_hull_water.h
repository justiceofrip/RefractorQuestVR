#pragma once
#include "aircraft_body.h"
#include <algorithm>
#include <limits>
#include <span>

inline float boatHullWaterDepth(const AircraftBody& body,std::span<const obf2::Vec3f> vertices,float waterHeight) {
    float bottom = std::numeric_limits<float>::max();
    const auto& m = body.orientation.m;
    for(const auto& point : vertices){
        const float offset=float((double(m[1])*point.x+double(m[9])*point.z)+double(m[5])*point.y);
        bottom=std::min(bottom,body.position.y+offset);
    }
    return std::clamp(waterHeight-bottom,0.f,1.f);
}
