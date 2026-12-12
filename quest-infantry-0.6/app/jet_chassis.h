#pragma once
#include "jet_gear.h"
#include "jet_afterburner.h"
#include "helicopter_rig.h"
#include "jet_hull_contact.h"
#include "jet_spring.h"
#include "jet_tire.h"
#include "car_ground_materials.h"
#include "jet_drives.h"
#include "jet_wings.h"
#include "vehicle_wheel_probe.h"
#include "vehicle_surface_ray.h"
#include "spring_terrain.h"
#include "spring_contact_projection.h"

struct JetGearState {
    JetSpring suspension;
    JetTireResponse tire;
    // Collision corrections are stored on the child in gear-parent coordinates.
    obf2::Vec3f localOffset{};
    SpringTerrainContact contact{};
};

struct JetChassis {
    JetBody rigid;
    JetAfterburner afterburner;
    HelicopterRig helicopter;
    JetTireTick groundForces;
    VehicleImpactImpulse pendingImpact{};
    std::vector<VehicleImpactContact> hullContacts;
    obf2::Vec3f hullCorrection{};
    std::vector<JetGearJointState> joints;

    template<class Height>
    void advanceJoints(const JetGroundSpec& spec,float yaw,Height&& groundHeight) {
        using namespace obf2;
        const bool first=joints.empty();
        if(first)joints.resize(spec.joints.size());
        const auto hull=pose();
        const float speedSquared=dot(rigid.body.velocity,rigid.body.velocity);
        for(size_t i=0;i<joints.size();++i){
            const auto& node=spec.joints[i];
            auto& state=joints[i];
            const auto parent=node.parent<0?Mat4::identity():joints[node.parent].pose;
            const auto mount=parent*node.attachment;
            if(node.kind==JetGearKind::LandingGear){
                const auto position=transformPoint(hull,transformPoint(mount,{}));
                state.movement.advance(node.settings,position.y-groundHeight(position),
                    speedSquared,first);
            }else if(node.kind==JetGearKind::Steering){
                state.movement.axes[0].advance(node.settings.axes[0],yaw);
            }
            const auto& angles=state.movement.axes;
            const auto motion=rotationYawPitchRoll(angles[0].pitch,angles[1].pitch,angles[2].pitch);
            state.relativePose=composeAircraftMount(node.attachment,motion);
            state.pose=composeAircraftMount(parent,state.relativePose);
        }
    }
    obf2::Mat4 gearParent(const JetGroundSpec& spec,const JetSpringSpec& spring) const {
        const auto parent=spec.joints.at(spring.joint).parent;
        return parent<0?obf2::Mat4::identity():joints.at(parent).pose;
    }
    // Each nested gear object transforms its local pose through its immediate parent.
    // The spring collision reader then uses the mounted wheel's stored world origin.
    void updateGearWorld(const JetGroundSpec& spec,const obf2::Mat4& hull) {
        for(size_t i=0;i<joints.size();++i){
            const int parent=spec.joints[i].parent;
            joints[i].worldPose=composeAircraftMount(parent<0?hull:joints[parent].worldPose,joints[i].relativePose);
        }
    }
    std::vector<JetGearState> gear;

    obf2::Mat4 pose() const {
        return obf2::translation(rigid.body.position)*rigid.body.orientation;
    }

    template<class MeshTrace,class TerrainSample,class TerrainMaterial>
    void collideGear(const JetGroundSpec& spec, obf2::Vec3f parentCorrection,
                     bool pilot,float gravity,const GroundMaterials& materials,
                     MeshTrace&& mesh,TerrainSample&& terrain,TerrainMaterial&& terrainMaterial) {
        // Rotorcraft retain their independently qualified ground start. The fixed-wing
        // contact calculations are measured against the two Clean Sweep runway sorties.
        if(helicopter.joints.empty())
            collideGearFor<true>(spec,parentCorrection,pilot,gravity,materials,mesh,terrain,terrainMaterial);
        else
            collideGearFor<false>(spec,parentCorrection,pilot,gravity,materials,mesh,terrain,terrainMaterial);
    }

    template<bool fixedWing,class MeshTrace,class TerrainSample,class TerrainMaterial>
    void collideGearFor(const JetGroundSpec& spec, obf2::Vec3f parentCorrection,
                     bool pilot,float gravity,const GroundMaterials& materials,
                     MeshTrace&& mesh,TerrainSample&& terrain,TerrainMaterial&& terrainMaterial) {
        using namespace obf2;
        auto& body=rigid.body;
        const auto matrix=pose();
        updateGearWorld(spec,matrix);
        const auto massOffset=transformDirection(matrix,spec.hull.centerOfMassOffset);
        groundForces={};
        const auto right=transformDirection(matrix,{1,0,0});
        const auto up=transformDirection(matrix,{0,1,0});
        const auto forward=transformDirection(matrix,{0,0,1});
        for(size_t i=0;i<gear.size();++i) {
            auto& state=gear[i];
            const auto& spring=spec.springs[i];
            const auto parentId=spec.joints[spring.joint].parent;
            const auto& parent=parentId<0?matrix:joints[parentId].worldPose;
            const auto& wheel=joints[spring.joint].worldPose;
            const auto center=parentId<0?transformPoint(matrix,spring.localRest):Vec3f{wheel.m[12],wheel.m[13],wheel.m[14]};
            auto& contact=state.contact;
            contact={};
            int groundMaterial=0;
            Vec3f meanVelocity{},meanOffset{};
            // The native manifold averages point velocity and wheel-relative contact offset
            // independently. The material pair comes from its last accepted contact.
            auto accepted=[&](Vec3f point,int material){
                const auto prior=contact.count-1;
                auto average=[&](Vec3f previous,Vec3f sample) {
                    if constexpr(fixedWing)return SpringTerrainContact::average(previous,sample,prior);
                    else return AircraftBody::trim((previous*float(prior)+sample)*(1.f/float(contact.count)));
                };
                meanVelocity=average(meanVelocity,body.velocityAt(point));
                meanOffset=average(meanOffset,point-center);
                groundMaterial=material;
            };
            for(unsigned ray=0;ray<spring.probes.size();++ray) {
                const auto segment=vehicleWheelProbe(ray,std::abs(spring.probes[0].y),body.position,right,center,up,forward);
                const auto end=segment.origin+segment.delta;
                const auto hit=mesh(segment.origin,segment.delta);
                const float depth=hit.penetration>=0.f?hit.penetration:dot(hit.point-end,hit.normal);
                if(hit.hit && contact.addMeshContact(hit.point,hit.normal,depth))
                    accepted(hit.point,hit.material);
            }
            for(const auto& vertex:spring.probes) {
                const auto tip=center+(fixedWing?vehicleSurfaceDirection(matrix,vertex):transformDirection(matrix,vertex));
                const auto ground=terrain(tip);
                if(contact.add(tip,ground.height,ground.normal))
                    accepted({tip.x,ground.height,tip.z},terrainMaterial(tip));
            }
            const auto projection=projectSpringContact(contact.normal,contact.correction,parentCorrection);
            const auto shift=projection.offset;
            if(contact.count){
                const auto source=state.tire.contact<fixedWing>(int(spring.grip),pilot,gravity,
                    materials.mean(spring.material,groundMaterial),materials.meanResistance(spring.material,groundMaterial),
                    transformDirection(parent,{1,0,0}),transformDirection(parent,{0,0,1}),projection.normal,meanVelocity);
                groundForces.add<fixedWing>(source,center+shift+meanOffset,body.position,massOffset);
            }else{
                state.tire.clearContact(int(spring.grip),pilot);
            }
            if constexpr(fixedWing)state.localOffset=vehicleSurfaceInverseDirection(parent,shift);
            else state.localOffset={dot(shift,transformDirection(parent,{1,0,0})),
                                    dot(shift,transformDirection(parent,{0,1,0})),
                                    dot(shift,transformDirection(parent,{0,0,1}))};
        }
    }

    // Deployed springs act on the hull at their own mounts. An unoccupied
    // aircraft continues to settle and exposes neutral controls to its children.
    void advance(const JetGroundSpec& spec,std::vector<JetDrive>& engines,std::vector<JetWing>& wings,
                 bool driver,float throttle,JetPilotAxes axes,obf2::Vec3f wind,float gravity,float ceiling,float waterHeight,bool boostHeld=false) {
        using namespace obf2;
        constexpr float seconds=1.f/30.f;
        auto& body=rigid.body;
        const auto hull=pose();
        const auto center=transformDirection(body.orientation,spec.hull.centerOfMassOffset);
        AirframeAcceleration forces{groundForces.forces.acceleration,groundForces.forces.angularAcceleration};
        forces.linear.y+=rigid.queuedGravity;
        if(gear.empty())gear.resize(spec.springs.size());
        const bool fixedWing=!engines.empty();
        if(fixedWing)updateGearWorld(spec,hull);
        for(size_t i=0;i<gear.size();++i) {
            const auto& spring=spec.springs[i];
            auto& state=gear[i];
            const auto parentId=spec.joints[spring.joint].parent;
            Mat4 parent;
            Vec3f actual;
            if(fixedWing){
                parent=parentId<0?hull:joints[parentId].worldPose;
                const auto wheel=composeAircraftMount(parent,translation(spring.localRest+state.localOffset));
                actual={wheel.m[12],wheel.m[13],wheel.m[14]};
            }else{
                parent=hull*gearParent(spec,spring);
                actual=transformPoint(parent,spring.localRest+state.localOffset);
            }
            state.suspension.transmit(parent,spring.localRest,actual,body.position,center,
                                      seconds,gravity,spring.strength,spring.damping,forces,fixedWing);
            state.localOffset={};
        }
        helicopter.advance(body,center,driver,throttle,axes,ceiling,waterHeight,forces);
        const float factor=afterburner.advance(throttle,driver && boostHeld,seconds);
        for(auto& engine:engines){
            engine.contribution=engine.engine.step(engine.spec,hull,body.velocity,ceiling,driver,driver?throttle:0.f);
            if(afterburner.reserve.sprinting)engine.contribution.acceleration=engine.contribution.acceleration*factor;
            forces.addAtWorldPoint(engine.contribution,body.position,center);
        }
        for(auto& wing:wings){
            const auto point=wingPressurePoint(hull,wing.mount);
            wing.advance(hull,driver?axes:JetPilotAxes{},body.velocityAt(point),wind,-gravity,ceiling);
            forces.addAtWorldPoint({wing.contribution.point,wing.contribution.acceleration},body.position,center);
        }
        AircraftBodyForces incoming=groundForces.forces;
        incoming.impulse=pendingImpact.linear;
        incoming.angularImpulse=pendingImpact.angular;
        pendingImpact={};
        incoming.acceleration=forces.linear;
        incoming.angularAcceleration=forces.rotational;
        rigid.advance(spec.hull,incoming,wind,gravity,seconds);
    }
};
