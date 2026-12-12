#pragma once
#include "aircraft_drag.h"
#include "vehicle_hull_response.h"
#include "vehicle_surface_ray.h"
#include <algorithm>
#include <cmath>
#include <span>

// Vehicle collision LOD vertices use the body's orientation, in archive order.
// Report the point on the terrain: BF2 uses that point for velocity and angular impulse.
template<class Ground, class Contact>
void visitVehicleHullTerrain(const AircraftBody& body, const AircraftHullBox& bounds,
                            std::span<const obf2::Vec3f> vertices, obf2::Vec3f& correction,
                            Ground&& ground, Contact&& contact) {
    using namespace obf2;
    if(vertices.size()>10){
        const float clearance=1.43f*std::max({std::abs(bounds.minimum.x),std::abs(bounds.maximum.x),
                                              std::abs(bounds.minimum.y),std::abs(bounds.maximum.y)});
        const auto forward=transformDirection(body.orientation,{0,0,1});
        auto aboveGround=[&](float extent){
            const auto end=body.position+forward*extent;
            return end.y-clearance>ground(end).height;
        };
        if(aboveGround(bounds.maximum.z) && aboveGround(bounds.minimum.z))return;
    }
    for(size_t i=0;i<vertices.size();++i){
        const auto tip=body.position+vehicleSurfaceDirection(body.orientation,vertices[i]);
        const auto surface=ground(tip);
        const float depth=surface.height-tip.y;
        if(depth<0 || (vertices.size()<=3 && depth<=correction.y))continue;
        mergeHullSeparation(correction,surface.normal*depth);
        const Vec3f point{tip.x,surface.height,tip.z};
        contact(i,point,surface.normal,depth);
    }
}

