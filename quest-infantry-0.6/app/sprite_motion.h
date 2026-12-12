#pragma once
#include "obf2/core/math.h"
#include <cmath>
#include <limits>

namespace questmap {
// BF2 updates free particles on a 100 Hz clock. Wind enters only as
// relative velocity in quadratic drag; it never directly translates a sprite.
struct SpriteMotion {
 obf2::Vec3f position{},velocity{};
 int ticks=0;
 void step(obf2::Vec3f wind,float windAffection,float resistance,float gravity){
  constexpr float dt=.01f;
  const auto relative=velocity-wind*windAffection;
  const float speedSquared=obf2::dot(relative,relative);
  obf2::Vec3f acceleration{0,gravity,0};
  if(speedSquared>std::numeric_limits<float>::epsilon())
   acceleration=acceleration-relative*(std::sqrt(speedSquared)*resistance);
  const auto dv=acceleration*dt;
  position=position+(velocity+dv*.5f)*dt;
  velocity=velocity+dv;
  ++ticks;
 }
};
}
