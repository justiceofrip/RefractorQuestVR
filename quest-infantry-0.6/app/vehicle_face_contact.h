#pragma once
#include "obf2/core/math.h"
#include <cmath>
#include <limits>

struct VehicleFaceContact {
    obf2::Vec3f point{};
    float fraction=0.f, depth=0.f;

    static bool intersect(obf2::Vec3f a,obf2::Vec3f b,obf2::Vec3f c,obf2::Vec3f normal,
                          obf2::Vec3f start,obf2::Vec3f end,VehicleFaceContact& hit) {
        const auto motion=end-start;
        const auto distance=[&](obf2::Vec3f point){
            return (double(point.x)-a.x)*normal.x + (double(point.z)-a.z)*normal.z +
                   (double(point.y)-a.y)*normal.y;
        };
        const double endDistance=distance(end), startDistance=distance(start);
        const double along=double(motion.x)*normal.x+double(motion.z)*normal.z+double(motion.y)*normal.y;
        if(endDistance>0. || startDistance<0. || along>=0.)return false;
        const float fraction=float(-double(float(startDistance))/along);
        const obf2::Vec3f point{float(double(fraction)*motion.x+start.x),
                                float(double(fraction)*motion.y+start.y),
                                float(double(fraction)*motion.z+start.z)};
        auto edge=[&](obf2::Vec3f u,obf2::Vec3f v){
            const auto cross2=[](float px,float py,float ux,float uy,float vx,float vy) {
                return (double(px)-ux)*(double(vy)-uy)-(double(py)-uy)*(double(vx)-ux);
            };
            if(std::abs(normal.y)>=.7f)return cross2(point.x,point.z,u.x,u.z,v.x,v.z);
            if(std::abs(normal.z)>.3f)return cross2(point.x,point.y,u.x,u.y,v.x,v.y);
            return cross2(point.y,point.z,u.y,u.z,v.y,v.z);
        };
        const float first=float(edge(a,b));
        const double second=edge(b,c),third=edge(c,a);
        constexpr float epsilon=std::numeric_limits<float>::epsilon();
        if((first>epsilon && (second < -epsilon || third < -epsilon)) ||
           (first < -epsilon && (second>epsilon || third>epsilon)))return false;
        hit={point,fraction,-float(endDistance)};
        return true;
    }
};
