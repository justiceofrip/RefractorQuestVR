#pragma once
#include "jet_gear.h"
#include "car_ground_materials.h"
#include "vehicle_hull_terrain.h"

// Static mesh deliveries precede the original terrain vertex pass. Both contribute
// one separation vector and a single set of impulses for the following physics tick.
template<class MeshTrace,class Ground,class TerrainMaterial>
inline VehicleImpactImpulse jetHullContact(const JetGroundSpec& spec,const AircraftBody& body,
        obf2::Vec3f previousPosition,const GroundMaterials& materials,obf2::Vec3f& correction,
        std::vector<VehicleImpactContact>& contacts,MeshTrace&& mesh,Ground&& ground,TerrainMaterial&& materialAt){
    using namespace obf2;
    contacts.clear();
    correction={};
    auto add=[&](size_t vertex,Vec3f point,Vec3f normal,int surface){
        const auto relative=body.velocityAt(point)*-1.f;
        const int hullMaterial=spec.hullMaterials.at(vertex);
        contacts.push_back({point-body.position,normal,relative,vehicleImpactClosingSpeed(normal,relative),
                           materials.meanElasticity(hullMaterial,surface),materials.mean(hullMaterial,surface)});
    };
    const auto origin=previousPosition+transformDirection(body.orientation,spec.collisionOffset);
    for(size_t i=0;i<spec.hullVertices.size();++i){
        const auto tip=body.position+transformDirection(body.orientation,spec.hullVertices[i]);
        const auto hit=mesh(origin,tip);
        if(!hit.hit)continue;
        const float depth=dot(hit.point-tip,hit.normal);
        if(depth<=0)continue;
        mergeHullSeparation(correction,hit.normal*depth);
        add(i,hit.point,hit.normal,hit.material);
    }
    visitVehicleHullTerrain(body,spec.hull.hull,spec.hullVertices,correction,ground,
        [&](size_t i,Vec3f point,Vec3f normal,float){add(i,point,normal,materialAt(point));});
    return vehicleImpactImpulse(contacts);
}
