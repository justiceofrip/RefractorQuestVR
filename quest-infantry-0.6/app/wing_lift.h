#pragma once
#include "wing_orientation.h"
#include <algorithm>
#include <cmath>

// BF2 WingPhysicsNode lift scalar before the altitude and force clamps.
// The caller supplies the current world normal, air-relative velocity and
// coefficient selected by the wing or its flap.
inline double wingLiftScalar(obf2::Vec3f normal, obf2::Vec3f velocity, float coefficient){
    const float speed=float(std::sqrt((double(velocity.x)*velocity.x+double(velocity.y)*velocity.y)
                                      +double(velocity.z)*velocity.z));
    if(speed==0)return 0;
    const auto unit=velocity*(1.f/speed);
    const double incidence=(double(unit.z)*normal.z+double(unit.x)*normal.x)+double(unit.y)*normal.y;
    const double angle=std::asin(double(std::clamp(float(incidence),-1.f,1.f)))*57.2957763671875f;
    const double response=std::abs(angle)<45. ? angle*(45.-std::abs(angle))*.0019753086380660534f : 0.;
    return (.25*incidence+.75*response)*speed*speed*coefficient*.0025f;
}

struct WingMount {
    obf2::Vec3f position, pressureOffset;
    obf2::Mat4 rotation;
    float wingLift, flapLift, pitchOffset;
};

inline float wingDeflection(const WingMount& wing, float pitch) {
    const double lift = double(wing.wingLift) + wing.flapLift;
    return lift > 0 ? float(double(pitch) * wing.flapLift / lift - wing.pitchOffset) : 0.f;
}

struct WingAcceleration {
    obf2::Vec3f normal, point, acceleration;
};

inline obf2::Vec3f wingPressurePoint(const obf2::Mat4& hull,const WingMount& wing){
    const auto p=wing.position+wing.pressureOffset;
    obf2::Vec3f offset{
        float((double(hull.m[8])*p.z+double(hull.m[4])*p.y)+double(hull.m[0])*p.x),
        float((double(hull.m[1])*p.x+double(hull.m[9])*p.z)+double(hull.m[5])*p.y),
        float((double(hull.m[2])*p.x+double(hull.m[10])*p.z)+double(hull.m[6])*p.y)};
    return offset+obf2::Vec3f{hull.m[12],hull.m[13],hull.m[14]};
}

// Evaluate the airborne branch after the game's control and flap regulator
// have determined the current deflection. Point velocity includes body spin.
inline WingAcceleration airborneWing(const WingMount& wing, const obf2::Mat4& hull,
                                     float pitch, obf2::Vec3f pointVelocity, obf2::Vec3f wind,
                                     float downwardGravity, float densityZeroHeight) {
    const float angle = wingDeflection(wing,pitch);
    const auto orientation = composeAircraftMount(hull, composeAircraftMount(wing.rotation, wingPitchRotation(std::clamp(angle, -360.f, 360.f))));
    const auto normal = obf2::transformDirection(orientation,{0,1,0});
    // BF2 adds this offset in hull coordinates, even when the flap is rotated.
    const auto point = wingPressurePoint(hull,wing);
    const float coefficient = float(double(downwardGravity) * (double(wing.wingLift)+wing.flapLift) * .101833f);
    const float scalar = wingLiftScalar(normal, pointVelocity - wind, coefficient);
    const double density=1.-std::clamp(double(point.y)/densityZeroHeight,0.,1.);
    return {normal, point, normal * float(-std::clamp(scalar*density,-200.,200.))};
}
