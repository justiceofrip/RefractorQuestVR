#pragma once
#include "aircraft_rotor.h"
#include "aircraft_mount.h"
#include "car_gearbox.h"

// Inputs and output use native BF2 world axes. A rigid body receives the
// single-engine acceleration at its engine origin before any active afterburner.
struct FixedWingDrive {
    obf2::Vec3f acceleration;
    float load;
};

inline FixedWingDrive fixedWingDrive(const obf2::Vec3f& forward, const obf2::Vec3f& velocity,
                                     float rpm, float height, float zeroDensityHeight,
                                     float referenceSpeed, float differential, float torque) {
    const double density = 1. - std::clamp(height / zeroDensityHeight, 0.f, 1.f);
    const float speed = float((double(forward.y)*velocity.y + double(forward.z)*velocity.z)
                             + double(forward.x)*velocity.x);
    const double relative = rpm - density * (double(speed) / referenceSpeed);
    const float drag = float(relative * std::abs(relative) + .1f * double(std::abs(rpm)));
    const double ratio = (3.5f * differential) / double(.94f);
    const double push = double(drag) * ratio;
    const obf2::Vec3f acceleration{float(forward.x*push),float(forward.y*push),float(forward.z*push)};
    // For feedback BF2 projects the unscaled, already stored drag vector. It
    // applies the gearbox ratio before dividing by the current torque curve.
    const auto unscaled = forward * drag;
    const float projected = float((double(unscaled.z)*forward.z + double(unscaled.y)*forward.y)
                                 + double(unscaled.x)*forward.x);
    const float outputTorque = float(projected * ratio);
    const float fraction = float(outputTorque / (double(torque)*groundEngine::torqueCurve(rpm)));
    float load = .99f * fraction;
    if(std::abs(load) < .001f)load = 0;
    return {acceleration, load};
}

struct FixedWingEngineSpec {
    float lowerLimit, upperLimit, acceleration;
    float referenceSpeed, differential, torque;
    obf2::Mat4 attachment;
};

struct EnginePointAcceleration {
    obf2::Vec3f point, acceleration;
};

struct AirframeAcceleration {
    obf2::Vec3f linear{}, rotational{};

    void addAtWorldPoint(const EnginePointAcceleration& engine, obf2::Vec3f hullPosition,
                         obf2::Vec3f worldCenterOfMassOffset) {
        const float armX = (engine.point.x - hullPosition.x) - worldCenterOfMassOffset.x;
        const float armY = float(double(engine.point.y) - hullPosition.y - worldCenterOfMassOffset.y);
        const double armZ = double(engine.point.z) - hullPosition.z - worldCenterOfMassOffset.z;
        const auto a = engine.acceleration;
        // BF2 stores each moment before adding it to the running body torque.
        const obf2::Vec3f moment{
            float(double(armY) * a.z - armZ * a.y),
            float(armZ * a.x - double(armX) * a.z),
            float(double(armX) * a.y - double(armY) * a.x)
        };
        linear = trim(linear + engine.acceleration);
        rotational = trim(rotational + moment);
    }
private:
    static obf2::Vec3f trim(obf2::Vec3f value) {
        if(std::abs(value.x) < 1.e-6f)value.x = 0;
        if(std::abs(value.y) < 1.e-6f)value.y = 0;
        if(std::abs(value.z) < 1.e-6f)value.z = 0;
        return value;
    }
};

struct FixedWingEngine {
    float roll = 0, rpm = 0, load = 0;
    EnginePointAcceleration step(const FixedWingEngineSpec& spec, const obf2::Mat4& hull,
                          const obf2::Vec3f& velocity, float zeroDensityHeight,
                          bool powered, float throttle) {
        constexpr float tick = 1.f / 30.f;
        const float limit = spec.upperLimit;
        const double target = powered ? double(throttle)*limit : 0.;
        const double increment = double(std::abs(spec.acceleration))*tick;
        if(target>roll)roll=std::min(float(target),float(double(roll)+increment));
        else if(target<roll)roll=std::max(float(target),float(double(roll)-increment));
        roll=std::clamp(roll,spec.lowerLimit,limit);
        rpm = powered ? float(std::clamp(double(rpm) + .05f * (double(roll / limit) - load - .5 * rpm), -1.,double(1.2f))) : 0.f;
        if(std::abs(rpm) < .01f)rpm = 0;
        const auto engine = composeAircraftMount(hull,spec.attachment);
        const obf2::Vec3f point = obf2::transformPoint(engine,{0,0,0});
        const auto forward = obf2::transformDirection(engine,{0,0,1});
        const auto drive = fixedWingDrive(forward, velocity, rpm, point.y, zeroDensityHeight,
                                          spec.referenceSpeed, spec.differential, spec.torque);
        load = drive.load;
        return {point,drive.acceleration};
    }
};
