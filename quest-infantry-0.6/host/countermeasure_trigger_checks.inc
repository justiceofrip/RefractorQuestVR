#include "vehicle_countermeasures.h"
#include "obf2/session/remote_world.h"
#include "obf2/server/physics.h"
#include "obf2/core/path.h"

// Play a BF2 input through the original vehicle hierarchy, projectile attachment,
// live-renderer consumer and both eye projections on a map with no static emitters.
static void checkCountermeasureTriggers(const std::string& directory,WeaponVisual& effects){
 using namespace obf2;
 FileSystem files;std::string error;
 if(!files.mountArchive(std::filesystem::path(directory)/"Objects_server.zip","Objects",&error))throw std::runtime_error(error);
 const auto registry=session::buildRegistry(files);
 const auto physics=server::loadPhysicsConstants(files);
 Scene map;map.load(directory+"/operation_clean_sweep.bfq");
 const Vec3f origin{map.spawn[0],map.spawn[1],map.spawn[2]};
 VehicleCountermeasures world;
 world.load(registry,origin,physics.gravity);
 auto check=[](bool value,const char* why){if(!value)throw std::runtime_error(why);};
 auto reset=[&](){world.reset();effects.clearCountermeasureSprites();};
 constexpr int size=256;
 glViewport(0,0,size,size);
 auto eyeImage=[&](float eyeOffset,int quality,bool mapLight){
  XrPosef eye{{0,0,0,1},{eyeOffset,0,0}};
  XrMatrix4x4f p,v,vp;XrMatrix4x4f_CreateProjectionFov(&p,GRAPHICS_OPENGL_ES,{-.68f,.68f,.68f,-.68f},.05f,150.f);
  XrMatrix4x4f_CreateTranslation(&v,-eyeOffset,0,0);XrMatrix4x4f_Multiply(&vp,&p,&v);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  const unsigned count=effects.drawCountermeasureSprites(vp,eye,map.environment,quality,mapLight?map.map.get():nullptr);
  std::vector<unsigned char> image(size*size*4);glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
  return std::pair{count,image};
 };
 auto pixelCount=[](const auto& image){
  unsigned total=0;
  for(size_t i=0;i<image.size();i+=4)if(image[i]||image[i+1]||image[i+2])++total;
  return total;
 };
 const std::vector<std::string> aircraft={"air_f35b","air_j10","air_su30mkk","ruair_mig29","ruair_su34","usair_f15","usair_f18",
   "ahe_ah1z","ahe_havoc","ahe_z10","chthe_z8","the_mi17","usthe_uh60"};
 const std::vector<std::string> armor={"rutnk_t90","tnk_type98","ustnk_m1a2","apc_btr90","apc_wz551","usapc_lav25"};
 unsigned checked=0,passengers=0;
 bool mapChangesColour=false;
 auto exercise=[&](const std::string& name,unsigned burst,const char* bundle){
  reset();
  RoundAsset asset{700,0,0,name,origin+Vec3f{0,0,12},{}};
  asset.driver=loadDriverRig(registry,name);check(asset.driver.has_value(),"Missing test vehicle driver rig");
  std::vector<RoundAsset> fleet{asset};
  for(int seat=1;seat<=int(asset.driver->passengers.size());++seat){
   world.advance(0,fleet,0,seat,true,{});
   check(world.poses().empty(),"Passenger acquired another seat's countermeasures");
   world.advance(0,fleet,0,seat,false,{});++passengers;
  }
  world.advance(0,fleet,0,0,true,{});
  check(world.poses().size()==1,"Stock driver input did not publish exactly one attachment at press");
  check(normalizeAssetPath(world.poses()[0].bundle)==bundle,"Driver published the wrong native bundle");
  const auto first=world.poses().front();
  if(name=="ustnk_m1a2"){
   reset();
   auto turned=rotationYawPitchRoll(90,0,0);
   int linked=0;
   world.advance(0,fleet,0,0,true,{},[&](size_t source,std::string_view part){
    check(source==asset.spawner&&part=="ustnk_m1a2_turret","Dynamic smoke did not follow its stock rotating parent");
    ++linked;return turned;
   });
   const auto& moved=world.poses().at(0).renderTransform;
   const auto base=asset.position-origin;
   auto rest=transformPoint(first.renderTransform,{});
   const auto expected=base+transformPoint(turned,Vec3f{rest.x,rest.y,-rest.z}-base);
   check(linked==1&&length(Vec3f{moved.m[12],moved.m[13],-moved.m[14]}-expected)<.0001f,"Animated stock turret displaced smoke");
   reset();world.advance(0,fleet,0,0,true,{});
  }
  effects.updateCountermeasureSprites(world.poses(),world.timeNs(),3);
  if(name=="air_f35b"||name=="ahe_ah1z"){
   const auto left=eyeImage(-.032f,3,true),right=eyeImage(.032f,3,true);
   check(left.first>0&&left.first==right.first&&pixelCount(left.second)>0&&pixelCount(right.second)>0
     &&left.second!=right.second&&eyeImage(-.032f,3,true).second==left.second,"Live aircraft flare failed stereo rendering");
   std::cout<<"AIRCRAFT FLARE "<<name<<" live sprites "<<left.first<<" eye pixels "<<pixelCount(left.second)<<"/"<<pixelCount(right.second)<<"\n";
  }
  for(int step=1;step<=35;++step){
   world.advance(1/30.f,fleet,0,0,false,{});
   effects.updateCountermeasureSprites(world.poses(),world.timeNs(),3);
  }
  check(world.poses().size()==burst,"Original burst or authored visual ports changed");
  check(world.poses().front().serial==first.serial,"First projectile lost its serial between ticks");
  if(name=="ustnk_m1a2"){
   const auto left=eyeImage(-.032f,3,true),right=eyeImage(.032f,3,true),repeat=eyeImage(-.032f,3,true);
   const auto unlit=eyeImage(-.032f,3,false);
   check(left.first>0 && left.first==right.first && left.first==unlit.first,"Smoke stereo/lighting count mismatch");
   check(pixelCount(left.second)>0&&pixelCount(right.second)>0&&left.second!=right.second&&left.second==repeat.second,"Trigger failed visible stereo replay");
   mapChangesColour=left.second!=unlit.second;
   std::cout<<"CLEAN SWEEP dynamic vehicle smoke "<<left.first<<" sprites; lit pixels "<<pixelCount(left.second)<<"/"<<pixelCount(right.second)<<"\n";
  }
  if(name=="ahe_ah1z"){
   world.advance(.01f,fleet,0,0,true,{});
   check(world.poses().size()==burst,"Countermeasure reload was bypassed");
   world.advance(5.1f,fleet,std::nullopt,-1,false,{});
   check(world.poses().empty(),"Original airborne attachment lifetime exceeded");
   world.advance(0,fleet,0,0,true,{});
   check(world.poses().size()==1&&world.poses()[0].serial>burst,"Empty vehicle's original auto reload did not complete");
   world.advance(.01f,fleet,std::nullopt,-1,false,[](Vec3f a,Vec3f){return ProjectileHit{0,a,{},true};});
   check(world.poses().empty(),"World collision sweep did not end attachment");
  }
  ++checked;
 };
 for(size_t i=0;i<aircraft.size();++i)exercise(aircraft[i],i<7?5:6,"e_flare_decoy");
 for(const auto& name:armor)exercise(name,2,"e_smokegrenade");
 std::cout<<"TRIGGER REPLAY "<<checked<<" native roots, "<<passengers<<" non-owner seats\n";
 reset();map.destroy();
 check(mapChangesColour,"Clean Sweep native ground/sun lighting did not affect dynamic smoke");
 std::cout<<"VEHICLE TRIGGER PASS "<<checked<<" native vehicle roots "<<passengers<<" crew seat ownership checks, burst/reload/expiry/collision and stereo readback\n";
}
