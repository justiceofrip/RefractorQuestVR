// Offscreen GLES smoke test: does not create an Activity or take over the HMD.
#include "soldier_visual.h"
#include "weapon_visual.h"
#include "scene.h"
#include "hud_visual.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include "eye_target.h"
#include "map_fidelity_checks.inc"
#include "fushe_environment_checks.inc"
#include "weather_checks.inc"
#include "held_checks.inc"
#include "firing_camera_checks.inc"
#include "soldier_lighting_checks.inc"
#include "soldier_stance_checks.inc"
#include "cockpit_checks.inc"
#include "terrain_light_checks.inc"
#include "rotor_checks.inc"
#include "faction_checks.inc"
#include "countermeasure_checks.inc"
#include "jet_exhaust_checks.inc"
#include "jet_exterior_checks.inc"
#include "countermeasure_radial_checks.inc"
#include "countermeasure_trigger_checks.inc"
#include "body_slot_checks.inc"
static void checkExterior(Scene& scene,const char* model,float distance,unsigned& revision){
 // Render the normal round asset against a sky-only view, then subtract the
 // same camera with the asset removed. Darkness in the sky cannot pass this test.
 RoundAsset asset{0,0,0,model,{scene.spawn[0],scene.spawn[1]+1800.f,scene.spawn[2]}, {38,0,0}};
 XrVector3f camera{0,1800.f+distance*.15f,distance},one{1,1,1};
 XrQuaternionf pitch{-.065f,0,0,std::sqrt(1.f-.065f*.065f)};
 XrMatrix4x4f transform,view,projection,vp;
 XrMatrix4x4f_CreateTranslationRotationScale(&transform,&camera,&pitch,&one);
 XrMatrix4x4f_InvertRigidBody(&view,&transform);
 XrFovf fov{-.52f,.52f,.52f,-.52f};
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,scene.environment.viewDistance);
 XrMatrix4x4f_Multiply(&vp,&projection,&view);
 auto capture=[&](const std::vector<RoundAsset>& objects){
  scene.map->syncRoundAssets(objects,++revision);
  glViewport(0,0,256,256);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  scene.drawMap(vp,camera);
  std::vector<unsigned char> pixels(256*256*4);
  glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Exterior GPU readback failed");
  return pixels;
 };
 auto sky=capture({}),visible=capture({asset});
 int changed=0,lit=0;std::array<bool,256> shades{};
 for(size_t i=0;i<sky.size();i+=4){
  int difference=0;
  for(int c=0;c<3;c++)difference=std::max(difference,std::abs(int(sky[i+c])-int(visible[i+c])));
  if(difference<=3)continue;
  ++changed;
  int value=std::max({visible[i],visible[i+1],visible[i+2]});
  shades[value]=true;
  if(value>12)++lit;
 }
 const auto tones=std::count(shades.begin(),shades.end(),true);
 if(changed<140 || lit<100 || tones<12)throw std::runtime_error("Missing or unlit exterior "+std::string(model)+
     " pixels="+std::to_string(changed)+" lit="+std::to_string(lit)+" shades="+std::to_string(tones));
 std::cout<<"EXTERIOR GLES PASS "<<model<<" pixels="<<changed<<" lit="<<lit<<" shades="<<tones<<'\n';
}
static void captureKarkandMinimap(Bf2World& world,const char* output){
 // Original 10:54:21 PC capture, registered to the 512-square ingameMap.
 const auto eye=world.toRender({-144,0,-124});
 for(int i=0;i<50;++i)world.updateHud(.05f,eye,329);
 auto& hud=world.originalHud();
 const auto& parts=hud.pieces();
 const auto terrain=std::find_if(parts.begin(),parts.end(),[](const auto* p){
  return p->texture.starts_with("Levels/") && p->mapMaskTransform[2]>0;
 });
 if(terrain==parts.end())throw std::runtime_error("No Karkand combat minimap to compare");
 const auto& mask=(*terrain)->mapMaskTransform;
 MenuPanel panel;panel.place({0,0,0},0);
 const float sx=panel.width()*.5f,sy=sx/panel.aspect;
 // Project the script's 192-unit compass crop out of its 197-unit minimap.
 XrMatrix4x4f vp;XrMatrix4x4f_CreateIdentity(&vp);
 vp.m[0]=2*197*mask[2]/(192*sx);
 vp.m[5]=-2*197*mask[3]/(192*sy);
 vp.m[10]=0;
 vp.m[12]=-vp.m[0]*(panel.center.x+sx*(mask[0]+99.f/(197*mask[2])));
 vp.m[13]=-vp.m[5]*(panel.center.y+sy*(mask[1]+99.f/(197*mask[3])));
 HudVisual renderer;renderer.initialize();renderer.prepare(hud);
 constexpr int resolution=192;
 std::vector<unsigned char> pixels(resolution*resolution*4);
 glViewport(0,0,resolution,resolution);
 // Use a uniform background sampled immediately left of the native minimap
 // (sRGB 197,175,131) so that its default 20% transparency remains observable.
 glClearColor(.5583f,.4287f,.227f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 renderer.drawPanel(vp,panel);
 glReadPixels(0,0,resolution,resolution,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 if(glGetError()!=GL_NO_ERROR || renderer.missingTextures())throw std::runtime_error("Minimap GLES readback failed");
 std::ofstream file(std::string(output)+".minimap",std::ios::binary);
 file.exceptions(std::ios::failbit|std::ios::badbit);
 file.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
 renderer.destroy();

 // Exercise the linear swapchain fallback on the same graphics driver. Encode
 // the resulting linear samples for display before comparing the two outputs.
 GLint previousFramebuffer=0;glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previousFramebuffer);
 GLuint linearFbo=0,linearColor=0;
 glGenFramebuffers(1,&linearFbo);glBindFramebuffer(GL_FRAMEBUFFER,linearFbo);
 glGenRenderbuffers(1,&linearColor);glBindRenderbuffer(GL_RENDERBUFFER,linearColor);
 glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,resolution,resolution);
 glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,linearColor);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Linear HUD target incomplete");
 glClear(GL_COLOR_BUFFER_BIT);
 HudVisual linearHud;linearHud.initialize(GL_RGBA8);linearHud.prepare(hud);linearHud.drawPanel(vp,panel);
 std::vector<unsigned char> linearPixels(pixels.size());glReadPixels(0,0,resolution,resolution,GL_RGBA,GL_UNSIGNED_BYTE,linearPixels.data());
 linearHud.destroy();glBindFramebuffer(GL_FRAMEBUFFER,previousFramebuffer);
 glDeleteFramebuffers(1,&linearFbo);glDeleteRenderbuffers(1,&linearColor);
 double difference=0;int channels=0;
 for(int y=0;y<resolution;++y)for(int x=0;x<resolution;++x){
  if(std::hypot(x+.5-resolution*.5,y+.5-resolution*.5) > .395*resolution)continue;
  const auto pixel=4*(y*resolution+x);
  for(int channel=0;channel<3;++channel){
   const float value=linearPixels[pixel+channel]/255.f;
   const float display=value<=.0031308f ? value*12.92f : 1.055f*std::pow(value,1/2.4f)-.055f;
   difference+=std::abs(255*display-pixels[pixel+channel]);
   ++channels;
  }
 }
 if(glGetError()!=GL_NO_ERROR || difference/channels>12)throw std::runtime_error("Linear and sRGB minimap output diverged");
 std::cout<<"MINIMAP GLES PASS sRGB and linear eye formats, mean RGB difference="<<difference/channels<<'\n';
}
static void drawNativeSpawns(const char* data,const char* output,const LevelChoice& level,bool captureCockpits){
 Scene scene;scene.load(std::string(data)+"/"+level.stem+".bfq");
 Bf2World world;world.load(data,{scene.spawn[0],scene.spawn[1],scene.spawn[2]}, {},level);world.beginRound();
 checkSoldierLighting(world,scene.environment);
 scene.map->syncRoundAssets(world.roundAssets(),world.assetRevision());
 if(world.roundAssets().empty() || scene.map->activeAssetCount()!=world.roundAssets().size())
  throw std::runtime_error("Native spawner geometry missing on "+std::string(level.folder));
 std::string reason;bool deployed=false;
 for(const auto& flag:world.round().flags())if(flag.owner()==2&&world.deploy({2,5,flag.definition().id},reason)){deployed=true;break;}
 if(!deployed)throw std::runtime_error("Native spawn unavailable: "+reason);
 const auto feet=world.renderedFeet();
 const XrVector3f pos{feet.x,feet.y+1.65f,feet.z},one{1,1,1};
 XrMatrix4x4f projection;XrFovf fov{-.85f,.85f,.85f,-.85f};
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,scene.environment.viewDistance);
 constexpr int size=256;
 std::ofstream captures(output,std::ios::binary);
 captures.exceptions(std::ios::failbit|std::ios::badbit);
 std::vector<unsigned char> pixels(size*size*4);
 for(int direction=0;direction<4;direction++){
  const float halfYaw=direction*.785398163f;
  XrQuaternionf facing{0,std::sin(halfYaw),0,std::cos(halfYaw)};
  XrMatrix4x4f model,view,vp;
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&facing,&one);
  XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glViewport(0,0,size,size);glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);
  glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  scene.drawMap(vp,pos);scene.map->drawGrowth(vp,pos,scene.environment);scene.map->drawEffects(vp,{facing,pos},1,scene.environment);
  glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  if(glGetError()!=GL_NO_ERROR || !scene.drawnTriangles)throw std::runtime_error("Empty or failed native spawn draw");
  unsigned changes=0;for(size_t i=4;i<pixels.size();i+=4)
   if(std::memcmp(&pixels[i-4],&pixels[i],3))++changes;
  if(changes<100)throw std::runtime_error("Spawn image is uniform");
  captures.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
 }
 unsigned revision=world.assetRevision();
 const std::string id=level.id();
 if(id=="dragon_valley")checkDragonLightmapBorders();
 const char* cockpitOutput=captureCockpits?output:nullptr;
 if(id=="strike_at_karkand"){
  checkExterior(scene,"usjep_hmmwv",9,revision);
  checkOccupiedView(scene,world,"usjep_hmmwv",0,revision,cockpitOutput);
  checkOccupiedView(scene,world,"jep_vodnik",5784,revision,cockpitOutput);
  captureKarkandMinimap(world,output);
 }
 if(id=="zatar_wetlands" || id=="daqing_oilfields" || id=="dalian_plant" || id=="dragon_valley"){
  checkExterior(scene,"ahe_ah1z",25,revision);
  checkExterior(scene,id=="zatar_wetlands"?"ahe_havoc":"ahe_z10",25,revision);
  if(cockpitOutput)captureHelicopterFlight(scene,world,cockpitOutput,id);
 }
 if((id=="songhua_stalemate" || id=="operationsmokescreen") && cockpitOutput)captureHelicopterFlight(scene,world,cockpitOutput,id);
 if(id=="operation_clean_sweep"){
  checkExterior(scene,"usthe_uh60",26,revision);
  checkExterior(scene,"the_mi17",26,revision);
  checkExterior(scene,"usair_f15",29,revision);
  checkExterior(scene,"ruair_su34",29,revision);
  checkOccupiedView(scene,world,"usthe_uh60",6893,revision,cockpitOutput);
  checkUh60RotorMotion(scene,world,revision);
  checkOccupiedView(scene,world,"usair_f15",6002,revision,cockpitOutput);
  checkOccupiedView(scene,world,"ruair_su34",3860,revision,cockpitOutput);
  if(cockpitOutput)captureHelicopterFlight(scene,world,cockpitOutput,id);
 }
 scene.destroy();
 std::cout<<"MAP GLES PASS "<<level.folder<<" native spawn, four directions\n";
}
int main(int argc,char** argv)try{
 if(argc==4 && std::string_view(argv[2])=="--body-slots"){body_slot_checks::run(argv[1],argv[3]);return 0;}
 if(argc<3 || argc>5 || (argc==5 && std::string(argv[4])!="--capture-cockpits" && std::string(argv[3])!="--held-items"))
  throw std::runtime_error("render_checks DATA OUTPUT_RGBA [--countermeasure-radial | --countermeasure-trigger | --countermeasures | --held-items | --soldier-stances | --soldier-transitions | LEVEL [--capture-cockpits]]");
 auto display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(!eglInitialize(display,nullptr,nullptr))throw std::runtime_error("EGL initialize");
 eglBindAPI(EGL_OPENGL_ES_API);EGLint attrs[]={EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,24,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};EGLConfig config;EGLint count;
 if(!eglChooseConfig(display,attrs,&config,1,&count)||!count)throw std::runtime_error("EGL config");
 EGLint ctx[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};auto context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);
 EGLint surfaceAttrs[]={EGL_WIDTH,1024,EGL_HEIGHT,1024,EGL_NONE};auto surface=eglCreatePbufferSurface(display,config,surfaceAttrs);
 if(!eglMakeCurrent(display,surface,surface,context))throw std::runtime_error("EGL current");
 // Match the sRGB OpenXR eye target when reading screenshots from the GPU.
 GLuint framebuffer,colorTarget,depthTarget;
 glGenFramebuffers(1,&framebuffer);glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
 glGenRenderbuffers(1,&colorTarget);glBindRenderbuffer(GL_RENDERBUFFER,colorTarget);glRenderbufferStorage(GL_RENDERBUFFER,GL_SRGB8_ALPHA8,1024,1024);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,colorTarget);
 glGenRenderbuffers(1,&depthTarget);glBindRenderbuffer(GL_RENDERBUFFER,depthTarget);glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,1024,1024);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depthTarget);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Test sRGB eye framebuffer");
 std::cout<<"GPU "<<glGetString(GL_RENDERER)<<" "<<glGetString(GL_VERSION)<<'\n';
 if(argc==3){
  constexpr int size=256;HudVisual overlay;overlay.initialize();
  glViewport(0,0,size,size);XrMatrix4x4f projection;
  XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.6f,.6f,.6f,-.6f},.05f,20.f);
  for(float eye:{-.032f,.032f}){
   XrMatrix4x4f view,vp;XrMatrix4x4f_CreateTranslation(&view,-eye,0,0);XrMatrix4x4f_Multiply(&vp,&projection,&view);
   glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   if(overlay.drawSlotMarker(vp,projection,{0,0,-.06f},size,size)||overlay.drawSlotMarker(vp,projection,{5,0,-.4f},size,size)||
      !overlay.drawSlotMarker(vp,projection,{0,0,-.4f},size,size))throw std::runtime_error("Slot marker near/edge clipping");
   std::vector<unsigned char> image(size*size*4);glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
   int first=size,last=-1,fill=0,outline=0;
   for(int y=0;y<size;++y)for(int x=0;x<size;++x){
    const auto* p=image.data()+4*(y*size+x);
    if(p[2]>15&&p[2]>p[1]&&p[1]>p[0]){first=std::min(first,x);last=std::max(last,x);if(p[2]>230)++outline;else ++fill;}
   }
   const float center=size*.5f*(1-eye/.4f*projection.m[0]),radius=size*.5f*.055f/.4f*projection.m[0];
   if(std::abs(first-(center-radius))>2||std::abs(last-(center+radius))>2||fill<1500||outline<100||glGetError()!=GL_NO_ERROR)
    throw std::runtime_error("Stereo slot marker disk or meridians differ from PC projection");
  }
  overlay.destroy();std::cout<<"SLOT MARKER PASS both eye projections, disk, meridians, near and edge clipping\n";
 }
 if(argc==4 && std::string_view(argv[3])=="--weather-preview"){
  checkWeatherPreview(argv[1],argv[2]);return 0;
 }
 if(argc==4 && std::string(argv[3])=="--fushe-environment"){
  checkFuSheEnvironment(argv[1],argv[2]);return 0;
 }
 if(argc==4 && std::string(argv[3])=="--faction-switches"){
  FactionChecks::checkMapChanges(argv[1]);return 0;
 }
 if(argc==4 && std::string(argv[3])=="--jet-exterior"){
  WeaponVisual effects;effects.initialize(argv[1]);checkJetExteriors(argv[2],effects);effects.destroy();return 0;
 }
 if(argc==4 && std::string(argv[3])=="--jet-exhaust"){
  WeaponVisual effects;effects.initialize(argv[1]);checkJetExhaust(argv[2],effects);effects.destroy();return 0;
 }
 if(argc==4 && std::string(argv[3])=="--countermeasure-radial"){
  WeaponVisual effects;effects.initialize(argv[1]);renderRadialWindows(effects);effects.destroy();return 0;
 }
 if(argc==4 && std::string(argv[3])=="--countermeasure-trigger"){
  WeaponVisual effects;effects.initialize(argv[1]);checkCountermeasureTriggers(argv[1],effects);effects.destroy();return 0;
 }
 if(argc==4 && std::string(argv[3])=="--countermeasures"){
  WeaponVisual effects;effects.initialize(argv[1]);checkVehicleCountermeasureEffects(effects);effects.destroy();return 0;
 }
 const bool heldOnly=argc>=4 && std::string(argv[3])=="--held-items";
 const bool transitions=argc==4 && std::string(argv[3])=="--soldier-transitions";
 const bool stancesOnly=transitions || (argc==4 && std::string(argv[3])=="--soldier-stances");
 if(argc>=4 && !heldOnly && !stancesOnly){
  auto* level=preparedLevel(argv[3]);
  if(!level)throw std::runtime_error("Unknown prepared level");
  drawNativeSpawns(argv[1],argv[2],*level,argc==5);
  return 0;
 }
 const auto* heldLevel=heldOnly && argc==5?preparedLevel(argv[4]):preparedLevel("Strike_at_Karkand");
 if(!heldLevel)throw std::runtime_error("Unknown held-item map");
 std::ifstream scene(std::string(argv[1])+"/"+heldLevel->stem+".bfq",std::ios::binary);WorldPoint origin;scene.seekg(24);scene.read((char*)&origin,sizeof(origin));if(!scene)throw std::runtime_error("Scene origin");
 Bf2World world;world.load(argv[1],origin,{},*heldLevel);WeaponVisual hud;hud.initialize(argv[1]);
 if(argc==3)checkVehicleCountermeasureEffects(hud);
 if(stancesOnly){checkSoldierStances(world,argv[1],argv[2],transitions);return 0;}
 if(heldOnly){
  Scene gear;gear.load(std::string(argv[1])+"/"+equipmentAssetPrefix(world.armyName(2))+"equipment.bfq");
  checkHeldItems(argv[1],argv[2],world,gear,hud);
  gear.destroy();hud.destroy();return 0;
 }
 SoldierVisual actors;actors.load(argv[1]);HudVisual original;original.initialize();Scene map;map.load(std::string(argv[1])+"/karkand.bfq");
 SoldierLightmap soldierLightmap;soldierLightmap.load(world);actors.setLighting(world,soldierLightmap);
 {
  XrMatrix4x4f projection;XrMatrix4x4f_CreateIdentity(&projection);
  glViewport(0,0,256,256);glClearColor(0,0,0,1);
  for(auto name:{"p_tracer_g","p_tracer_r","p_tracer_tank"}){
   glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   TracerDefinition tracer{name,3};ShotVisual sample{{-.5f,0,0},{0,0,0},{},.01f,false,false,&tracer};
   hud.draw(projection,nullptr,world.weapon(),{sample},world);
   std::vector<unsigned char> pixels(256*256*4);
   glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
   unsigned visible=0;for(size_t i=0;i<pixels.size();i+=4)if(std::max({pixels[i],pixels[i+1],pixels[i+2]})>8)++visible;
   if(visible==0 || glGetError()!=GL_NO_ERROR)throw std::runtime_error(std::string("Original tracer invisible: ")+name);
   std::cout<<"TRACER ASSET PASS "<<name<<" pixels="<<visible<<'\n';
  }
 }
 actors.setEnvironment(map.environment);
 XrMatrix4x4f vp,projection,view,model;XrFovf fov{-.45f,.45f,.45f,-.45f};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,100.f);
 // Close inspection of the first original soldier, plus actual wrist UI.
 world.startEncounter();
 auto p=world.toRender(world.encounter().enemies().front().feet);XrVector3f pos{p.x,p.y+1.25f,p.z+3.2f},one{1,1,1};XrQuaternionf q{0,0,0,1};
 XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
 XrPosef wrist{{0,0,0,1},{pos.x+.28f,pos.y-.28f,pos.z-.65f}};
 for(int i=0;i<230;i++)world.advanceEncounter(1.f/72,{0,1.65f,0});
 world.updateHud(.01f,{0,1.65f,0},0);original.prepare(world.originalHud());
 std::cout<<"HUD pieces="<<world.originalHud().pieces().size()<<'\n';
 if(world.originalHud().pieces().size()<5)throw std::runtime_error("Original HUD generated no useful geometry");
 for(int i=0;i<30;i++){
  actors.animate(1.f/72,world.encounter());glViewport(0,0,1024,1024);glClearColor(.12f,.18f,.23f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  actors.draw(vp,world);hud.draw(vp,&wrist,world.weapon(),world.shotVisuals(),world);if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GL draw error");
 }
 std::vector<unsigned char> pixels(1024*1024*4);glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("GL readback error");
 std::ofstream image(argv[2],std::ios::binary);image.write((char*)pixels.data(),pixels.size());if(!image)throw std::runtime_error("Image output");
 // Check the exact application scene renderer together with new actors/HUD.
 fov={-.9f,.9f,.9f,-.9f};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,map.environment.viewDistance);
 pos={0,1.65f,0};XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
 XrPosef gun{{0,0,0,1},{.23f,1.25f,-.3f}};wrist.position={-.2f,1.1f,-.6f};
 for(int i=0;i<8;i++){actors.animate(1.f/72,world.encounter());glClearColor(map.environment.color[0],map.environment.color[1],map.environment.color[2],1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);map.drawMap(vp,pos);actors.draw(vp,world);hud.draw(vp,nullptr,world.weapon(),world.shotVisuals(),world);original.draw(vp,XrPosef{q,pos});glFinish();if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Combined map draw error");}
 glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream combined(std::string(argv[2])+".map",std::ios::binary);combined.write((char*)pixels.data(),pixels.size());if(!combined||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Combined scene readback");
 if(original.missingTextures())throw std::runtime_error("Original HUD has missing textures");
 glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);original.draw(vp,XrPosef{q,pos});glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 unsigned colored=0;for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]>8||pixels[i+1]>8||pixels[i+2]>8)++colored;
 std::cout<<"HUD nonblackPixels="<<colored<<'\n';if(colored<1500)throw std::runtime_error("Original HUD draw is empty");
 std::ofstream hudImage(std::string(argv[2])+".hud",std::ios::binary);hudImage.write((char*)pixels.data(),pixels.size());
 world.beginRound();world.updateHud(.05f,{0,1.65f,0},0);
 world.originalHud().showDeployment(false);world.updateHud(.05f,{0,1.65f,0},0);
 world.originalHud().showDeployment(false);original.prepare(world.originalHud());
 for(auto text:{"FriendlyTicketsString","EnemyTicketsString","SpawnInfoString"}){
    bool visible=false;
    for(const auto* piece:world.originalHud().pieces())if(piece->node && piece->node->textVariable==text &&
       piece->tint.a>.01f && !piece->geometry.indices.empty())visible=true;
    if(!visible)throw std::runtime_error(std::string("Missing visible native deployment text: ")+text);
 }
 MenuPanel panel;panel.place({0,1.65f,0},0);
 // Inspect the original deployment at readable scale. The square pbuffer
 // letterboxes the 16:9 panel without changing its proportions or hit targets.
 float inspectAngle=std::atan(panel.width()*.5f/panel.distance);
 fov={-inspectAngle,inspectAngle,inspectAngle,-inspectAngle};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,100.f);XrMatrix4x4f_Multiply(&vp,&projection,&view);
 glClearColor(.04f,.04f,.04f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);original.drawPanel(vp,panel);
 glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 std::ofstream deployImage(std::string(argv[2])+".deploy",std::ios::binary);deployImage.write((char*)pixels.data(),pixels.size());
 std::cout<<"DEPLOY pieces="<<world.originalHud().pieces().size()<<" nativeKit="<<world.originalHud().selectedNativeKit()<<'\n';
 if(world.originalHud().pieces().size()<10||original.missingTextures())throw std::runtime_error("Original deployment geometry/textures incomplete");
 if(glGetError()!=GL_NO_ERROR||!deployImage)throw std::runtime_error("Deployment GPU readback");
 world.originalHud().hideDeployment();world.updateHud(.01f,{0,1.65f,0},0);original.prepare(world.originalHud());
 // Real native US base, previously outside the prototype geometry. Check
 // every view direction, and compare the culler to its uncullled reference.
 std::string reason;if(!world.deploy({2,5,503},reason))throw std::runtime_error("Native base: "+reason);
 auto feet=world.renderedFeet();pos={feet.x,feet.y+1.65f,feet.z};
 fov={-.9f,.9f,.9f,-.9f};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,map.environment.viewDistance);
 double worstMs=0;uint32_t mostDrawn=0;
 for(int direction=0;direction<8;direction++){
  float angle=direction*3.141592654f/4;q={0,std::sin(angle/2),0,std::cos(angle/2)};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(map.environment.color[0],map.environment.color[1],map.environment.color[2],1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  auto began=std::chrono::steady_clock::now();map.drawMap(vp,pos);glFinish();
  worstMs=std::max(worstMs,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count());mostDrawn=std::max(mostDrawn,map.drawnBatches);
  if(!map.drawnBatches||!map.culledBatches)throw std::runtime_error("Full-map frustum culling inactive");
  glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  if(direction==0){std::ofstream base(std::string(argv[2])+".base",std::ios::binary);base.write((char*)pixels.data(),pixels.size());}
  auto culled=pixels;
  glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);map.drawMap(vp,pos,false);
  glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  if(pixels!=culled){
   size_t different=0,maxDelta=0;for(size_t k=0;k<pixels.size();k++){auto d=size_t(std::abs(int(pixels[k])-int(culled[k])));different+=d!=0;maxDelta=std::max(d,maxDelta);}
   std::cout<<"CULL direction="<<direction<<" differingChannels="<<different<<" maxDelta="<<maxDelta<<'\n';
   // Sorting visible draws between empty off-screen draws can round the last
   // colour bit differently on Adreno. A missing edge exceeds this tolerance.
   if(maxDelta>1 || different>32){
   std::ofstream(std::string(argv[2])+".on",std::ios::binary).write((const char*)culled.data(),culled.size());
   std::ofstream(std::string(argv[2])+".off",std::ios::binary).write((const char*)pixels.data(),pixels.size());
   throw std::runtime_error("Culling mismatch direction="+std::to_string(direction)+" channels="+std::to_string(different)+" maxDelta="+std::to_string(maxDelta));}
  }
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Native-base render error");
 }
 std::cout<<"MAP native-base directions=8 culling=verified maxDrawBatches="<<mostDrawn<<" totalBatches="<<map.map->instanceCount()<<" worstOffscreenMs="<<worstMs<<'\n';
 checkKarkandViews(map,world,actors,argv[2]);
 checkFiringCamera(map,world,{{0,.25881905f,0,.96592583f},pos},argv[2]);
 Scene gear;gear.load(std::string(argv[1])+"/equipment.bfq");
 checkHeldItems(argv[1],argv[2],world,gear,hud);
 for(unsigned kit:{3u,5u}){
  world.reset();if(!world.selectKit(kit))throw std::runtime_error("Supply render kit");
  auto& equipment=world.equipment();int slot=0;
  while(slot<7 && (!equipment.inSlot(slot)||!equipment.inSlot(slot)->definition.supplyBag()))++slot;
  if(!equipment.equip(slot))throw std::runtime_error("Supply render slot");
  const WorldPoint hand{0,1.4f,0},dir{0,0,-1};
  world.advanceWeapon(.01f,false,false,hand,hand,dir);
  world.advanceWeapon(.01f,true,false,hand,hand,dir);
  for(int i=0;i<140;i++)world.advanceEncounter(.05f,{0,1.65f,0});
  if(world.supplyBags().size()!=1 || !world.supplyBags().front().resting)throw std::runtime_error("No resting supply model");
  const auto& bag=world.supplyBags().front();auto at=world.toRender(bag.position);
  q={0,0,0,1};pos={at.x,at.y+.10f,at.z+.75f};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  gear.drawSupplyBag(vp,{at.x,at.y,at.z},bag.yaw,bag.model,bag.resting);
  glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  unsigned visible=0;for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]>8||pixels[i+1]>8||pixels[i+2]>8)++visible;
  // With gloss interpreted as opacity, only 241/542 pixels survived at this pose.
  if(!gear.drawnBatches || visible<2000 || glGetError()!=GL_NO_ERROR)throw std::runtime_error("Original supply bag silhouette incomplete");
  std::cout<<"SUPPLY "<<equipment.weapon().definition.name<<" restingPixels="<<visible<<'\n';
 }
 world.beginRound();
 Scene flags;flags.load(std::string(argv[1])+"/karkand-flags.bfq");flags.environment=map.environment;
 SoldierVisual allied;allied.load(argv[1],2);allied.setEnvironment(map.environment);
 allied.setLighting(world,soldierLightmap);
 allied.animate(.05f,world.encounter());
 auto countVisible=[&]{
     glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
     unsigned n=0;for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]>12||pixels[i+1]>12||pixels[i+2]>12)++n;
     return n;
 };
 for(const auto& flag:world.round().flags()){
     auto base=world.toRender(flag.definition().position);
     const float h=.70710678f;
     q={0,h,0,h};pos={base.x+6,base.y+4,base.z};
     XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
     glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);flags.drawFlags(vp,world);
     auto visible=countVisible();std::cout<<"FLAG "<<flag.definition().id<<" pixels="<<visible<<'\n';
     if(visible<1000)throw std::runtime_error("Flag or pole missing at original position");
 }
 const auto& roster=world.encounter().enemies();
 auto bot=std::find_if(roster.begin(),roster.end(),[](auto& b){return b.team==2 && b.health>0;});
 if(bot==roster.end())throw std::runtime_error("Friendly bot missing");
 auto at=world.toRender(bot->feet);pos={at.x,at.y+1,at.z+3};q={0,0,0,1};
 XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
 glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);allied.draw(vp,world);
 if(countVisible()<1500||glGetError()!=GL_NO_ERROR)throw std::runtime_error("US soldier model missing");
 std::cout<<"PASS original flags, two armies and original deployment ticket geometry\n";
 allied.destroy();flags.destroy();
 gear.destroy();original.destroy();hud.destroy();actors.destroy();soldierLightmap.destroy();map.destroy();
 Scene coast;coast.load(std::string(argv[1])+"/sharqi.bfq");
 if(coast.nativeViewDistance!=195)throw std::runtime_error("Sharqi view distance");
 struct SharqiView { const char* label; float x,eyeY,z,yaw,pitch; bool pcReference; };
 // PC references use estimated world-space eyes. Original fixed test views are retained.
 const SharqiView views[]={
  {"tv-station",-154.138f,98.782f,-129.375f,96.4f,0,false},
  {"construction",-257.064f,92.848f,-137.104f,56.f,0,false},
  {"sharqi-hotel",-368.939f,80.848f,-263.125f,25.f,0,false},
  {"sharqi-roof",-107.327f,134.30f,-127.616f,-79.262f,-33.298f,true},
  {"sharqi-lobby",-95.0f,98.78f,-134.75f,-86.389f,-1.f,true},
  {"sharqi-crane-road",-163.727f,102.247f,-92.760f,-99.224f,-3.648f,true},
  {"sharqi-facade",-153.643f,98.753f,-134.882f,90.464f,7.225f,true}
 };
 for(const auto& location:views){
  pos={location.x-coast.spawn[0],location.eyeY-coast.spawn[1],coast.spawn[2]-location.z};
  float yaw=-location.yaw*.00872664626f,pitch=location.pitch*.00872664626f;
  q={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),-std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
  XrFovf lens=location.pcReference?XrFovf{-.8323f,.8323f,.8870f,-.8870f}:XrFovf{-.78f,.78f,.78f,-.78f};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,lens,.05f,coast.nativeViewDistance);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(coast.environment.color[0],coast.environment.color[1],coast.environment.color[2],1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  coast.drawMap(vp,pos);coast.map->drawGrowth(vp,pos,coast.environment);coast.map->drawEffects(vp,{q,pos},1.f,coast.environment);
  glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  std::string label=location.label;
  std::ofstream fp(std::string(argv[2])+"."+label,std::ios::binary);fp.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
  if(!fp||coast.drawnBatches<20||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Sharqi capture failed: "+label);
  std::cout<<"SHARQI VIEW "<<label<<" draws="<<coast.drawnBatches<<" triangles="<<coast.drawnTriangles<<'\n';
 }
 coast.destroy();std::cout<<"SHARQI GRAPHICS PASS three SP16 viewpoints and four PC reference views\n";eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroySurface(display,surface);eglDestroyContext(display,context);eglTerminate(display);
 std::cout<<"PASS 30 actor/HUD frames and 8 combined map frames, shaders, textures, animation and readback\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
