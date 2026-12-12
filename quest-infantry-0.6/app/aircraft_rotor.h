#pragma once
#include <algorithm>
#include <cmath>
#include "map_asset.h"
#include "rotor_phase.h"

// The parked helicopter engine advances its roll channel while powered. The
// Rotor child reads that channel for angular speed and engine RPM for blur.
struct AircraftRotor : RotorPhase {
 float driveRoll=0, rpm=0, load=0;

 static float torqueCurve(float rpm) {
  constexpr float x[]={0,.10f,.30f,.60f,.85f,1};
  constexpr float y[]={.7f,.8f,.9f,1,.85f,.7f};
  const float at=std::clamp(rpm,0.f,1.f);
  for(int i=1;i<6;++i)if(at<=x[i])
   return y[i-1]+(y[i]-y[i-1])*(at-x[i-1])/(x[i]-x[i-1]);
  return y[5];
 }

 void step(const questmap::RotorModels& spec,bool powered) {
  constexpr float tick=1.f/30.f;
  if(powered){
   driveRoll=std::min(spec.engineRollLimit,driveRoll+spec.engineRollAcceleration*tick);
   // The original helicopter engine's inertia and unloaded, stationary-propeller
   // load path. Stock helicopter drives use the default single gear.
   rpm=std::clamp(rpm+.05f*(driveRoll/spec.engineRollLimit-load-.5f*rpm),-1.f,1.2f);
   if(std::abs(rpm)<.01f)rpm=0;
   const float propellerLoad=(rpm*std::abs(rpm)+.1f*std::abs(rpm))*3.5f*spec.engineDifferential
                            /(.94f*torqueCurve(std::abs(rpm))*spec.engineTorque);
   load=std::clamp(propellerLoad*.99f,-1.25f,1.25f);
   if(std::abs(load)<.001f)load=0;
  }else{
   rpm=load=0;
   driveRoll=std::max(0.f,driveRoll-spec.engineRollAcceleration*tick);
  }
  advance(powered,driveRoll,rpm,spec.solidSpeed,spec.blurSpeed,spec.changeLodAt,spec.tolerance);
 }

 obf2::Mat4 rotation(const questmap::RotorModels& spec)const{
  return obf2::rotationYawPitchRoll(spec.axle==0?frame.degrees:0,spec.axle==1?frame.degrees:0,spec.axle==2?frame.degrees:0);
 }
};
