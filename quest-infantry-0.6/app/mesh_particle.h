#pragma once
#include "particle_template.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace questmap {
// The PC copy is a rigid, indexed mesh; its BLENDINDICES selects one simulated
// particle out of a 26-instance shader batch.
struct ParticleMeshVertex { obf2::Vec3f position; float u, v; };
struct ParticleMeshSurface {
 std::vector<ParticleMeshVertex> vertices;
 std::vector<std::uint32_t> indices;
};
struct MeshLayer {
 Emitter particle;
 ParticleLayerLighting light;
 float directionalScale=0, alphaCull=0;
 std::int32_t geometry=-1;
};
static_assert(sizeof(ParticleMeshVertex)==20 && sizeof(MeshLayer)==224);

// The native high-distance mesh emitter uses the third distance band of the
// Low/Medium/High effects presets. Its cull threshold applies before the
// particle's lifetime opacity curve.
struct MeshVisibilityRange {
 float near, inverseLength;
 static MeshVisibilityRange highDistanceAt(int quality,float viewDistance){
  constexpr std::array<float,3> scale{.5f,.75f,1.f}, start{.7f,.85f,.85f};
  const auto index=std::clamp(quality,1,3)-1;
  const float far=std::max(200.f,viewDistance*scale[index]);
  const float near=far*start[index];
  return {near,1.f/(far-near)};
 }
 float opacity(float signedDepth,float cutoff) const{
  const float fraction=std::clamp((signedDepth-near)*inverseLength,0.f,1.f);
  const float alpha=(1.f-fraction)*(1.f-fraction);
  return alpha<cutoff?0.f:alpha;
 }
};

struct MeshParticleAppearance {
 float size, alpha;
 static MeshParticleAppearance sample(const Emitter& emitter,float ageFraction,float sizeOffset){
  const auto graph=[ageFraction](const std::array<float,4>& c){
   return std::clamp(((c[0]*ageFraction+c[1])*ageFraction+c[2])*ageFraction+c[3],0.f,1.f);
  };
  return {graph(emitter.sizeCurve)*emitter.size+sizeOffset,graph(emitter.alphaCurve)};
 }
};

struct MeshParticleState {
 obf2::Vec3f position, velocity;
 void advance(float seconds,float gravity,float drag){
  // The original calculates quadratic air resistance and applies gravity to
  // the velocity. Position advances with the mean velocity over this step.
  const auto dv=velocity*(-obf2::length(velocity)*drag*seconds)+obf2::Vec3f{0,gravity*seconds,0};
  position=position+(velocity+dv*.5f)*seconds;
  velocity=velocity+dv;
 }
 std::array<obf2::Vec3f,3> basis(float directionalScale) const{
  using obf2::Vec3f;
  const float speed=obf2::length(velocity);
  if(speed<std::numeric_limits<float>::epsilon())return {Vec3f{1,0,0},Vec3f{0,1,0},Vec3f{0,0,1}};
  auto z=velocity*(1.f/speed);
  Vec3f x{1,0,0};
  if(std::abs(z.x)<.0001f&&std::abs(z.z)<.0001f)z={0,z.y>0?1.f:-1.f,0};
  else{x=obf2::cross({0,1,0},z);x=x*(1.f/obf2::length(x));}
  return {x,obf2::cross(z,x),z*(directionalScale*speed)};
 }
};
}
