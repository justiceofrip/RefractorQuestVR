#pragma once
#include "car_wheel.h"
#include "track_uv_motion.h"
#include "boat_chassis.h"
#include "vehicle_rotation.h"
#include "tracked_drive.h"
#include "tracked_spring.h"
#include "ground_wheel_forces.h"
#include "vehicle_hull_response.h"
#include "ground_engine_telemetry.h"
#include "aircraft_drag.h"
#include "aircraft_spring.h"
#include <array>
#include <optional>
#include <vector>

struct CarWheelJoint { obf2::Mat4 rest; bool steering=false; };
inline obf2::Mat4 composeWheelPose(const obf2::Mat4& parent,const obf2::Mat4& local){
    obf2::Mat4 result=obf2::Mat4::identity();
    for(size_t column=0;column<4;++column){
        for(size_t row=0;row<3;++row){
            const auto p=local.m+column*4;
            result.m[column*4+row]=float(double(p[0])*parent.m[row]+double(p[1])*parent.m[4+row]
                +double(p[2])*parent.m[8+row]+(column==3?parent.m[12+row]:0.f));
        }
    }
    return result;
}
struct CarWheelPlacement {
    obf2::Mat4 mount;
    float radius, strength, damping, turnLower, turnUpper, turnAcceleration;
    int material, grip;
    std::vector<obf2::Vec3f> contactVertices;
    std::vector<CarWheelJoint> joints;
    questmap::TrackUvSettings trackUv;
    float steeringAngle(float previous,float input,float dt) const {
        if((previous>0 && input<.05f) || (previous<0 && input>-.05f))previous=0.f;
        const double target=input>=0 ? double(input)*turnUpper : -double(input)*turnLower;
        const double step=double(turnAcceleration)*dt;
        return float(previous+std::clamp(target-previous,-step,step));
    }
    obf2::Mat4 parentPose(obf2::Mat4 chassis,float yaw) const {
        for(size_t k=0;k+1<joints.size();++k){
            const auto& joint=joints[k];
            // The steered parent also turns any child spring offset.
            const auto local=(joint.steering && yaw!=0)?composeWheelPose(joint.rest,vehicleRotation(yaw,0.f,0.f)):joint.rest;
            chassis=composeWheelPose(chassis,local);
        }
        return chassis;
    }
};

struct CarChassisSpec {
    CarGearboxSpec gearbox;
    std::optional<TrackedEngineSettings> tracked;
    float trackTorque=0;
    CarTireSpec tire;
    std::vector<BoatPart> waterParts;
    obf2::Vec3f centerOfMassOffset{};
    std::vector<CarWheelPlacement> wheels;
    AircraftHullBox hull;
    std::vector<obf2::Vec3f> hullVertices;
    obf2::Vec3f collisionOffset;
    std::vector<int> hullMaterials;
    struct GroundAudioRole { unsigned wheel; int material; };
    std::array<GroundAudioRole,2> groundAudioRoles{};
    unsigned groundAudioRoleCount=0;
    float mass, drag, gravityModifier;
    obf2::Vec3f inertiaModifier, dragModifier;
};

struct CarWheelContact {
    obf2::Vec3f point, normal, displacement;
    float materialFriction=0, materialResistance=0;
};

struct CarChassis {
    AircraftBody body;
    BoatPartsMotion water;
    float waterDepth=0;
    obf2::Vec3f stepVelocity{};
    CarGearbox engine;
    TrackedEngineState trackEngine;
    TrackedEngineContact previousTrackContact{};
    static constexpr size_t maxWheels=14;
    std::array<TrackedWheelResponse,maxWheels> trackWheels{};
    std::array<questmap::TrackUvMotion,maxWheels> trackUvMotions{};
    void updateTrackUvs(const CarChassisSpec& spec,questmap::TrackUvPalette& palette){
        auto hull=body.orientation;
        hull.m[12]=body.position.x;hull.m[13]=body.position.y;hull.m[14]=body.position.z;
        for(size_t i=0;i<spec.wheels.size();++i){
            const auto& wheel=spec.wheels[i];
            if(wheel.trackUv.translationIndex<0 && wheel.trackUv.rotationIndex<0)continue;
            const auto spring=composeWheelPose(wheel.parentPose(hull,steering[i]),wheel.joints.back().rest);
            trackUvMotions[i].advance(wheel.trackUv,{spring.m[12],spring.m[13],spring.m[14]},
                {spring.m[8],spring.m[9],spring.m[10]},palette);
        }
    }
    std::array<float,maxWheels> spin{}, steering{};
    std::array<obf2::Vec3f,maxWheels> previousDisplacement{};
    float feedback=0, queuedGravity=0;
    bool powered=false, inputActive=false;
    VehicleImpactImpulse pendingImpact{};
    obf2::Vec3f lastHullCorrection{};
    GroundEngineTelemetry telemetry() const {
        return {powered,inputActive,engine.rpm,engine.clutch,engine.gear};
    }

    // The collector supplies the contact manifold for each wheel's vehicle layer.
    template<class Collect>
    void step(const CarChassisSpec& spec, bool hasDriver, float steer, float throttle,
              float gravity, obf2::Vec3f wind, Collect&& collect,float densityCeiling=1000.f,float waterHeight=0.f) {
        constexpr float dt=1.f/30.f;
        powered=hasDriver;
        if(!powered){steer=0;throttle=0;}
        inputActive=throttle!=0;
        const auto forward=obf2::transformDirection(body.orientation,{0,0,1});

        const auto pose=obf2::translation(body.position)*body.orientation;
        AircraftBodyForces out{};
        out.impulse=pendingImpact.linear;out.angularImpulse=pendingImpact.angular;
        pendingImpact={};
        out.acceleration.y=queuedGravity;
        if (spec.tracked) {
            trackEngine.advance(*spec.tracked,steer,throttle,feedback,previousTrackContact,body.velocity.x,
                                body.velocity.y,body.velocity.z,body.angularVelocity.y,dt,out.angularAcceleration.y,powered);
            engine.rpm=trackEngine.rpm;
            engine.gear=1;
            engine.clutch=0;
            previousTrackContact={};
        } else {
            engine.advance(spec.gearbox,throttle,feedback,forward.y,dot(body.velocity,forward),dt,powered);
        }
        int contacts=0, drivenContacts=0;
        feedback=0;
        for(size_t i=0;i<spec.wheels.size();++i){
            const auto& wheel=spec.wheels[i];
            steering[i]=wheel.steeringAngle(steering[i],steer,dt);
            const auto parent=wheel.parentPose(pose,steering[i]);
            const auto& mount=wheel.joints.back().rest;
            const auto basis=composeWheelPose(parent,mount);
            const auto contact=collect(i,basis,body,dt);
            auto rest=obf2::transformPoint(basis,{});
            if(spec.tracked){
                // The spring stores its rotated attachment before adding the parent position.
                const auto local=obf2::transformPoint(mount,{});
                const obf2::Vec3f rotated{
                    float((double(parent.m[8])*local.z+double(parent.m[4])*local.y)+double(parent.m[0])*local.x),
                    float((double(parent.m[1])*local.x+double(parent.m[9])*local.z)+double(parent.m[5])*local.y),
                    float((double(parent.m[2])*local.x+double(parent.m[10])*local.z)+double(parent.m[6])*local.y)};
                rest=obf2::transformPoint(parent,{})+rotated;
            }
            const obf2::Vec3f compression=contact?contact->displacement:obf2::Vec3f{};
            // The PC legacy wheel applies material resistance before this spring pushes its parent.
            if(spec.tracked && contact && !(wheel.grip & NoTraction) && contact->materialResistance>0) {
                const auto relative=body.velocityAt(contact->point);
                const auto tangent=groundWheel::contactTangent(relative,contact->normal,gravity);
                out.acceleration=AircraftBody::trim(out.acceleration-tangent*contact->materialResistance);
            }
            const auto suspension=aircraftSpringAcceleration(compression,previousDisplacement[i],dt,gravity,wheel.strength,wheel.damping);
            out.acceleration=out.acceleration+suspension;
            out.angularAcceleration=out.angularAcceleration+bodyRotation::crossPrecise(rest-body.position,suspension);
            if(spec.tracked) {
                out.acceleration=AircraftBody::trim(out.acceleration);
                out.angularAcceleration=AircraftBody::trim(out.angularAcceleration);
            }
            previousDisplacement[i]=compression;
            if(!contact)continue;
            if(spec.tracked) {
                if(wheel.grip & NoTraction)continue;
                const auto relative=body.velocityAt(contact->point);
                const auto localX=wheel.mount.m[12];
                auto& response=trackWheels[i];
                response.advance(obf2::transformDirection(basis,{0,0,1}),contact->normal,relative,
                    body.velocity,localX,trackEngine.rpm,trackEngine.steering,trackEngine.braking,engine.clutch,
                    contact->materialFriction,spec.trackTorque,spec.tracked->differential,gravity);
                spin[i]=response.roll;
                feedback=trackEngine.rpm<0?std::min(feedback,response.feedback):std::max(feedback,response.feedback);
                previousTrackContact.totalSurfaceResponse+=contact->materialFriction;
                ++previousTrackContact.count;
                previousTrackContact.sides|=localX<0?1u:(localX>0?2u:0u);
                addGroundWheelForce(out,contact->point-body.position,response.traction,contacts++);
                continue;
            }
            const auto tire=advanceGroundedWheel(spec.gearbox,spec.tire,engine,throttle,spin[i],wheel.radius,
                spec.mass,gravity,contact->materialFriction,contact->normal,body.velocityAt(contact->point),
                obf2::transformDirection(basis,{0,0,1}),obf2::transformDirection(basis,{1,0,0}),wheel.grip);
            spin[i]=tire.angularSpeed;
            feedback+=tire.engineFeedbackRpm;
            if(wheel.grip & Driven)++drivenContacts;
            if(wheel.grip & NoTraction)continue;
            auto force=tire.friction*30.f;
            addGroundWheelForce(out,contact->point-body.position,force,contacts);
            ++contacts;
        }
        if(drivenContacts)feedback/=drivenContacts;
        const auto center=obf2::transformDirection(body.orientation,spec.centerOfMassOffset);
        if(!spec.waterParts.empty()){
            AirframeAcceleration total{out.acceleration,out.angularAcceleration};
            water.addForces(spec.waterParts,spec,body,hasDriver,steer,throttle,wind,gravity,densityCeiling,waterHeight,total);
            out.acceleration=total.linear;
            out.angularAcceleration=total.rotational;
        }
        spec.hull.addAirDrag(body,wind,spec.drag,spec.mass,spec.dragModifier,center,out,waterDepth);
        stepVelocity=body.advance(out,spec.hull.inverseInertia(),spec.inertiaModifier,dt);
        queuedGravity=gravity*spec.gravityModifier;
        if(!spec.waterParts.empty())
            waterDepth=boatHullWaterDepth(body,spec.hullVertices,waterHeight);
    }
};

