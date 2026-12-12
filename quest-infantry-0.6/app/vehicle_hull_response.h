#pragma once
#include "obf2/core/math.h"
#include <algorithm>
#include <cmath>
#include <span>
#include <limits>

inline float vehicleImpactClosingSpeed(obf2::Vec3f normal,obf2::Vec3f relativeVelocity) {
    return float(double(normal.z)*relativeVelocity.z+double(normal.y)*relativeVelocity.y+double(normal.x)*relativeVelocity.x);
}

struct VehicleImpactContact {
    obf2::Vec3f lever, normal, relativeVelocity;
    float closingSpeed, elasticity, friction;
};
// PC keeps the deepest same-direction correction on each axis; opposing contacts combine.
inline void mergeHullSeparation(obf2::Vec3f& sum,obf2::Vec3f contact) {
    auto component=[](float a,float b){
        if(a*b<=0)return a+b;
        return std::abs(a)>std::abs(b)?a:b;
    };
    sum={component(sum.x,contact.x),component(sum.y,contact.y),component(sum.z,contact.z)};
}

struct VehicleImpactImpulse { obf2::Vec3f linear{}, angular{}; };
inline VehicleImpactImpulse vehicleImpactImpulse(std::span<const VehicleImpactContact> contacts) {
    using namespace obf2;
    double total=0;
    for(const auto& c:contacts)total+=std::max(c.closingSpeed,0.f);
    double inverseTotal=total>.0001f?1./total:total;
    VehicleImpactImpulse result{};
    const auto trim=[](Vec3f v){
        const auto clear=[](float component){return std::abs(component)<.000001f?0.f:component;};
        return Vec3f{clear(v.x),clear(v.y),clear(v.z)};
    };
    for(const auto& c:contacts){
        const double closing=std::max(c.closingSpeed,0.f);
        const auto& normal=c.normal;
        const auto& v=c.relativeVelocity;
        // The PC retains the first reciprocal and stores it as a float before the second contact.
        const Vec3f velocity{float(v.x*closing*inverseTotal),float(v.y*closing*inverseTotal),
                             float(float(v.z*closing)*inverseTotal)};
        const double normalSpeed=float(closing*c.closingSpeed*inverseTotal);
        inverseTotal=float(inverseTotal);
        // Preserve the component storage points in the original moving-mesh response.
        const double slipX=float(velocity.x-normalSpeed*normal.x);
        const double slipY=velocity.y-normalSpeed*normal.y;
        const double slipZ=double(velocity.z)-float(normalSpeed*normal.z);
        const double slipSquared=slipZ*slipZ+slipY*slipY+slipX*slipX;
        Vec3f tangent{};
        double friction=c.friction;
        if(slipSquared>.001f){
            const double inverseLength=1./std::sqrt(slipSquared);
            tangent={float(slipX*inverseLength),float(slipY*inverseLength),float(slipZ*inverseLength)};
            const float squared=float(double(velocity.x)*velocity.x+double(velocity.y)*velocity.y+double(velocity.z)*velocity.z);
            Vec3f direction=velocity;
            constexpr float epsilon=std::numeric_limits<float>::epsilon();
            if(std::abs(squared-1.f)>=epsilon){
                if(std::abs(squared)<epsilon)direction={};
                else{
                    const double inverseSpeed=1./std::sqrt(double(squared));
                    direction={float(velocity.x*inverseSpeed),float(velocity.y*inverseSpeed),float(velocity.z*inverseSpeed)};
                }
            }
            const double alignment=double(direction.z)*normal.z+double(direction.y)*normal.y+double(direction.x)*normal.x;
            friction=float((1.-alignment*alignment*alignment)*friction);
        }
        const double push=normalSpeed*(1.+c.elasticity);
        Vec3f impulse{float(float(normal.x+tangent.x*friction)*push),
                      float((normal.y+tangent.y*friction)*push),
                      float(double(float(normal.z+float(tangent.z*friction)))*push)};
        const double squared=double(impulse.z)*impulse.z+double(impulse.y)*impulse.y+double(impulse.x)*impulse.x;
        if(squared>1000.*1000.){
            const double scale=std::sqrt(1000./squared);
            impulse={float(impulse.x*scale),float(impulse.y*scale),float(impulse.z*scale)};
        }
        const auto& arm=c.lever;
        const auto& prior=result.angular;
        result.angular=trim({float(prior.x+(double(arm.y)*impulse.z-double(arm.z)*impulse.y)),
                             float(prior.y+(double(arm.z)*impulse.x-double(arm.x)*impulse.z)),
                             prior.z+float(double(arm.x)*impulse.y-double(arm.y)*impulse.x)});
        result.linear=trim(result.linear+impulse);
    }
    return result;
}
