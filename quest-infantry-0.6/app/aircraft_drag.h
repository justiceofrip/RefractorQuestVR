#pragma once
#include "aircraft_body.h"
#include <algorithm>

// Vehicle collision layer of geom 0 after BF2 removes an empty first-person geom.
struct AircraftHullBox {
    obf2::Vec3f minimum, maximum;
    obf2::Vec3f inverseInertia() const {
        const auto d = maximum - minimum;
        const double xx=double(d.x)*d.x, yy=double(d.y)*d.y, zz=double(d.z)*d.z;
        return {float(3./(yy+zz)),float(3./(xx+zz)),float(3./(xx+yy))};
    }
    void addAirDrag(const AircraftBody& body, obf2::Vec3f wind, float drag, float mass,
                    obf2::Vec3f modifier, obf2::Vec3f centerOffset, AircraftBodyForces& out, float waterDepth=0) const {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        const double dx=double(maximum.x)-minimum.x;
        const double dz=double(maximum.z)-minimum.z;
        const float dy=maximum.y-minimum.y;
        const float areas[]={float(dy*dz*.785f*modifier.x),float(dx*dz*.785f*modifier.y),float(dx*dy*.785f*modifier.z)};
        const double fraction=dy>0 ? std::min(double(waterDepth)/dy,1.) : 0.;
        const float fluid=float((1.+25.*fraction)-fraction);
        const auto scaled=body.velocity*fluid;
        const auto relative=scaled-wind;
        const double vx=double(scaled.x)-wind.x;
        const double vy=double(scaled.y)-wind.y;
        const double vz=double(scaled.z)-wind.z;
        const double resistance=double(drag)/mass;
        const float linearScale=float(resistance*std::sqrt(vz*relative.z+vy*vy+vx*vx));
        const float spinScale=float((resistance*std::sqrt(bodyRotation::dotPrecise(body.angularVelocity,body.angularVelocity)))*fluid);
        auto projected=[&](obf2::Vec3f v,int column) {
            const float* b=body.orientation.m+4*column;
            const obf2::Vec3f axis{b[0],b[1],b[2]};
            const double length2=bodyRotation::dotPrecise(axis,axis);
            if(length2<=std::numeric_limits<float>::epsilon())return obf2::Vec3f{};
            const double t=(double(v.x)*axis.x+double(v.z)*axis.z+double(v.y)*axis.y)/length2;
            return obf2::Vec3f{float(t*axis.x),float(t*axis.y),float(t*axis.z)};
        };
        auto dragVector=[&](obf2::Vec3f v,obf2::Vec3f existing,bool angular){
            // BF2 projects onto each current hull axis and limits the velocity lost in one physics tick.
            const double otherAxes=(double(areas[2])+areas[0])*spinScale;
            const double weights[]={angular?(double(areas[2])+areas[1])*spinScale:double(areas[0])*linearScale,
                angular?otherAxes:double(areas[1])*linearScale,
                angular?float(otherAxes):double(areas[2])*linearScale};
            auto a=projected(v,0), b=projected(v,1), c=projected(v,2);
            // The original rounds different components when storing intermediate vectors.
            const obf2::Vec3f first{float(a.x*weights[0]),float(a.y*weights[0]),float(a.z*weights[0])};
            const obf2::Vec3f partial{float(first.x+b.x*weights[1]),first.y+float(b.y*weights[1]),
                                     first.z+float(b.z*weights[1])};
            const double cx=partial.x+c.x*weights[2];
            const double cy=double(partial.y)+float(c.y*weights[2]);
            const float cz=partial.z+float(c.z*weights[2]);
            auto oppose=[](double perTick,float current){
                return float(-30.*(current<0.f?std::max(perTick,double(current)):std::min(perTick,double(current))));
            };
            constexpr float dt=1.f/30.f;
            return obf2::Vec3f{oppose(float(cx*dt),existing.x),oppose(float(cy*dt),existing.y),oppose(double(cz)*dt,existing.z)};
        };
        const auto linear=dragVector(relative,body.velocity,false);
        const auto angular=dragVector(body.angularVelocity,body.angularVelocity,true);
        const float x=float((double(minimum.x)+maximum.x)*.5);
        const float z=float((double(minimum.z)+maximum.z)*.5);
        auto arm=[&](int n,float offset){
            return double(float(double(body.orientation.m[n])*x+double(body.orientation.m[n+8])*z))-offset;
        };
        const double ax=arm(0,centerOffset.x), ay=arm(1,centerOffset.y), az=arm(2,centerOffset.z);
        const obf2::Vec3f torque{float(ay*linear.z-az*linear.y),float(az*linear.x-ax*linear.z),float(ax*linear.y-ay*linear.x)};
        auto add=[](obf2::Vec3f a,obf2::Vec3f b){
            const auto s=a+b;auto trim=[](float c){return std::abs(c)<1.e-6f?0.f:c;};
            return obf2::Vec3f{trim(s.x),trim(s.y),trim(s.z)};
        };
        out.acceleration=add(out.acceleration,linear);
        out.angularAcceleration=add(add(out.angularAcceleration,torque),angular);
    }
};
