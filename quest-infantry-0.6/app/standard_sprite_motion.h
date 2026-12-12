#pragma once
#include "particle_template.h"
#include "sprite_motion.h"
#include <algorithm>
#include <limits>

namespace questmap {
struct StandardSpriteTrack {
 int sequence=std::numeric_limits<int>::min();
 SpriteMotion motion{};
 float elapsed=0,ageFraction=0;
 bool alive=true;

 // The renderer evaluates the two curves at the old normalized age. PC expiry
 // happens before moving the final batch, and the tiny-speed cutoff after it.
 bool advance(int count,const Emitter& emitter,const StandardSpriteForces& forces,
              obf2::Vec3f wind,float life){
  constexpr float dt=.01f;
  const double age=double(count)*dt+elapsed;
  elapsed=float(age);
  if(age>=life)return alive=false;
  const auto sample=[&](const std::array<float,4>& c){
   return std::clamp(((c[0]*ageFraction+c[1])*ageFraction+c[2])*ageFraction+c[3],0.f,1.f);
  };
  const float drag=sample(forces.resistanceCurve)*emitter.drag;
  const float gravity=sample(forces.gravityCurve)*emitter.gravity;
  ageFraction=elapsed*(1.f/life);
  for(int i=0;i<count;++i)motion.step(wind,forces.windAffection,drag,gravity);
  auto zero=[](float v){return std::abs(v)<.001f?0.f:v;};
  motion.velocity={zero(motion.velocity.x),zero(motion.velocity.y),zero(motion.velocity.z)};
  return true;
 }

 // Rebuilding offscreen particles, seeking and rendering the other eye must
 // reproduce the same trajectory as rendering every 10 ms simulation tick.
 template<class BirthVelocity>
 void seek(int birth,int ticks,BirthVelocity&& initial,const Emitter& emitter,
           const StandardSpriteForces& forces,obf2::Vec3f wind,float life){
  if(sequence!=birth || motion.ticks>ticks || (!alive && motion.ticks>=ticks)){
   *this={};sequence=birth;motion.velocity=initial();
  }
  while(alive && motion.ticks<ticks)advance(1,emitter,forces,wind,life);
 }
};
}
