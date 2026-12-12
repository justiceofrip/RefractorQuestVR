#pragma once
#include "particle_template.h"
#include "obf2/game/object_template.h"
#include "obf2/core/path.h"
#include <algorithm>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace questmap {
inline void readParticleCurve(const obf2::game::ObjectTemplate& object,std::string_view key,std::array<float,4>& dest){
 auto value=std::string(object.text(key));if(value.empty())return;
 std::replace(value.begin(),value.end(),'/',' ');std::istringstream in(value);
 for(auto& c:dest)if(!(in>>c))throw std::runtime_error("Invalid particle curve "+value);
}
inline obf2::Vec3f readParticleVector(const obf2::game::ObjectTemplate& object,std::string_view key,obf2::Vec3f fallback){
 if(auto p=object.property(key)){if(auto v=p->asVec3())return {v->x,v->y,v->z};}return fallback;
}
inline Emitter readEmitter(const obf2::game::ObjectTemplate& object,const obf2::Mat4& matrix){
 using namespace obf2;
 Emitter e;
 auto number=[&](std::string_view key,float fallback){return object.number(key).value_or(fallback);};
 auto vector=[&](std::string_view key,Vec3f fallback){return readParticleVector(object,key,fallback);};
 auto curve=[&](std::string_view key,std::array<float,4>& dest){readParticleCurve(object,key,dest);};
  e.position=transformPoint(matrix,{});e.direction=transformPoint(matrix,vector("emitDirection",{0,1,0}))-e.position;
  e.radius=vector("emitRadius",{});e.color1=vector("color1",{1,1,1});e.color2=vector("color2",e.color1);
  e.frequency=number("emitFrequency",1);e.life=number("timeToLive",1);e.randomLife=number("randomTimeToLive",0);
  e.speed=number("emitSpeed",0);e.randomSpeed=number("randomSpeed",0);e.gravity=number("gravity",0);e.drag=number("airResistance",0);
  e.size=number("particleMaxSize",1);e.randomSize=number("randomSize",0);e.rotation=number("rotation",0);e.randomRotation=number("randomRotation",0);e.spin=number("rotationSpeed",0);
  curve("sizeGraph",e.sizeCurve);curve("transparencyGraph",e.alphaCurve);curve("colorBlendGraph",e.colorCurve);curve("emitSpeedGraph",e.speedCurve);
  auto quality=normalizeAssetPath(object.text("qualityLevel"));e.quality=quality=="high"?3:quality=="medium"?2:1;
  e.additive=normalizeAssetPath(object.text("particleType"))=="additive";
  if(number("animationEnable",0)!=0){
   e.frames=std::max(1,int(number("animationFrameCount",1)));e.columns=std::max(1,int(number("animationFrameCountX",1)));
   e.randomFrame=number("animationRandomizedStartFrame",0)!=0;e.playOnce=number("animationPlayOnce",0)!=0;e.animationSpeed=number("animationSpeed",1);
  }
 return e;
}
inline std::optional<std::array<SpriteAxisRange,3>> readEmitterRanges(const obf2::game::ObjectTemplate& emitter){
 std::array<SpriteAxisRange,3> ranges{};
 const char* names[]={"emitRangeX","emitRangeY","emitRangeZ"};
 for(size_t i=0;i<3;++i){
  auto text=std::string(emitter.text(names[i]));std::replace(text.begin(),text.end(),'/',' ');
  std::istringstream stream(text);std::string distribution;auto& range=ranges[i];
  int sign=0;
  if(!(stream>>distribution>>range.low>>range.high>>sign))return std::nullopt;
  if(distribution!="CRD_NONE"&&distribution!="CRD_UNIFORM")return std::nullopt;
  range.uniform=distribution=="CRD_UNIFORM";range.randomSign=sign!=0;
 }
 return ranges;
}
inline std::optional<RadialEmitter> readEmitterShape(const obf2::game::ObjectTemplate& emitter){
 RadialEmitter shape;
 const auto type=emitter.text("emitterType");
 if(type=="Standard")return shape;
 if(type=="Radial")shape.mode=RadialEmitter::Mode::Radial;
 else if(type=="RadialDirection")shape.mode=RadialEmitter::Mode::RadialDirection;
 else return std::nullopt;
 auto ranges=readEmitterRanges(emitter);
 if(!ranges)return std::nullopt;
 shape.ranges=*ranges;
 shape.angle=emitter.number("radialDirection").value_or(0);
 shape.randomAngle=emitter.number("randomRadialDirection").value_or(0);
 return shape;
}
inline std::optional<HeldSpriteLayer> readSpriteLayer(const obf2::game::ObjectTemplate& emitter,const obf2::Mat4& attachment){
 if(emitter.className!="SpriteParticleSystem")return std::nullopt;
 const auto shape=readEmitterShape(emitter);if(!shape)return std::nullopt;
 auto texture=obf2::normalizeAssetPath(emitter.text("textureName"));
 if(texture.empty())return std::nullopt;
 HeldSpriteLayer layer;layer.radial=*shape;
 layer.windAffection=emitter.number("windAffectionFactor").value_or(0);
 layer.name=emitter.name;layer.texture=texture.ends_with(".dds")?texture:texture+".dds";
 layer.attachment=attachment;
 layer.particle=readEmitter(emitter,obf2::Mat4::identity());
 layer.alignToSpeed=emitter.number("alignRotationToSpeed").value_or(0)!=0;
 layer.local=emitter.number("isLocalSystem").value_or(0)!=0;
 layer.delay=emitter.number("emitDelay").value_or(0);
 layer.prewarm=emitter.number("preWarmTime").value_or(0);
 layer.duration=emitter.number("emitTime").value_or(0);
 layer.randomSpin=emitter.number("randomRotationSpeed").value_or(0);
 layer.alphaCull=emitter.number("alphaCull").value_or(0);
 layer.directionSpread=readParticleVector(emitter,"randomDirectionAngle",{});
 readParticleCurve(emitter,"rotationGraph",layer.rotationCurve);
 readParticleCurve(emitter,"airResistanceGraph",layer.dragCurve);
 readParticleCurve(emitter,"gravityGraph",layer.gravityCurve);
 layer.light.intensityOffset=emitter.number("lightMapIntensityOffset").value_or(0.f);
 layer.light.affection=emitter.number("lightAffectionFactor").value_or(1.f);
 layer.visibleFirst=emitter.number("showInFirstPerson").value_or(0)!=0;
 layer.visibleThird=emitter.number("showInThirdPerson").value_or(0)!=0;
 if(layer.particle.frequency<=0||layer.particle.life<=0)return std::nullopt;
 return layer;
}

}
