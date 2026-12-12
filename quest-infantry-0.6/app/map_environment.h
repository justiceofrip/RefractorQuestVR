#pragma once
#include <GLES3/gl3.h>
#include <cmath>
#include "pcvr/Atmosphere.h"
struct MapEnvironment {
 float viewDistance=1200,color[3]{.22f,.38f,.55f},range[4]{0,0,0,1};
 static float linear(float srgb){return srgb<=.04045f?srgb/12.92f:std::pow((srgb+.055f)/1.055f,2.4f);}
 MapEnvironment storedFog()const{
  auto result=*this;
  for(float& c:result.color)c=c<=.0031308f?12.92f*c:1.055f*std::pow(c,1.f/2.4f)-.055f;
  return result;
 }
 MapEnvironment withWeather(int weather)const{
  auto result=*this;
  if(weather!=1&&weather!=2)return result;
  namespace atmosphere=CleanVR::Atmosphere;
  const auto srgb=storedFog();
  atmosphere::Values base{};
  base[atmosphere::FogColor]=std::to_string(255.f*srgb.color[0])+"/"+
      std::to_string(255.f*srgb.color[1])+"/"+std::to_string(255.f*srgb.color[2]);
  const auto selected=atmosphere::Select(base,0,weather);
  float rgb[3];
  if(atmosphere::Vector(selected[atmosphere::FogColor],rgb,3))
   for(int i=0;i<3;++i)result.color[i]=linear(rgb[i]/255.f);
  atmosphere::WeatherRange(weather,range[0],range[1],result.range[0],result.range[1]);
  return result;
 }
 void apply(GLint colorLocation,GLint rangeLocation)const{glUniform3fv(colorLocation,1,color);glUniform4fv(rangeLocation,1,range);}
};
// Original RaCommon.fx calcFog: clip-space w, near slope with visibility
// floor, minus a cubic far ramp. Source values come from the level's Sky.con.
#define BF2_FOG_VISIBILITY_GLSL "float bf2Visibility(float depth,vec4 params){if(params.y<=params.x)return 1.;float r=params.y-params.x;float t=(depth-params.x)/r;float nearTerm=1.+(params.x-depth*params.z)/r;return clamp(max(nearTerm,params.w)-t*t*t,0.,1.);}"
#define BF2_FOG_GLSL BF2_FOG_VISIBILITY_GLSL "uniform vec3 fogColor;uniform vec4 fogRange;in float fogDepth;vec3 bf2Fog(vec3 c){return mix(fogColor,c,bf2Visibility(fogDepth,fogRange));}"
