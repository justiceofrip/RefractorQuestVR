#pragma once
#include "aircraft_drag.h"
#include "boat_drive.h"
#include "boat_floater.h"
#include "boat_hull_water.h"
#include "boat_steering.h"
#include "boat_wing.h"
#include "vehicle_hull_response.h"
#include <optional>
#include <vector>

enum class BoatPartType { Float, Wing, Outboard, Wheel };
struct BoatPart {
    BoatPartType kind;
    obf2::Mat4 attachment;
    std::optional<DriverRig> steering;
    int geometryPart=-1;
    BoatFloater floater{};
    WingMount wing{};
    FixedWingEngineSpec engine{};
};
struct BoatSpec {
    AircraftHullBox hull;
    std::vector<obf2::Vec3f> hullVertices;
    std::vector<int> hullMaterials;
    std::vector<BoatPart> parts;
    obf2::Vec3f collisionOffset, centerOfMassOffset, dragModifier, inertiaModifier;
    float mass, drag, gravityModifier;
};

struct BoatPartsMotion {
    BoatDrive engine;
    std::vector<BoatSteeringMotion> steering;

    template<class HullSpec>
    void addForces(const std::vector<BoatPart>& parts,const HullSpec& spec,const AircraftBody& body,
                   bool driver,float steer,float throttle,obf2::Vec3f wind,float signedGravity,
                   float densityCeiling,float waterHeight,AirframeAcceleration& total) {
        constexpr float dt=1.f/30.f;
        auto pose=body.orientation;
        pose.m[12]=body.position.x;pose.m[13]=body.position.y;pose.m[14]=body.position.z;
        const auto center=obf2::transformDirection(pose,spec.centerOfMassOffset);
        if(steering.empty())steering.resize(parts.size());
        for(size_t i=0;i<parts.size();++i){
            const auto& part=parts[i];
            auto attachment=part.attachment;
            if(part.steering){
                const auto& rig=*part.steering;
                steering[i].advance(rig,driver?steer:0.f,dt,body.orientation,body.angularVelocity);
                attachment=composeAircraftMount(attachment,rig.wheelRotation(steering[i].degrees));
            }
            if(part.kind==BoatPartType::Wheel)continue;
            const auto world=composeAircraftMount(pose,attachment);
            const auto point=obf2::transformPoint(world,{});
            if(part.kind==BoatPartType::Float){
                float lift;
                const auto size=spec.hull.maximum-spec.hull.minimum;
                if(part.floater.acceleration(point.y,waterHeight,body.velocityAt(point).y,signedGravity,
                                             size.x,size.z,spec.drag,spec.mass,lift))
                    total.addAtWorldPoint({point,{0.f,lift,0.f}},body.position,center);
            } else if(part.kind==BoatPartType::Wing){
                const float pitch=part.steering && part.steering->inputAxis==1?steering[i].degrees:0.f;
                const auto pressure=wingPressurePoint(pose,part.wing);
                const auto wing=boatWing(part.wing,pose,pitch,body.velocityAt(pressure),wind,-signedGravity,
                                         densityCeiling,waterHeight,10.f);
                total.addAtWorldPoint({wing.point,wing.acceleration},body.position,center);
            } else {
                const auto power=engine.step(part.engine,composeAircraftMount(world,part.engine.attachment),
                                             body.velocity,waterHeight,densityCeiling,driver,throttle);
                if(engine.propellerEngaged)total.addAtWorldPoint(power,body.position,center);
            }
        }
    }
};

struct BoatChassis {
    AircraftBody body;
    BoatPartsMotion water;
    VehicleImpactImpulse pendingImpact{};
    float depth=0.f, queuedGravity=0.f;
    obf2::Vec3f stepVelocity{};

    void step(const BoatSpec& spec,bool driver,float steer,float throttle,
              obf2::Vec3f wind,float signedGravity,float densityCeiling,float waterHeight) {
        constexpr float dt=1.f/30.f;
        AirframeAcceleration total{{0.f,queuedGravity,0.f},{}};
        water.addForces(spec.parts,spec,body,driver,steer,throttle,wind,signedGravity,densityCeiling,waterHeight,total);
        const auto center=obf2::transformDirection(body.orientation,spec.centerOfMassOffset);
        AircraftBodyForces forces{total.linear,total.rotational,pendingImpact.linear,pendingImpact.angular};
        pendingImpact={};
        spec.hull.addAirDrag(body,wind,spec.drag,spec.mass,spec.dragModifier,center,forces,depth);
        stepVelocity=body.advance(forces,spec.hull.inverseInertia(),spec.inertiaModifier,dt);
        queuedGravity=signedGravity*spec.gravityModifier;
        depth=boatHullWaterDepth(body,spec.hullVertices,waterHeight);
    }
};
