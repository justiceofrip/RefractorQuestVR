#pragma once
#include "obf2/core/math.h"

namespace obf2::server {
struct SoldierAudioSurface {
    enum class Source { Unset, Terrain, StaticObject, MovingObject };
    Source source = Source::Unset;
    Vec3f position{};
    int material = -1;

    // The terrain and mesh paths use different callback thresholds. Point
    // velocity is the actor's physics velocity on a stationary map surface.
    static double speedSquared(Vec3f v) {
        return double(v.x)*v.x + double(v.y)*v.y + double(v.z)*v.z;
    }
    void terrain(Vec3f at, Vec3f velocity) {
        if (speedSquared(velocity) > .1f) *this = {Source::Terrain, at, -1};
    }
    void mesh(Vec3f at, int surface, bool fixed, Vec3f velocity) {
        if (!fixed) {
            // A moving object's point velocity is needed for the relative-speed test.
            *this = {Source::MovingObject, at, -1};
        } else if (speedSquared(velocity) > 0 || surface == 666) {
            *this = {Source::StaticObject, at, surface};
        }
    }
};
}
