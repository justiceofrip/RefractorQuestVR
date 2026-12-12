#include "mesh_particle.h"
#include "particle_template.h"
#include <iomanip>
#include <iostream>
#include <string_view>

// Pipe stock initial conditions in to compare the runtime directly with the PC
// particle calculation. Each line is independent and uses original game units.
int main(int argc,char** argv){
 using namespace questmap;
 if(argc==2 && std::string_view(argv[1])=="--standard"){
  PlacedStandardEmitter emitter;
  obf2::Vec3f radius;
  std::array<float,5> units;
  std::cout<<std::setprecision(9);
  while(std::cin>>radius.x>>radius.y>>radius.z){
   for(auto& axis:emitter.basis)std::cin>>axis.x>>axis.y>>axis.z;
   for(auto& value:units)std::cin>>value;
   if(!std::cin)return 2;
   const auto p=emitter.offset(radius,units);
   std::cout<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
  }
  return std::cin.eof()?0:2;
 }
 if(argc==2 && std::string_view(argv[1])=="--box"){
  PlacedBoxEmitter box;
  std::array<float,3> units;std::array<bool,3> negative;
  std::cout<<std::setprecision(9);
  while(std::cin>>box.emitter){
   for(size_t axis=0;axis<3;++axis){
    auto& r=box.ranges[axis];auto& b=box.basis[axis];
    std::cin>>r.low>>r.high>>r.uniform>>r.randomSign>>b.x>>b.y>>b.z>>units[axis]>>negative[axis];
   }
   if(!std::cin)return 2;
   const auto p=box.offset(units,negative);
   std::cout<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
  }
  return std::cin.eof()?0:2;
 }
 if(argc==2 && std::string_view(argv[1])=="--visibility"){
  int quality;float distance,depth,cutoff;
  std::cout<<std::setprecision(9);
  while(std::cin>>quality>>distance>>depth>>cutoff)
   std::cout<<MeshVisibilityRange::highDistanceAt(quality,distance).opacity(depth,cutoff)<<'\n';
  return std::cin.eof()?0:2;
 }
 int steps;
 MeshParticleState state;
 float sizeOffset;
 Emitter source;
 source.size=8.f;
 source.sizeCurve={0,0,.5f,.5f};
 source.alphaCurve={0,-2.53f,2.53f,0};
 std::cout<<std::setprecision(9);
 while(std::cin>>steps>>state.position.x>>state.position.y>>state.position.z
       >>state.velocity.x>>state.velocity.y>>state.velocity.z>>sizeOffset){
  if(steps<0||steps>300)return 2;
  for(int i=0;i<steps;++i)state.advance(.01f,-9.f,.125f);
  const auto basis=state.basis(.25f);
  const auto [radiusScale,alpha]=MeshParticleAppearance::sample(source,(steps*.01f)/3.f,sizeOffset);
  for(auto v:{state.position,state.velocity,basis[0]*radiusScale,basis[1]*radiusScale,basis[2]*radiusScale})
   std::cout<<v.x<<' '<<v.y<<' '<<v.z<<' ';
  std::cout<<alpha<<'\n';
 }
 return std::cin.eof()?0:2;
}
