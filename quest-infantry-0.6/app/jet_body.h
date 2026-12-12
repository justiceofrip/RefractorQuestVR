#pragma once
#include "aircraft_drag.h"

struct JetBodySpec {
    AircraftHullBox hull;
    float mass, drag, gravityModifier;
    obf2::Vec3f dragModifier, inertiaModifier, centerOfMassOffset;
};

struct JetBody {
    AircraftBody body;
    float queuedGravity=0;

    void advance(const JetBodySpec& spec, AircraftBodyForces forces,
                         obf2::Vec3f wind, float signedGravity, float seconds) {
        const auto center=obf2::transformDirection(body.orientation,spec.centerOfMassOffset);
        spec.hull.addAirDrag(body,wind,spec.drag,spec.mass,spec.dragModifier,center,forces);
        body.advance(forces,spec.hull.inverseInertia(),spec.inertiaModifier,seconds);
        // The original awake root queues gravity after applying its accumulated forces.
        queuedGravity=signedGravity*spec.gravityModifier;
    }
};
