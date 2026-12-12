#pragma once
#include "obf2/core/math.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace questmap {
struct SpriteAxisRange {
 float low=0,high=0;
 int32_t uniform=0,randomSign=0;
 float sample(float u,bool negative)const{
  const float v=uniform?low+(high-low)*u:low;
  return randomSign&&negative?-v:v;
 }
};
struct RadialEmitter {
 enum class Mode : int32_t {Standard,RadialDirection,Radial};
 Mode mode=Mode::Standard;
 std::array<SpriteAxisRange,3> ranges;
 float angle=0,randomAngle=0;
 struct Birth{obf2::Vec3f offset,direction;};
 Birth sample(obf2::Vec3f radius,obf2::Vec3f direction,float angleUnit,const std::array<float,3>& rangesAtBirth)const{
  // PC chooses the largest radius component (first on ties). The range
  // parallel to this axis supplies the axial offset; the other two form the ring.
  const std::array<float,3> radii{radius.x,radius.y,radius.z};
  const auto axis=std::max_element(radii.begin(),radii.end())-radii.begin();
  const float theta=(angle+(2.f*angleUnit-1.f)*randomAngle)*.01745329252f;
  auto p=rangesAtBirth;
  const int a=axis==0?1:0,b=axis==2?1:2;
  p[a]*=std::sin(theta);p[b]*=std::cos(theta);
  Birth result{{p[0],p[1],p[2]},direction};
  if(mode==Mode::RadialDirection){
   p[axis]=0;
   result.direction=obf2::normalize({p[0],p[1],p[2]});
  }
  return result;
 }
};
}
