#pragma once
#include "car_gearbox.h"
#include "ground_wheel_tangent.h"

struct TrackedWheelResponse {
    float roll = 0;
    obf2::Vec3f traction{};
    float feedback = 0;
    bool sticking = false;

    void advance(obf2::Vec3f forward, obf2::Vec3f normal, obf2::Vec3f contactVelocity,
                 obf2::Vec3f hullVelocity, float localX, float rpm, float steering,
                 bool brake, float clutch, float friction, float torque, float differential, float gravity) {
        const auto tangent = groundWheel::contactTangent(contactVelocity, normal, gravity);
        const float speedFactor = float(std::clamp(1.0 - std::sqrt(groundWheel::squaredLength(hullVelocity))/20.0, 0.0, 1.0));
        const float turn = speedFactor*1.5f;
        const float ratio = localX == 0 ? rpm : float(std::clamp(double(rpm)*(1.0 + (localX<0 ? turn : -turn)*double(steering)), -1.0, 1.0));
        // The six stock tracked engines use one forward gear. Its native speed divisor is 4.
        const float target = float((differential*3.5/4.0)*ratio);
        const float coasting = .5f*clutch;
        const float coupling=1.f-coasting;
        auto command=brake?obf2::Vec3f{}:obf2::Vec3f{
            (forward.x*target)*coupling,(forward.y*target)*coupling,float(double(forward.z)*target*coupling)};
        command = command + groundWheel::projectOnto(tangent,forward)*coasting;
        const auto projectedCommand=groundWheel::projectOnto(command,normal);
        const double x=double(command.x)-projectedCommand.x;
        const double y=double(command.y)-projectedCommand.y;
        const double z=double(command.z)-projectedCommand.z;
        roll=float(z*forward.z+y*forward.y+x*forward.x);
        obf2::Vec3f limited{float(x-tangent.x),float(y-tangent.y),float(z-tangent.z)};
        auto limit = [&](float cap) {
            const float square=float(groundWheel::squaredLength(limited));
            if(square<=double(cap)*cap || square<=.00000100000011f)return false;
            const double scale=std::abs(cap)/std::sqrt(double(square));
            limited={float(limited.x*scale),float(limited.y*scale),float(limited.z*scale)};
            return true;
        };
        const double support=double(normal.y)*friction;
        if(sticking){
            if(limit(float(.736499965f*support))){sticking=false;limit(float(.490999997f*support));}
        } else if(!limit(float(.490999997f*support)))sticking=true;
        traction=limited*30.f;
        const float projected=float(double(limited.z)*forward.z+double(limited.y)*forward.y+double(limited.x)*forward.x);
        const float scaled=float(double(projected)*(double(differential)*3.5/.94f));
        const float load=float(scaled/(groundEngine::torqueCurve(rpm)*torque));
        feedback = rpm<0 ? std::clamp(load,-1.f,0.f) : std::clamp(load,0.f,1.f);
    }
};
