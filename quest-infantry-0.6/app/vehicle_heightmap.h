#pragma once
#include "obf2/level/level.h"
#include <cmath>
#include <limits>

// Ground vehicle suspension uses the native heightmap tile's unsmoothed triangle query.
inline obf2::level::Level::GroundContact vehicleGroundContact(const obf2::level::Level& level,obf2::Vec3f position){
    if(level.heights.empty())return {};
    const auto scale=level.primary.scale;
    const float x=position.x*(1.f/scale.x),z=position.z*(1.f/scale.z);
    const int cellX=int(std::floor(x)),cellZ=int(std::floor(z));
    const int half=(level.primary.size-1)/2;
    const int col=cellX+half,row=cellZ+half;
    if(col<0 || row<0 || col+1>=level.primary.size || row+1>=level.primary.size)
        return level.groundContactAt(position);
    const float fx=x-cellX,fz=z-cellZ;
    // Level loading stores 16-bit elevation samples multiplied by scale.y.
    // Unscale the grid nodes before interpolation, as in the original tile reader.
    auto raw=[&](int dx,int dz){
        return int(level.heightAt(col+dx,row+dz)/scale.y+.5f);
    };
    const int h10=raw(1,0),h01=raw(0,1);
    int dx,dz;
    float height;
    if(fx>0 && fz>0 && double(fx)+fz>=1.){
        const int h11=raw(1,1);
        dx=h11-h01;dz=h11-h10;
        height=float(h11-(1.-fx)*dx-(1.-fz)*dz);
    }else{
        const int h00=raw(0,0);
        dx=h10-h00;dz=h01-h00;
        height=float(h00+double(fx)*dx+double(fz)*dz);
    }
    const float slopeScale=scale.y*(1.f/scale.x);
    obf2::Vec3f normal{-dx*slopeScale,1.f,-dz*slopeScale};
    const float squared=float(double(normal.x)*normal.x+1.+double(normal.z)*normal.z);
    if(std::abs(squared-1.f)>=std::numeric_limits<float>::epsilon()){
        const double inverseLength=1./std::sqrt(double(squared));
        normal={float(normal.x*inverseLength),float(inverseLength),float(normal.z*inverseLength)};
    }
    obf2::level::Level::GroundContact contact;
    contact.height=height*scale.y;
    contact.normal=normal;
    return contact;
}
