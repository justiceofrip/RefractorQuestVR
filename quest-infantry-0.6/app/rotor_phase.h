#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <utility>

struct RotorFrame {
 float degrees=0;
 bool blurred=false;
 bool operator==(const RotorFrame&) const = default;
};
using RotorFrames=std::map<std::pair<std::size_t,std::string>,RotorFrame>;

struct RotorPhase {
 RotorFrame frame{};
 float lastPoweredRoll=0,coast=0;

 void advance(bool powered,float engineRoll,float rpm,float solidSpeed,float blurSpeed,float threshold,float tolerance){
  float roll=0;
  if(powered){
   roll=lastPoweredRoll=engineRoll;
   coast=3;
  }else if(coast>0){
   coast-=1.f/30.f;
   roll=lastPoweredRoll*coast*(1.f/3.f);
  }
  frame.degrees=float(double(frame.degrees)+double(roll)*(frame.blurred?blurSpeed:solidSpeed));
  if(frame.degrees>180)frame.degrees-=360;
  if(frame.degrees< -180)frame.degrees+=360;
  if(frame.blurred && rpm<=threshold-tolerance)frame.blurred=false;
  else if(!frame.blurred && rpm>=threshold+tolerance)frame.blurred=true;
 }
};
