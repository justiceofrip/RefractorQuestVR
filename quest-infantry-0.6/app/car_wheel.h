#pragma once
#include "car_gearbox.h"
#include "ground_wheel_tangent.h"
#include "obf2/core/math.h"

struct TireFriction {
    float grip, driveMultiplier, peak, dynamicMinimum, slipScale;

    double signedGrip(obf2::Vec3f slip, obf2::Vec3f axis) const {
        // The game applies the slip scale before storing the signed curve input.
        const float scaled = float((double(axis.z)*slip.z + double(axis.y)*slip.y +
                                    double(axis.x)*slip.x)*slipScale);
        const double magnitude = std::abs(double(scaled));
        const double curve = magnitude <= peak ? magnitude/peak :
            std::max(double(dynamicMinimum), (magnitude-1.0)*((1.0-dynamicMinimum)/(peak-1.0))+dynamicMinimum);
        return std::copysign(curve*grip, scaled);
    }

};

struct CarTireSpec {
    float engineTorque, differential, wheelInertia, engineFeedback;
    float brakeTorque, engineBrakeTorque, frictionTorque, frictionMod, slopeTorqueMod;
    bool useClutchedTorque;
    TireFriction longitudinal, lateral;
};

inline obf2::Vec3f groundTireFriction(const CarTireSpec& tire, obf2::Vec3f slip,
        obf2::Vec3f forward, obf2::Vec3f right, float normalY, float materialFriction, bool driven) {
    const double longitudinal = double(float(tire.longitudinal.signedGrip(slip,forward))) *
                                (driven?tire.longitudinal.driveMultiplier:1.f);
    const double lateral = tire.lateral.signedGrip(slip,right)*(driven?tire.lateral.driveMultiplier:1.f);
    const double upright = std::max(0.f,normalY);
    const double surface = double(float(upright*upright*upright*upright))*materialFriction;
    // Each stored direction component rounds once before the game applies ground and tire friction.
    const float x = float(longitudinal*forward.x + lateral*right.x);
    const double y = double(float(longitudinal*forward.y)) + lateral*right.y;
    const float z = float(longitudinal*forward.z) + float(lateral*right.z);
    const obf2::Vec3f force{float(x*surface),float(y*surface),float(z*surface)};
    return driven?force*tire.frictionMod:force;
}

enum CarWheelGrip { FreeRolling = 4, Driven = 8, NoTraction = 128 };

struct CarTireResponse {
    obf2::Vec3f friction;
    float angularSpeed, engineFeedbackRpm;
};

inline CarTireResponse advanceGroundedWheel(const CarGearboxSpec& spec, const CarTireSpec& tire,
        const CarGearbox& engine, float throttle, float angularSpeed, float radius,
        float bodyMass, float worldGravity, float materialFriction, obf2::Vec3f normal,
        obf2::Vec3f contactVelocity, obf2::Vec3f forward, obf2::Vec3f right, int grip=Driven) {
#if defined(__clang__)
    // Preserve the original wheel speed rounding before subtracting contact velocity.
    #pragma clang fp contract(off)
#endif
    constexpr float tick = 1.f / 30.f;
    radius = std::max(.1f, radius);
    contactVelocity = groundWheel::contactTangent(contactVelocity,normal,worldGravity);
    if (!(grip & Driven)) {
        auto slip = contactVelocity * -1.f;
        if (grip & (FreeRolling | NoTraction)) {
            const auto sideways = right - groundWheel::projectOnto(right,normal);
            const auto sideVelocity = groundWheel::projectOnto(contactVelocity,sideways);
            const auto rolling=contactVelocity-sideVelocity;
            const float speed=float(double(rolling.x)*forward.x+double(rolling.y)*forward.y+double(rolling.z)*forward.z);
            angularSpeed=speed/radius;
            slip = sideVelocity * -1.f;
        }
        if (grip & NoTraction) return {{},angularSpeed,0.f};
        return {groundTireFriction(tire,slip,forward,right,normal.y,materialFriction,false),angularSpeed,0.f};
    }
    const double ratio = spec.gearRatio(engine.gear);
    const float demand = engine.gear ? std::max(0.f,throttle) : std::min(0.f,throttle);
    const double currentTorque = groundEngine::torqueCurve(engine.rpm)*tire.engineTorque *
                                 (tire.useClutchedTorque?engine.clutch:1.f)*demand;
    const float engineTorque = float(currentTorque*float(ratio)*tire.differential*1.75f);
    const float quarterMass = .25f*bodyMass;
    const double gravityLoad = double(worldGravity)*quarterMass;
    const double normalLoad = gravityLoad*normal.y;
    const float offX = float(-normalLoad*normal.x), offZ = float(-normalLoad*normal.z);
    const double offY = gravityLoad-float(normalLoad*normal.y);
    const double slopeTorque = (double(offZ)*forward.z+offY*forward.y+double(offX)*forward.x) *
                               radius*(engine.gear==1 ? 0.f : tire.slopeTorqueMod);
    const float driveTorque = float(engineTorque+slopeTorque);
    const float resistance = tire.frictionTorque + (throttle == 0 ? tire.engineBrakeTorque : 0.f) +
        (engine.braking ? tire.brakeTorque : 0.f);
    auto spin = [&](float torque) {
        const double invInertia = 1.0/(2.f*tire.wheelInertia);
        const float next = float(angularSpeed+invInertia*torque*tick);
        const double drag = double(float(invInertia))*resistance*tick;
        return std::copysign(std::max(0.0,std::abs(double(next))-drag),next);
    };
    const obf2::Vec3f along = groundWheel::forwardTangent(forward,normal);
    const double freeSpin=spin(driveTorque);
    const obf2::Vec3f speed{float(along.x*freeSpin),float(along.y*freeSpin),float(along.z*freeSpin)};
    const obf2::Vec3f slip{speed.x*radius-contactVelocity.x,speed.y*radius-contactVelocity.y,
                           float(double(speed.z)*radius-contactVelocity.z)};
    const auto friction = groundTireFriction(tire,slip,forward,right,normal.y,materialFriction,true);
    const double reaction = (double(friction.y)*forward.y + double(friction.x)*forward.x +
                             double(friction.z)*forward.z)*radius*tire.engineFeedback*quarterMass*-30.f;
    const float rpmPerRad = float(ratio*tire.differential*3.5f*9.5492964f);
    const float maximumSpin = spec.maximumRpm / rpmPerRad;
    const float spinWithLoad = float(spin(float(reaction+float(slopeTorque)+engineTorque)));
    const float limited = engine.gear ? std::clamp(spinWithLoad,0.f,maximumSpin) :
                                        std::clamp(spinWithLoad,-maximumSpin,0.f);
    return {friction,limited,limited*rpmPerRad};
}

