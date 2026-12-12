#pragma once
#include "aircraft_spring.h"
#include "fixed_wing_engine.h"

struct JetSpring {
    obf2::Vec3f previousDisplacement{};

    static obf2::Vec3f fixedWingRest(const obf2::Mat4& parent, obf2::Vec3f localRest) {
        // The stock spring rotates the attachment into a float direction first.
        // It adds the parent world translation after that store.
        const auto& m=parent.m;
        const auto x=double(localRest.x), y=double(localRest.y), z=double(localRest.z);
        const obf2::Vec3f lever{float((z*m[8]+y*m[4])+x*m[0]),
                                float((x*m[1]+z*m[9])+y*m[5]),
                                float((x*m[2]+z*m[10])+y*m[6])};
        return lever+obf2::Vec3f{m[12],m[13],m[14]};
    }

    // The contact pass has already moved the wheel in world space. BF2 measures
    // that center against the immediate gear parent's attachment before restoring it.
    obf2::Mat4 transmit(const obf2::Mat4& parent,obf2::Vec3f localRest,
                        obf2::Vec3f actualCenter,obf2::Vec3f hullCenter,
                        obf2::Vec3f centerOfMass, float seconds,float gravity,
                        float strength,float damping,AirframeAcceleration& forces,bool fixedWing=false) {
        const auto rest=fixedWing ? fixedWingRest(parent,localRest) : obf2::transformPoint(parent,localRest);
        const auto arm=rest-hullCenter;
        const auto displacement=(arm+hullCenter)-actualCenter;
        const auto acceleration=aircraftSpringAcceleration(displacement,previousDisplacement,
                                                           seconds,gravity,strength,damping);
        forces.addAtWorldPoint({rest,acceleration},hullCenter,centerOfMass);
        previousDisplacement=displacement;
        return obf2::translation(localRest);
    }
};
