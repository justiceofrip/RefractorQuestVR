#pragma once
#include "obf2/core/math.h"

struct VehicleSurfaceRay {
    obf2::Vec3f origin, displacement;
};

inline obf2::Vec3f vehicleSurfaceDirection(const obf2::Mat4& orientation, obf2::Vec3f v) {
    const auto& m=orientation.m;
    return {float(double(v.z)*m[8] + double(v.y)*m[4] + double(v.x)*m[0]),
            float(double(v.x)*m[1] + double(v.z)*m[9] + double(v.y)*m[5]),
            float(double(v.x)*m[2] + double(v.z)*m[10] + double(v.y)*m[6])};
}

inline obf2::Vec3f vehicleSurfaceInverseDirection(const obf2::Mat4& orientation, obf2::Vec3f v) {
    const auto& m=orientation.m;
    return {float(double(v.z)*m[2] + double(v.y)*m[1] + double(v.x)*m[0]),
            float(double(v.x)*m[4] + double(v.z)*m[6] + double(v.y)*m[5]),
            float(double(v.x)*m[8] + double(v.z)*m[10] + double(v.y)*m[9])};
}

struct VehicleHullSweep {
    obf2::Mat4 orientation;
    obf2::Vec3f origin, travel;

    VehicleHullSweep(obf2::Vec3f position, const obf2::Mat4& basis, obf2::Vec3f meanVelocity,
                     obf2::Vec3f collisionOffset,float seconds) : orientation(basis) {
        travel = meanVelocity * seconds - vehicleSurfaceDirection(basis,collisionOffset);
        origin = position - travel;
    }
    VehicleSurfaceRay vertex(obf2::Vec3f v)const {
        return {origin,vehicleSurfaceDirection(orientation,v) + travel};
    }
};
