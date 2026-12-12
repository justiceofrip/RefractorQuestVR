#pragma once
#include "aircraft_body.h"
#include "fixed_wing_engine.h"
#include <cmath>

// The original aircraft use the legacy Spring response. On these two jets a
// spring's engine lookup walks its parents and finds no Car or Plane engine.
struct JetTireForces {
    obf2::Vec3f traction,resistance;
};
struct JetTireResponse {
    bool sticking=false;
    float wheelSpeed=0;

    int wheelMode(int grip,bool pilot){
        if(!(grip&0x10))return grip;
        if(pilot)return 0x14;
        wheelSpeed*=.9f;
        return 0x12;
    }

    void clearContact(int grip,bool pilot){
        wheelMode(grip,pilot);
        sticking=false;
    }

    template<bool fixedWing=true>
    JetTireForces contact(int grip,bool active,float gravity,float friction,float rollingResistance,
                        obf2::Vec3f right,obf2::Vec3f forward,obf2::Vec3f normal,
                        obf2::Vec3f contactVelocity) {
        using namespace obf2;
        const int flags=wheelMode(grip,active);
        if constexpr(fixedWing)contactVelocity.y=float(double(gravity)*(1.f/30.f)+contactVelocity.y);
        else contactVelocity.y+=gravity*(1.f/30.f);
        auto project=[](Vec3f value,Vec3f direction) {
            if constexpr(!fixedWing) {
                const float square=dot(direction,direction);
                return square>1.1920929e-7f?direction*(dot(value,direction)/square):Vec3f{};
            }
            const double square=(double(direction.x)*direction.x+double(direction.y)*direction.y)+double(direction.z)*direction.z;
            if(square<=1.1920929e-7f)return Vec3f{};
            const double projection=((double(value.x)*direction.x+double(value.z)*direction.z)+double(value.y)*direction.y)/square;
            return Vec3f{float(direction.x*projection),float(direction.y*projection),float(direction.z*projection)};
        };
        const auto tangent=contactVelocity-project(contactVelocity,normal);
        auto demand=tangent;
        if(flags&4) {
            const auto sideways=right-project(right,normal);
            demand=project(tangent,sideways);
            const auto rolling=tangent-demand;
            if constexpr(fixedWing)
                wheelSpeed=float((double(rolling.z)*forward.z+double(rolling.y)*forward.y)+double(rolling.x)*forward.x);
            else wheelSpeed=dot(rolling,forward);
        }
        demand=demand*-1.f;
        auto limit=[](Vec3f& v,float cap) {
            if constexpr(!fixedWing) {
                const float square=dot(v,v);
                if(square>cap*cap && square>1.00000011e-6f) {
                    v=v*(std::abs(cap)/std::sqrt(square));
                    return true;
                }
                return false;
            }
            const float sq=float((double(v.x)*v.x+double(v.y)*v.y)+double(v.z)*v.z);
            if(sq>double(cap)*cap && sq>1.00000011e-6f) {
                const double scale=std::abs(cap)/std::sqrt(double(sq));
                v={float(v.x*scale),float(v.y*scale),float(v.z*scale)};
                return true;
            }
            return false;
        };
        const auto strength=[&] {
            if constexpr(fixedWing)return double(normal.y)*friction;
            else return normal.y*friction;
        }();
        if(sticking){
            if(limit(demand,.736499965f*strength)){
                sticking=false;
                limit(demand,.490999997f*strength);
            }
        }else if(!limit(demand,.490999997f*strength)){
            sticking=true;
        }
        return {demand*30.f,rollingResistance>0.f?tangent*-rollingResistance:Vec3f{}};
    }
};

// BF2 sums the rolling resistance, applied at the body origin. Wheel traction
// and its moment about the body origin are averaged over the contacting wheels.
struct JetTireTick {
    unsigned count=0;
    AircraftBodyForces forces{};
    template<bool fixedWing=true>
    void add(const JetTireForces& source,obf2::Vec3f point,obf2::Vec3f hull,obf2::Vec3f centerOfMass) {
        using namespace obf2;
        const float prior=float(count),inverse=1.f/float(count+1);
        AirframeAcceleration direct{forces.acceleration,forces.angularAcceleration};
        direct.addAtWorldPoint({{},source.resistance},{},centerOfMass);
        forces.acceleration=direct.linear;
        forces.angularAcceleration=direct.rotational;
        if constexpr(!fixedWing) {
            auto average=[&](Vec3f previous,Vec3f next){return (previous*prior+next)*inverse;};
            forces.externalAcceleration=average(forces.externalAcceleration,source.traction);
            forces.externalAngularAcceleration=average(forces.externalAngularAcceleration,cross(point-hull,source.traction));
            ++count;
            return;
        }
        // The original stores the Y/Z partial sums before applying the reciprocal.
        auto& linear=forces.externalAcceleration;
        const auto a=source.traction;
        linear={float((double(linear.x)*prior+a.x)*inverse),
                float(double(linear.y*prior)+a.y)*inverse,float(double(linear.z*prior)+a.z)*inverse};
        const float x=point.x-hull.x;
        const double y=double(point.y)-hull.y,z=double(point.z)-hull.z;
        const float momentX=float(y*a.z-z*a.y),momentZ=float(double(x)*a.y-y*a.x);
        const double momentY=z*a.x-double(x)*a.z;
        auto& turn=forces.externalAngularAcceleration;
        turn={float(double(turn.x)*prior+momentX)*inverse,
              float(turn.y*prior+momentY)*inverse,
              float((double(turn.z*prior)+momentZ)*inverse)};
        ++count;
    }
};
