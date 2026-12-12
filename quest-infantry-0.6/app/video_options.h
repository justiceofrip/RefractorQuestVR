#pragma once
#include <cmath>
#include <istream>
#include <string>

// BF2 profile units: quality levels 1..3, dynamic features additionally Off,
// and view distance as a fraction. Parsed atomically before changing the view.
struct VideoOptions {
 int terrain=3,effects=3,geometry=3,texture=3,lighting=2,shadows=3,dynamicLights=3,aa=0,filter=3;
 float distance=1;
 bool operator==(const VideoOptions&)const=default;
 bool read(std::istream& in){
  VideoOptions v;std::string extra;
  if(!(in>>v.terrain>>v.effects>>v.geometry>>v.texture>>v.lighting>>v.shadows>>v.dynamicLights>>v.aa>>v.filter>>v.distance)||in>>extra)return false;
  for(int q:{v.terrain,v.effects,v.geometry,v.texture,v.lighting,v.filter})if(q<1||q>3)return false;
  if(v.shadows<0||v.shadows>3||v.dynamicLights<0||v.dynamicLights>3||(v.aa!=0&&v.aa!=2&&v.aa!=4&&v.aa!=8)||
     !std::isfinite(v.distance)||v.distance<.5f||v.distance>1)return false;
  *this=v;return true;
 }
};
