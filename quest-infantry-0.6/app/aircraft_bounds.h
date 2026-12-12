#pragma once
#include "obf2/core/math.h"
#include "obf2/mesh/collision.h"
#include <algorithm>
#include <optional>

struct AircraftBounds {
    obf2::Vec3f low,high;
    void include(const AircraftBounds& b) {
        low={std::min(low.x,b.low.x),std::min(low.y,b.low.y),std::min(low.z,b.low.z)};
        high={std::max(high.x,b.high.x),std::max(high.y,b.high.y),std::max(high.z,b.high.z)};
    }
};

// The original spawn fit uses bounds covering every enabled geom and collision LOD.
// The aerodynamic inertia box uses only the vehicle LOD of the airframe's active geom.
inline std::optional<AircraftBounds> aircraftPartBounds(const obf2::mesh::CollisionMesh& mesh,
                                                        std::size_t part) {
    if(part>=mesh.parts.size())return std::nullopt;
    std::optional<AircraftBounds> result;
    for(const auto& geom:mesh.parts[part].geometries) {
        for(std::size_t type=0;type<geom.lods.size() && type<5;++type) {
            const int index=geom.table[type];
            if(index<0 || std::size_t(index)>=geom.lods.size())continue;
            const int layer=geom.lods[index];
            if(layer<0)continue;
            const auto& bounds=mesh.layers.at(std::size_t(layer)).bounds;
            const AircraftBounds next{{bounds.min.x,bounds.min.y,bounds.min.z},
                                      {bounds.max.x,bounds.max.y,bounds.max.z}};
            if(result)result->include(next);
            else result=next;
        }
    }
    return result;
}
