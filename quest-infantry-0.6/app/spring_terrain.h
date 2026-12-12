#pragma once

#include "obf2/core/math.h"
#include <algorithm>
#include <cmath>

// Terrain contact for the three vertices of a BF2 Spring's vehicle collision mesh.
struct SpringTerrainContact {
    obf2::Vec3f correction{}, surfacePoint{}, normal{};
    unsigned count=0;
    SpringTerrainContact()=default;
    explicit SpringTerrainContact(obf2::Vec3f origin):pointOrigin(origin){}

    bool add(obf2::Vec3f vertex,float terrainHeight,obf2::Vec3f terrainNormal) {
        const float penetration=terrainHeight-vertex.y;
        if(penetration<0 || penetration<=correction.y)return false;
        return addMeshContact({vertex.x,terrainHeight,vertex.z},terrainNormal,penetration);
    }
    // Mesh hits have already passed the BF2 front-facing segment/triangle test.
    bool addMeshContact(obf2::Vec3f point,obf2::Vec3f surfaceNormal,float penetration) {
        if(penetration<0.f)return false;
        const auto shift=surfaceNormal*penetration;
        correction={combine(correction.x,shift.x),combine(correction.y,shift.y),
                    combine(correction.z,shift.z)};
        relativePoint=average(relativePoint,point-pointOrigin,count);
        surfacePoint=pointOrigin+relativePoint;
        normal=average(normal,surfaceNormal,count);
        ++count;
        return true;
    }

    // The original Spring uses the same running mean for normals, contact offsets and point velocities.
    static obf2::Vec3f average(obf2::Vec3f current,obf2::Vec3f sample,unsigned priorCount) {
        auto component=[&](float previous,float next){
            const double mean=(double(previous)*priorCount+next)/(priorCount+1);
            return std::abs(mean)<1.e-6f?0.f:float(mean);
        };
        return {component(current.x,sample.x),component(current.y,sample.y),component(current.z,sample.z)};
    }

private:
    obf2::Vec3f pointOrigin{},relativePoint{};
    static float combine(float a,float b) {
        if(a>0 && b>0)return std::max(a,b);
        if(a<0 && b<0)return std::min(a,b);
        return a+b;
    }

};
