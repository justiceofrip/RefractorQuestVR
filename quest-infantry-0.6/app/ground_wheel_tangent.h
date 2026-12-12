#pragma once
#include "obf2/core/math.h"
#include <cmath>
#include <limits>

namespace groundWheel {
inline double squaredLength(obf2::Vec3f value) {
    return double(value.x)*value.x + double(value.y)*value.y + double(value.z)*value.z;
}

inline obf2::Vec3f projectOnto(obf2::Vec3f value, obf2::Vec3f axis) {
    const double squared = squaredLength(axis);
    if (squared <= std::numeric_limits<float>::epsilon()) return {};
    const double scale = (double(value.x)*axis.x + double(value.z)*axis.z + double(value.y)*axis.y) / squared;
    return {float(scale*axis.x),float(scale*axis.y),float(scale*axis.z)};
}

inline obf2::Vec3f forwardTangent(obf2::Vec3f forward, obf2::Vec3f normal) {
    auto deadZone = [](obf2::Vec3f value) {
        auto clear = [](float v) { return std::abs(v) < .001f ? 0.f : v; };
        return obf2::Vec3f{clear(value.x),clear(value.y),clear(value.z)};
    };
    const auto along = deadZone(forward - deadZone(projectOnto(forward,normal)));
    const float squared = float(squaredLength(along));
    constexpr float epsilon = std::numeric_limits<float>::epsilon();
    if (std::abs(squared-1.f)<epsilon) return along;
    if (squared<epsilon) return {};
    const double invLength = 1.0 / std::sqrt(double(squared));
    return {float(along.x*invLength),float(along.y*invLength),float(along.z*invLength)};
}

inline obf2::Vec3f contactTangent(obf2::Vec3f velocity, obf2::Vec3f normal, float gravity) {
    constexpr float tick = 1.f/30.f;
    velocity.y = float(double(gravity)*tick + velocity.y);
    return velocity - projectOnto(velocity,normal);
}
}
