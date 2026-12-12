#pragma once
#include "aircraft_body.h"
#include "fixed_wing_engine.h"
#include <limits>
#include <numbers>

struct HelicopterDriveSpec {
    float referenceSpeed=100, differential=10, torque=60;
    float perpendicularSpeed=10000, horizontalGain=1, windmill=0;
    float dampingAngle=-1, dampingAngleFactor=1, dampingSpeed=0, dampingFactor=0;
    float linearSpeedWeight=0;
    bool pureRotation=false;
};

// BF2 samples the authored torque curve at 101 knots, then interpolates the
// neighboring samples for the current RPM. Each stored knot is single precision.
inline double helicopterTorqueCurve(float rpm) {
    constexpr int at[]={0,10,30,60,85,100};
    constexpr float torque[]={.7f,.8f,.9f,1.f,.85f,.7f};
    const auto knot=[&](int index){
        for(int i=1;i<6;++i)if(index<=at[i]){
            const double fraction=double(index-at[i-1])/double(at[i]-at[i-1]);
            return float(torque[i-1]+(torque[i]-double(torque[i-1]))*fraction);
        }
        return torque[5];
    };
    const double location=std::min(std::abs(rpm),1.f)*100.;
    const int index=int(location);
    const double fraction=location-index;
    return (1.-fraction)*knot(index)+fraction*knot(index+1);
}

// The BF2 rotor applies acceleration at its attachment. A tail rotor mirrors the
// application about the hull center to generate a turning moment without drift.
inline float applyHelicopterDrive(const HelicopterDriveSpec& spec, const AircraftBody& body,
        obf2::Vec3f point,obf2::Vec3f direction,obf2::Vec3f up,obf2::Vec3f massOffset,
        float rpm,float bladePitch,float zeroDensityHeight,AirframeAcceleration& total) {
    using namespace obf2;
    constexpr float epsilon=std::numeric_limits<float>::epsilon();
    auto speedAtRotor=body.velocityAt(point);
    if(spec.pureRotation)speedAtRotor=speedAtRotor-body.velocity*(1.f-spec.linearSpeedWeight);
    const double magnitude=std::abs(rpm);
    const double rawDrag=magnitude*rpm+magnitude*.1f;
    const float drag=float(rawDrag);
    const double pushPerUnit=double(3.5f*spec.differential)/.94f;
    const double push=drag*pushPerUnit;
    // The original stores the X and Y drag before applying the axis, and keeps
    // the unrounded Z product until writing the force vector.
    const Vec3f effective{drag*direction.x,drag*direction.y,float(rawDrag*direction.z)};
    const float axialDrag=float(bodyRotation::dotPrecise(effective,direction));
    const float driveTorque=float(pushPerUnit*axialDrag);
    const double availableTorque=spec.torque*helicopterTorqueCurve(rpm);
    const float torqueRatio=float(driveTorque/availableTorque);
    float load=std::clamp(.99f*torqueRatio,-1.25f,1.25f);
    if(std::abs(load)<.001f)load=0;
    const double axialSpeed=bodyRotation::dotPrecise(speedAtRotor,direction);
    float lift=float(push*bladePitch-((1.+std::abs(bladePitch))/spec.referenceSpeed)*axialSpeed);
    direction.y=float((1.-std::clamp(point.y/zeroDensityHeight,0.f,1.f))*direction.y);
    const Vec3f horizontal{body.velocity.x,0,body.velocity.z};
    const double horizontalSpeed=std::sqrt(double(horizontal.z)*horizontal.z+double(horizontal.x)*horizontal.x);
    const float speed=float(horizontalSpeed);
    lift=float((1.-std::clamp(float(horizontalSpeed/spec.perpendicularSpeed),0.f,1.f))*lift);
    if(rpm<epsilon){
        lift*=.05f;
        const float vertical=dot(up,body.velocity);
        if(spec.windmill>epsilon && std::abs(vertical)>3.f)lift+=vertical*spec.windmill;
    }
    const auto apply=[&](Vec3f at,Vec3f force){total.addAtWorldPoint({at,force},body.position,massOffset);};
    if(spec.pureRotation){
        const auto half=direction*(.5f*lift);
        apply(point,half);
        apply((body.position+body.position)-point,half*(-1.f));
        return load;
    }
    if(lift<20.f && spec.dampingAngle>0.f && speed<spec.dampingSpeed){
        if(speed>.01f){
            const double peak=double(spec.dampingSpeed)*.5;
            double dragForce=double(speed)*spec.dampingFactor;
            if(speed>peak)dragForce-=2.*((double(speed)-peak)*spec.dampingFactor);
            const double reciprocal=1./speed;
            const Vec3f unit{float(reciprocal*horizontal.x),0,float(reciprocal*horizontal.z)};
            apply(point,{float(unit.x*dragForce),0,float(unit.z*dragForce)});
        }
        const float tilt=std::acos(std::clamp(up.y,0.f,1.f));
        const float angle=spec.dampingAngle*(std::numbers::pi_v<float>/180.f);
        if(tilt<angle){
            const double phase=double(tilt)/angle/spec.dampingAngleFactor*(std::numbers::pi_v<float>/2.f);
            const double factor=std::sin(std::fmod(phase,2*std::numbers::pi_v<double>));
            direction.x=float(factor*direction.x);
            direction.z=float(factor*direction.z);
        }
    }
    apply(point,direction*lift);
    if(rpm>epsilon){
        const double gain=(double(spec.horizontalGain)-1.)*lift;
        apply(body.position,{float(gain*direction.x),0,float(gain*direction.z)});
    }
    return load;
}
