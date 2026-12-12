#pragma once
#include "aircraft_bounds.h"
#include "obf2/game/scene.h"
#include "obf2/server/collision_objects.h"

inline std::optional<AircraftBounds> assembledAircraftBounds(
        const obf2::game::Registry& registry,obf2::server::CollisionLibrary& library,
        const obf2::game::ObjectTemplate& object,const obf2::mesh::CollisionMesh* inherited=nullptr,
        unsigned depth=0) {
    if(depth>16)return std::nullopt;
    const auto* own=library.meshOf(object);
    const auto* mesh=own?own:inherited;
    const auto part=static_cast<int>(object.number("collisionPart").value_or(0));
    std::optional<AircraftBounds> result;
    if(mesh && (own || part>0))
        result=aircraftPartBounds(*mesh,own?0:std::size_t(part));
    for(const auto& attachment:object.children) {
        const auto* child=registry.find(attachment.name);
        if(!child)continue;
        auto bounds=assembledAircraftBounds(registry,library,*child,mesh,depth+1);
        if(!bounds)continue;
        const auto local=obf2::game::childTransform(attachment);
        // The native recursive walk transforms these two stored corners separately.
        const AircraftBounds placed{obf2::transformPoint(local,bounds->low),
                                    obf2::transformPoint(local,bounds->high)};
        if(result)result->include(placed);
        else result=placed;
    }
    return result;
}
