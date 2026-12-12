#include "held_visual.h"
#include "vr_pose_xr.h"
#include <set>
#include "tracked_item_checks.inc"
#include "held_sprite_checks.inc"
static std::string visibleWeaponHudTexture(OriginalHud& hud,const char* node){
 for(const auto* piece:hud.pieces())
  if(piece->node && piece->node->name==node && piece->tint.a>.001f && !piece->geometry.indices.empty())
   return piece->texture;
 return {};
}
static void checkHeldItems(const std::string& directory,const std::string& output,Bf2World& world,Scene& gear,WeaponVisual& effects){
 HeldVisual held;held.load(directory+"/"+equipmentAssetPrefix(world.armyName(2))+"held-poses.bfh",gear);
 std::ofstream(output+".sprites.tsv").close();
 const int width=320,height=240;
 XrMatrix4x4f projection;XrFovf fov{-.59f,.59f,.47f,-.47f};
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.04f,10.f);
 XrPosef grip{{0,0,0,1},{0,0,0}};
 glViewport(0,0,width,height);
 std::vector<unsigned char> pixels(width*height*4);
 std::ofstream gallery(output+".held",std::ios::binary),slots(output+".slots");
 std::ofstream trackingImages(output+".tracking",std::ios::binary);
 std::ofstream graspImages(output+".grasp",std::ios::binary),graspChecks(output+".grasp.tsv");
 std::ofstream itemHud(output+".weapon-hud.tsv");
 std::ofstream ammoHud(output+".ammo.tsv");
 std::set<int> models;int occupied=0;
 world.reset();BodySlots body;body.update({0,1.65f,0},0,.01f,true);
 {
  auto& kit=world.equipment();BodySlots moved;VrSlotLayout layout;
  layout.placements[2]={{.55f,.1f,.25f},{33,-17,42}};moved.placement(true,.72f,layout,.10f);
  moved.update({1,1.65f,2},.42f,.01f,true);
  auto gearPose=VrSlotLayout::gear(2,true,moved.nativeAnchor(2));const auto xr=openXrPose(gearPose);
  if(!CleanVR::Near(bf2Pose(xr),gearPose))throw std::runtime_error("Saved kit pose lost rotation or position converting to OpenXR");
  const auto anchor=moved.anchor(2);
  if(obf2::length(anchor-obf2::Vec3f{xr.position.x,xr.position.y,xr.position.z})>.0001f||
     moved.hover(anchor,kit)!=2||moved.hover(anchor+obf2::Vec3f{0,.12f,0},kit)==2)
   throw std::runtime_error("Game pickup volume and rendered grip disagree");
  moved.placement(true,.72f,layout,.20f);
  if(moved.hover(anchor+obf2::Vec3f{0,.12f,0},kit)!=2)throw std::runtime_error("Applied grab radius ignored");
  for(int slot=0;slot<7;++slot)for(bool chest:{true,false}){
   const auto gear=VrSlotLayout::gear(slot,chest,CleanVR::Identity());
   const auto forward=CleanVR::Row(bf2Pose(openXrPose(gear)),2);
   if(CleanVR::Dot(forward,CleanVR::InventoryGameplay::BarrelDirection(slot,chest))<.9999f)throw std::runtime_error("Holstered gear direction differs from PCVR");
  }
  std::cout<<"BODY SLOTS PASS tracked OpenXR pose, carried gear direction, saved grab volume and adjustable radius\n";
 }
 for(unsigned kit=0;kit<7;kit++){
  if(!world.selectKit(kit))throw std::runtime_error("Kit selection");
  auto& inventory=world.equipment();
  for(int slot=0;slot<7;slot++){
   if(!inventory.inSlot(slot))continue;
   if(body.hover(body.anchor(slot),inventory)!=slot||!inventory.equip(slot))throw std::runtime_error("Unreachable body slot");
   const auto& weapon=inventory.weapon();auto& def=weapon.definition;
   slots<<inventory.kit().name<<'\t'<<slot<<'\t'<<def.itemIndex<<'\t'<<def.name<<'\n';++occupied;
   for(size_t mode=0;mode<def.fireModes.size();++mode){
    for(int i=0;i<8;++i)world.updateHud(.05f,{0,1.65f,0},0);
    auto& hud=world.originalHud();
    if(mode==0){
     const auto& strings=hud.manager().strings();
     ammoHud<<inventory.kit().name<<'\t'<<def.name<<'\t'<<weapon.ammo<<'\t'<<weapon.spareMagazines
            <<'\t'<<strings.at("PrimaryAmmoString")<<'\t'<<strings.at("PrimaryClipString")<<'\t'<<def.minimumReloadDelay<<'\n';
    }
    itemHud<<inventory.kit().name<<'\t'<<def.name<<'\t'<<def.fireModes[weapon.fireMode];
    for(const char* node:{"BottomRightBar","PrimarySingleAmmoFaded","PrimaryAmmoFadedBar",
                         "PrimaryClipCount","PrimaryEternalIcon","PrimaryEternalMagsIcon","ShotSelect"}){
     const auto texture=visibleWeaponHudTexture(hud,node);
     itemHud<<'\t'<<(texture.empty()?"-":texture);
    }
    itemHud<<'\n';
    if(def.fireModes.size()>1 && !inventory.weapon().cycleFireMode())throw std::runtime_error("HUD fire mode cycle");
   }
   if(!models.insert(def.model).second)continue;
   checkHeldSprites(effects,def,output,projection,width,height);
   checkTrackedItem(held,inventory,body,kit,slot,gear,graspImages,graspChecks);
   held.reset();held.update(0,weapon,{});held.update(10,weapon,{});
   XrMatrix4x4f vp,view=held.referenceView();XrMatrix4x4f_Multiply(&vp,&projection,&view);
   auto draw=[&](bool arms,bool item){
    glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    held.draw(vp,grip,kit,gear,arms,item);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    unsigned visible=0;for(size_t i=0;i<pixels.size();i+=4)visible+=pixels[i]+pixels[i+1]+pixels[i+2]>18;
    return visible;
   };
   unsigned arms=draw(true,false),item=draw(false,true);
   if(arms<70||item<30||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Incomplete held mesh "+def.name+" arms="+std::to_string(arms)+" item="+std::to_string(item));
   draw(true,true);auto ready=pixels;
   glClearColor(.095f,.115f,.13f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);held.draw(vp,grip,kit,gear);
   glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());gallery.write((const char*)&def.model,4);gallery.write((const char*)pixels.data(),pixels.size());
   WeaponFrame fire;fire.shot=true;held.update(0,weapon,fire);held.update(.08f,weapon,{});draw(true,true);
   unsigned changed=0;for(size_t i=0;i<pixels.size();i+=4)changed+=std::abs(int(pixels[i])-int(ready[i]))>5;
   if(changed<25)throw std::runtime_error("Static use animation "+def.name);
   held.reset();held.update(0,weapon,{});held.update(.12f,weapon,{});draw(true,true);
   if(pixels==ready)throw std::runtime_error("Static deploy animation "+def.name);
   if(held.hasReload(def.model)){
    held.update(10,weapon,{});
    WeaponFrame reload;reload.reloadStarted=true;held.update(0,weapon,reload);held.update(.2f,weapon,{});draw(true,true);
    if(pixels==ready)throw std::runtime_error("Static reload animation "+def.name);
   }
   // Feed tracked poses through the same PCVR hand solve used by OpenXR.
   const XrPosef head{{0,0,0,1},{0,1.65f,0}},right{{0,0,0,1},{.14f,1.38f,-.30f}};
   XrPosef left{{0,0,0,1},{-.23f,1.36f,-.4f}};
   auto track=[&](float squeeze,const XrPosef* offhand,bool armed=true){
    held.update(10,weapon,{});if(!held.track(head,right,right,offhand,squeeze,weapon,armed))throw std::runtime_error("PCVR solve rejected "+def.name);
   };
   auto distance=[](XrVector3f a,XrVector3f b){return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z);};
   auto captureTracking=[&](uint32_t id){
    XrMatrix4x4f headWorld,headView,eye;XrVector3f ones{1,1,1};
    XrMatrix4x4f_CreateTranslationRotationScale(&headWorld,&head.position,&head.orientation,&ones);XrMatrix4x4f_InvertRigidBody(&headView,&headWorld);
    XrFovf inspect{-1.05f,1.05f,.50f,-1.0f};XrMatrix4x4f wide;XrMatrix4x4f_CreateProjectionFov(&wide,GRAPHICS_OPENGL_ES,inspect,.04f,10.f);XrMatrix4x4f_Multiply(&eye,&wide,&headView);
    glClearColor(.095f,.115f,.13f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);held.draw(eye,right,kit,gear);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());trackingImages.write((char*)&id,4);trackingImages.write((char*)pixels.data(),pixels.size());
   };
   track(0,&left);if(def.kind==ItemKind::Defibrillator)captureTracking(2);auto before=held.jointPosition(7),mainWrist=held.jointPosition(33),paddle=held.jointPosition(55);
   left.position.x-=.12f;track(0,&left);
   if(distance(before,held.jointPosition(7))<.10f||distance(mainWrist,held.jointPosition(33))>.005f)throw std::runtime_error("Coupled controller wrists "+def.name);
   if(def.kind==ItemKind::Defibrillator)captureTracking(3);
   if(def.kind==ItemKind::Defibrillator&&distance(paddle,held.jointPosition(55))<.10f)throw std::runtime_error("Left paddle detached");
   // Independent ObjectTemplate attachment translations from Objects_server.zip.
   struct FlashReference {const char* mesh;obf2::Vec3f position;float lightOffset;};
   static const std::map<std::string,FlashReference> flashMounts{
    {"eurif_hk21",{"p_muzz_m4_1p",{0,.0720902f,.571102f},.144802f}},
    {"gbrif_benelli_m4",{"p_muzz_shotgun_3p",{0,.0568256f,.639104f},.18269f}},
    {"gbrif_l96a1",{"p_muzz_coax_3p",{0,.0271032f,.612798f},.120361f}},
    {"usrif_m16a2",{"p_muzz_m4_1p",{-.00513785f,.0539762f,.595038f},.144802f}},
    {"usrif_m203",{"p_muzz_m4_1p",{-.00335911f,.0485785f,.623278f},.144802f}},
    {"usrif_m4",{"p_muzz_m4_1p",{0,.0151088f,.496909f},.144802f}},
    {"uslmg_m249saw",{"p_muzz_m4_1p",{0,.0720902f,.571102f},.144802f}},
    {"uspis_92fs",{"p_muzz_handgun_3p",{0,.0351048f,.137087f},.0623741f}},
    {"usrif_m24",{"p_muzz_coax_3p",{0,.0271032f,.612798f},.120361f}},
    {"usrif_remington11-87",{"p_muzz_shotgun_3p",{0,.0223383f,.517808f},.18269f}}
   };
   if(const auto mount=flashMounts.find(def.name);mount!=flashMounts.end()){
    const auto& reference=mount->second;
    if(def.firstPersonFlashes.size()!=1||def.firstPersonFlashes.front().geometry!=reference.mesh)
     throw std::runtime_error("Missing original first-person effect on "+def.name);
    auto position=obf2::transformPoint(def.firstPersonFlashes.front().attachment,{0,0,0});
    auto light=reference.position+obf2::Vec3f{0,0,reference.lightOffset};
    if(obf2::length(position-reference.position)>1e-6f||obf2::length(def.muzzleLight.itemPosition-light)>1e-6f)
     throw std::runtime_error("Native flash and light attachments differ on "+def.name);
    effects.startHeldFlash(def,1000000000);
    for(float eyeOffset:{-.031f,.031f}){
     XrMatrix4x4f view;XrMatrix4x4f_CreateTranslation(&view,-eyeOffset,-1.48f,0);
     XrMatrix4x4f vp;XrMatrix4x4f_Multiply(&vp,&projection,&view);
     glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
     if(!effects.drawHeldFlash(vp,held.itemWorld(right),1010000000))throw std::runtime_error("Missing stereo muzzle geometry");
     glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
     unsigned lit=0;for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]>20||pixels[i+1]>20||pixels[i+2]>20)++lit;
     if(!lit||effects.drawHeldFlash(vp,held.itemWorld(right),1020000001))
         throw std::runtime_error("Native muzzle flash visibility or expiry");
     // Repeat the live draw order with the held model in the depth buffer.
     // A flash placed inside the model could pass the effect-only readback.
     glClearColor(.095f,.115f,.13f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
     held.draw(vp,right,kit,gear);
     glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
     auto withoutFlash=pixels;
     effects.drawHeldFlash(vp,held.itemWorld(right),1010000000);
     glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
     unsigned visibleOnItem=0;
     for(size_t i=0;i<pixels.size();i+=4)
      if(std::abs(int(pixels[i])-withoutFlash[i])>5||std::abs(int(pixels[i+1])-withoutFlash[i+1])>5||
         std::abs(int(pixels[i+2])-withoutFlash[i+2])>5)++visibleOnItem;
     if(!visibleOnItem||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Occluded muzzle flash on "+def.name);
     std::cout<<"MUZZLE FLASH GLES PASS "<<def.name<<" eye="<<eyeOffset<<" meshPixels="<<lit
              <<" equippedPixels="<<visibleOnItem<<" durationMs=20\n";
    }
   }else if(!def.firstPersonFlashes.empty())throw std::runtime_error("Unexpected first-person mesh on "+def.name);
   if(def.name=="usrif_m16a2"){
    track(0,nullptr);auto contact=held.jointPosition(7);
    left.position={right.position.x+contact.x,right.position.y+contact.y,right.position.z+contact.z};
    track(.9f,&left);if(!held.supporting())throw std::runtime_error("M16 support grip acquisition");
    captureTracking(0);left.position.x-=.1f;track(.5f,&left);if(!held.supporting())throw std::runtime_error("Support grip hysteresis");
    track(.2f,&left);captureTracking(1);if(held.supporting())throw std::runtime_error("Support grip release");
    // Replay the same small offhand motion with each PCVR setting. Compare
    // the actual firing direction used by the live local weapon adapter.
    auto supportedAim=[&](bool stock,bool smoothing){
     VrPreferences prefs;prefs.virtualStock=stock;prefs.aimSmoothing=smoothing;
     XrPosef grip=right;grip.position={.16f,1.54f,-.21f};
     auto solve=[&](const XrPosef* support,float pressure,std::int64_t time){
      held.update(.01f,weapon,{});
      if(!held.track(head,grip,grip,support,pressure,weapon,true,prefs,time))throw std::runtime_error("M16 settings replay pose");
     };
      // PC binds the support socket only after a stable 1P animation interval.
      // Sample the same interval at tracking rate before testing the settings.
      held.resetTracking();
      for(std::int64_t t=1000000000;t<=2300000000;t+=10000000)solve(nullptr,0,t);
      auto target=held.jointPosition(7);
     XrPosef off=grip;off.position={grip.position.x+target.x,grip.position.y+target.y,grip.position.z+target.z};
      solve(&off,.9f,2310000000);off.position.x+=.002f;solve(&off,.9f,2320000000);
     if(!held.supporting())throw std::runtime_error("M16 settings replay lost foregrip");
     return held.forward(def);
    };
    auto direct=supportedAim(false,false),stock=supportedAim(true,false),smooth=supportedAim(true,true);
    if(distance(direct,stock)<.0001f||distance(stock,smooth)<.00001f)throw std::runtime_error("PCVR weapon settings did not change supported aim");
   }
   track(1,&left,false);if(held.supporting())throw std::runtime_error("Holstered item held support grip");
   std::cout<<"HELD "<<def.name<<" arms="<<arms<<" item="<<item<<" motionPixels="<<changed<<'\n';
  }
 }
 world.equipment().stow();
 for(int i=0;i<8;++i)world.updateHud(.05f,{0,1.65f,0},0);
 if(!visibleWeaponHudTexture(world.originalHud(),"BottomRightBar").empty())
  throw std::runtime_error("Stowed item left the ammunition panel visible");
 if(!itemHud)throw std::runtime_error("Could not save weapon HUD replay");
 if(models.size()!=21||!gallery||!slots||!ammoHud)throw std::runtime_error("Incomplete inventory graphics");
 if(!graspImages||!graspChecks)throw std::runtime_error("Incomplete tracked-item graphics");
 std::cout<<"PALM GRASP GLES PASS 21 items, two rotated controllers and both eye projections per item\n";
 std::cout<<"HELD PASS "<<occupied<<" occupied slots across 7 "<<world.armyName(2)<<" kits, "<<models.size()<<" original animated items\n";
 std::cout<<"TRACKED HANDS PASS independent wrists for 21 items, separate paddles, support acquire/hold/release and stow\n";
 held.destroy();glViewport(0,0,1024,1024);
}
