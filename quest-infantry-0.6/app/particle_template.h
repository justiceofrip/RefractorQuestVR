#pragma once
#include <array>
#include "radial_emitter.h"
#include "stock_random.h"
#include <cstdint>
#include <string>
#include "obf2/core/math.h"

namespace questmap {
struct Emitter {
 obf2::Vec3f position{},direction{0,1,0},radius{},color1{1,1,1},color2{1,1,1};
 float frequency=1,life=1,randomLife=0,speed=0,randomSpeed=0,gravity=0,drag=0;
 float size=1,randomSize=0,rotation=0,randomRotation=0,spin=0,animationSpeed=1;
 std::array<float,4> sizeCurve{0,0,0,1},alphaCurve{0,0,0,1},colorCurve{},speedCurve{0,0,0,1};
 int32_t texture=-1,quality=1,additive=0,frames=1,columns=1,randomFrame=0,playOnce=0;
};
struct ParticleSceneLighting {
 obf2::Vec3f sun{},shadow{},center{};
 float width=0,altitude=0;
 int32_t hemisphereTexture=-1;
};
struct ParticleLayerLighting {
 float affection=0,intensityOffset=0;
};
// BFQ11 stores the original basis in game coordinates. The renderer uses it for
// both the radial birth position and the four corners of an attached plane.
struct StationaryPlane {
 Emitter particle;
 ParticleLayerLighting light;
 std::array<obf2::Vec3f,3> basis{};
 RadialEmitter radial;
 std::array<float,4> rotationCurve{0,0,0,1};
 float randomSpin=0,prewarm=0;
};
static_assert(sizeof(RadialEmitter)==60 && sizeof(StationaryPlane)==332);
struct PlacedBoxEmitter {
 int32_t emitter=0;
 std::array<SpriteAxisRange,3> ranges;
 std::array<obf2::Vec3f,3> basis;
 obf2::Vec3f offset(const std::array<float,3>& units,const std::array<bool,3>& negative)const{
  return basis[0]*ranges[0].sample(units[0],negative[0])+
         basis[1]*ranges[1].sample(units[1],negative[1])+
         basis[2]*ranges[2].sample(units[2],negative[2]);
 }
};
static_assert(sizeof(PlacedBoxEmitter)==88);
struct PlacedStandardEmitter {
 int32_t emitter=0;
 std::array<obf2::Vec3f,3> basis{};
 obf2::Vec3f offset(obf2::Vec3f radius,const std::array<float,5>& units)const{
  // The stock Standard emitter draws its azimuth, polar angle and Y/X/Z radius factors in this order.
  constexpr float pi=3.14159265358979323846f;
  const float a=units[0]*(2.f*pi),b=units[1]*pi,sinB=std::sin(b);
  return basis[0]*(radius.x*units[3]*std::cos(a)*sinB)+
         basis[1]*(radius.y*units[2]*std::sin(a)*sinB)+basis[2]*(radius.z*units[4]*std::cos(b));
 }
};
static_assert(sizeof(PlacedStandardEmitter)==40);
// BFQ15 augments the ordered BFQ14 Standard-emitter records.
struct StandardSpriteForces {
 std::array<float,4> gravityCurve{0,0,0,1},resistanceCurve{0,0,0,1};
 float windAffection=0;
};
static_assert(sizeof(StandardSpriteForces)==36);
// BFQ17 stores local-space values verbatim. Standard first rotates about local
// X, then Y, then clockwise Z. The placed object's axes supply the final transform.
struct StandardSpriteDirection {
 obf2::Vec3f base{0,1,0},spreadDegrees{};
 obf2::Vec3f world(const std::array<obf2::Vec3f,3>& axes,std::uint32_t seed)const{
  constexpr float radians=.017453292519943295f;
  auto angle=[&](float degrees){return (2.f*stockRandomUnit(seed)-1.f)*degrees*radians;};
  const float x=angle(spreadDegrees.x);
  const float y=angle(spreadDegrees.y);
  const float z=-angle(spreadDegrees.z);
  const float cx=std::cos(x),sx=std::sin(x),cy=std::cos(y),sy=std::sin(y),cz=std::cos(z),sz=std::sin(z);
  const float pitchY=cx*base.y-sx*base.z,pitchZ=sx*base.y+cx*base.z;
  const float yawX=cy*base.x+sy*pitchZ,yawZ=-sy*base.x+cy*pitchZ;
  return axes[0]*(cz*yawX-sz*pitchY)+axes[1]*(sz*yawX+cz*pitchY)+axes[2]*yawZ;
 }
};
static_assert(sizeof(StandardSpriteDirection)==24);
struct HeldSpriteLayer {
 Emitter particle;
 std::string name, texture;
 obf2::Mat4 attachment=obf2::Mat4::identity();
 float delay=0, duration=0, prewarm=0, alphaCull=0, randomSpin=0;
 std::array<float,4> rotationCurve{0,0,0,1},dragCurve{0,0,0,1};
 obf2::Vec3f directionSpread{};
 std::array<float,4> gravityCurve{0,0,0,1};
 ParticleLayerLighting light{};
 RadialEmitter radial;
 float windAffection=0;
 bool local=false,alignToSpeed=false,visibleFirst=false,visibleThird=false;
};
}
