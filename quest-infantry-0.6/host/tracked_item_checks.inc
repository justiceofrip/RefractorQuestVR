// Render the live equipped mesh and animated hands independently from each eye.
// Checking both silhouettes near the controller catches a visible separation
// that a raw first-person animation or a single bone-position check would miss.
static void checkTrackedItem(HeldVisual& held,Equipment& inventory,BodySlots& body,unsigned kit,
                             int slot,const Scene& gear,std::ofstream& gallery,std::ofstream& evidence){
 constexpr int width=320,height=240;
 const auto& weapon=inventory.weapon();const auto& def=weapon.definition;
 inventory.stow();
 const auto hover=body.hover(body.anchor(slot),inventory);
 if(hover!=slot || !inventory.equip(hover) || !inventory.armed())throw std::runtime_error("Tracked draw failed for "+def.name);
 XrPosef head{{-.13f,0,0,.9915f},{0,1.65f,0}},left{{.12f,.14f,-.1f,.97f},{-.19f,1.41f,-.39f}};
 XrQuaternionf_Normalize(&head.orientation);XrQuaternionf_Normalize(&left.orientation);
 XrPosef recentered{{0,.075f,0,.997f},{.025f,1.64f,.045f}};
 XrQuaternionf_Normalize(&recentered.orientation);
 const std::array<XrPosef,2> grips{{
  {{.10f,-.135f,.23f,.958f},{.11f,1.43f,-.38f}},
  {{-.15f,.22f,-.29f,.92f},{.16f,1.47f,-.44f}},
 }};
 const XrVector3f unit{1,1,1};
 XrMatrix4x4f projection,headMatrix;
 XrMatrix4x4f_CreateTranslationRotationScale(&headMatrix,&head.position,&head.orientation,&unit);
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-1.f,1.f,.85f,-.85f},.04f,10.f);
 struct Anchor {XrVector3f wrist,root,forward,muzzle;};
 auto distance=[](XrVector3f a,XrVector3f b){return std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z);};
 for(unsigned sample=0;sample<grips.size();++sample){
  auto right=grips[sample];XrQuaternionf_Normalize(&right.orientation);
  XrPosef aim=right;XrQuaternionf delta{-.205f,.042f,0,.978f};
  XrQuaternionf_Normalize(&delta);XrQuaternionf_Multiply(&aim.orientation,&right.orientation,&delta);
  aim.position.y+=.025f;aim.position.z-=.045f;
  int64_t predictedTime=1'000'000'000;
  auto track=[&](const XrPosef* off,float squeeze){
   const auto rig=held.rigWorldAt(recentered);
   XrPosef offAim{};
   if(off){
    offAim=*off;
    XrQuaternionf_Multiply(&offAim.orientation,&off->orientation,&delta);
    offAim.position.y+=.025f;offAim.position.z-=.045f;
   }
   return held.track(head,right,aim,off,squeeze,weapon,inventory.armed(),{},predictedTime,
                     nullptr,off?&offAim:nullptr,&rig);
  };
  auto solve=[&](float elapsed,WeaponFrame event={}){
   predictedTime+=std::max<int64_t>(1,static_cast<int64_t>(elapsed*1e9f));
   held.update(elapsed,weapon,event);
   if(!track(&left,0))throw std::runtime_error("Tracked pose solve failed for "+def.name+
                                                " at displayTime="+std::to_string(predictedTime));
   return Anchor{held.jointPosition(33),held.jointPosition(54),held.forward(def),held.muzzleOffset(def)};
  };
  held.reset();solve(0);const auto deploy=solve(.09f);solve(10.f);
  for(int tick=0;tick<95;++tick)solve(1.f/72);
  const auto ready=solve(0);
  auto anchorError=[&](const Anchor& actual){
   return std::max({distance(ready.wrist,actual.wrist),distance(ready.root,actual.root),
                    distance(ready.forward,actual.forward),distance(ready.muzzle,actual.muzzle)});
  };
  auto checkAnchor=[&](const Anchor& actual,const char* stage){
   const float error=anchorError(actual);
   if(error>.001f)throw std::runtime_error(def.name+" "+stage+" grip anchor drift "+std::to_string(error));
   return error;
  };
  const float deployError=anchorError(deploy); // The PC binding settles after a cold draw.
  XrMatrix4x4f rightEye{},rightWorld;
  XrMatrix4x4f_CreateTranslationRotationScale(&rightWorld,&right.position,&right.orientation,&unit);
  std::vector<unsigned char> readyItem;
  auto render=[&](const XrMatrix4x4f& vp,bool arms,bool item){
   glViewport(0,0,width,height);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   held.draw(vp,right,kit,gear,arms,item);
   std::vector<unsigned char> data(width*height*4);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
   if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Tracked item readback failed for "+def.name);
   return data;
  };
  for(unsigned eye=0;eye<2;++eye){
   XrMatrix4x4f offset,eyeWorld,view,vp;
   XrMatrix4x4f_CreateTranslation(&offset,eye?.032f:-.032f,0,0);
   XrMatrix4x4f_Multiply(&eyeWorld,&headMatrix,&offset);
   XrMatrix4x4f_InvertRigidBody(&view,&eyeWorld);XrMatrix4x4f_Multiply(&vp,&projection,&view);
   XrVector4f palm{right.position.x,right.position.y,right.position.z,1},clip;
   XrMatrix4x4f_TransformVector4f(&clip,&vp,&palm);
   const float cx=width*.5f*(1+clip.x/clip.w),cy=height*.5f*(1+clip.y/clip.w);
   // A palm and its grasping fingers can span ten centimetres in either axis.
   const float rx=width*.5f*projection.m[0]*.10f/clip.w,ry=height*.5f*projection.m[5]*.10f/clip.w;
   auto hands=render(vp,true,false),item=render(vp,false,true),both=render(vp,true,true);
   unsigned overlap=0,visible=0;std::array<bool,256> tones{};
   for(int y=0;y<height;++y)for(int x=0;x<width;++x){
    size_t p=4*(size_t(y)*width+x);
    const auto light=std::max({item[p],item[p+1],item[p+2]});
    if(light<=8)continue;
    ++visible;tones[light]=true;
    if(std::abs(x-cx)<=rx&&std::abs(y-cy)<=ry&&std::max({hands[p],hands[p+1],hands[p+2]})>8)++overlap;
   }
   if(visible<22||std::count(tones.begin(),tones.end(),true)<6||overlap<3)
    throw std::runtime_error(def.name+" tracked grip sample="+std::to_string(sample)+" eye="+std::to_string(eye)+
                             " itemPixels="+std::to_string(visible)+" palmOverlap="+std::to_string(overlap));
   evidence<<def.name<<'\t'<<sample<<'\t'<<eye<<'\t'<<visible<<'\t'<<overlap<<'\t'<<deployError<<'\n';
   if(sample==0&&eye==1){
    rightEye=vp;readyItem=item;
    gallery.write(reinterpret_cast<const char*>(&def.model),4);
    gallery.write(reinterpret_cast<const char*>(both.data()),both.size());
   }
  }
  WeaponFrame action{};action.shot=true;solve(0,action);checkAnchor(solve(.08f),"use");
  if(held.hasReload(def.model)){
   solve(10.f);const auto magReady=held.jointPosition(55);
   action={};action.reloadStarted=true;solve(0,action);checkAnchor(solve(.15f),"reload");
   // PC reload profiles assign joint 55 to these removable magazines.
   const bool magazine=def.name=="usrif_m16a2"||def.name=="usrif_m4"||def.name=="uspis_92fs"||
                       def.name=="uspis_92fs_silencer"||def.name=="usrif_mp5_a3";
   if(sample==0 && magazine){
    float travel=0;unsigned changed=0,visible=0;
    for(int key=0;key<10;++key){
     checkAnchor(solve(.18f),"magazine travel");
     auto mag=held.jointPosition(55);
     travel=std::max(travel,distance(magReady,mag));
     if(distance(magReady,mag)<.04f)continue;
     XrVector3f magWorld;XrMatrix4x4f_TransformVector3f(&magWorld,&rightWorld,&mag);
     XrVector4f at{magWorld.x,magWorld.y,magWorld.z,1},clip;XrMatrix4x4f_TransformVector4f(&clip,&rightEye,&at);
     if(clip.w<.04f)continue;
     auto frame=render(rightEye,false,true);
     const int cx=int(width*.5f*(1+clip.x/clip.w)),cy=int(height*.5f*(1+clip.y/clip.w));
     const int rx=int(width*.5f*projection.m[0]*.10f/clip.w),ry=int(height*.5f*projection.m[5]*.10f/clip.w);
     unsigned localChanged=0,localVisible=0;
     for(int y=std::max(cy-ry,0);y<std::min(cy+ry,height);++y)for(int x=std::max(cx-rx,0);x<std::min(cx+rx,width);++x){
      const size_t i=4*(size_t(y)*width+x);
      if(std::max({frame[i],frame[i+1],frame[i+2]})>8){
       ++localVisible;
       if(std::max({std::abs(frame[i]-readyItem[i]),std::abs(frame[i+1]-readyItem[i+1]),
                    std::abs(frame[i+2]-readyItem[i+2])})>6)++localChanged;
      }
     }
     if(localChanged>changed){changed=localChanged;visible=localVisible;}
    }
    if(travel<.04f||changed<5)throw std::runtime_error(def.name+" magazine animation missing from tracked item"+
       " travel="+std::to_string(travel)+" pixels="+std::to_string(changed));
    std::cout<<"TRACKED MAGAZINE PASS "<<def.name<<" joint=55 travel="<<travel<<" changed="<<changed<<" visible="<<visible<<'\n';
   }
  }
  if(sample==0&&(def.name=="usrif_m16a2"||def.name=="usrif_m4")){
   solve(10.f);held.update(0,weapon,{});
   ++predictedTime;if(!track(nullptr,0))throw std::runtime_error("Missing rifle grip pose");
   auto point=held.jointPosition(7);XrPosef off=left;
   XrMatrix4x4f_TransformVector3f(&off.position,&rightWorld,&point);
   auto supported=[&](){
    held.update(.01f,weapon,{});predictedTime+=10'000'000;
    if(!track(&off,.9f)||!held.supporting())
     throw std::runtime_error("Missing foregrip on rotated "+def.name);
   };
   supported();auto barrel=held.forward(def),wrist=held.jointPosition(33),contact=held.jointPosition(7);
   auto previous=render(rightEye,true,true);
   off.position.x-=.06f;supported();
   if(distance(wrist,held.jointPosition(33))>.001f||distance(barrel,held.forward(def))<.005f||
      distance(contact,held.jointPosition(7))<.005f||previous==render(rightEye,true,true))
    throw std::runtime_error("Rotated rifle did not pivot around its grasp: "+def.name);
   std::cout<<"TRACKED FOREGRIP PASS "<<def.name<<" right wrist anchored, barrel and left wrist followed\n";
  }
 }
}
