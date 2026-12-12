#pragma once
#include "obf2/core/math.h"
#include <optional>

// The spawned BF2 object supplies the local bounds of its assembled collision pieces.
// The query excludes the newly created object from the original scene.
template<class Trace, class TerrainHeight>
std::optional<obf2::Vec3f> adjustedAircraftSpawn(const obf2::Mat4& transform,
        float lowerY, float upperY, Trace&& trace, TerrainHeight&& terrainHeight) {
    const auto origin=obf2::transformPoint(transform,{});
    const auto bottom=obf2::transformDirection(transform,{0.f,lowerY,0.f});
    const auto top=obf2::transformDirection(transform,{0.f,upperY,0.f});
    if(const auto surface=trace(origin+top,bottom-top))return *surface-bottom;
    const float terrain=terrainHeight(origin.x,origin.z);
    if(origin.y-terrain < -bottom.y)
        return obf2::Vec3f{origin.x,terrain-bottom.y,origin.z};
    return std::nullopt;
}
