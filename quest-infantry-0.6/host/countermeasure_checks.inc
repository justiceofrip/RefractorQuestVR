// Exercise the same live-projectile list a local round publishes once per simulation tick.
// Eye rendering can read the list repeatedly without advancing emitter time or randomness.
static void checkVehicleCountermeasureEffects(WeaponVisual& effects){
 constexpr int size=256;
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.66f,.66f,.66f,-.66f},.05f,100.f);
 glViewport(0,0,size,size);
 struct Frame {unsigned sprites=0;std::vector<unsigned char> pixels;int changed=0;double column=0;};
 auto capture=[&](int quality,float eyeOffset){
  XrPosef eye{{0,0,0,1},{eyeOffset,0,0}};
  XrMatrix4x4f view,vp;XrMatrix4x4f_CreateTranslation(&view,-eyeOffset,0,0);
  XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  Frame frame;frame.sprites=effects.drawCountermeasureSprites(vp,eye,{},quality);
  frame.pixels.resize(size*size*4);
  glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,frame.pixels.data());
  for(int y=0;y<size;++y)for(int x=0;x<size;++x){
   const auto* p=frame.pixels.data()+4*(size*y+x);
   if(p[0]+p[1]+p[2]>6){++frame.changed;frame.column+=x;}
  }
  if(frame.changed)frame.column/=frame.changed;
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Vehicle effect GLES error");
  return frame;
 };
 auto check=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
 auto publish=[&](int ms,const std::vector<VehicleCountermeasurePose>& poses){
  effects.updateCountermeasureSprites(poses,std::int64_t(ms)*1000000,3);
 };
 auto pose=[](std::uint64_t serial,const char* bundle,float x,int age){
  return VehicleCountermeasurePose{serial,bundle,obf2::translation({x,0,-4}),float(age)*.001f};
 };
 effects.clearCountermeasureSprites();
 for(int ms=0;ms<=200;ms+=20)publish(ms,{pose(1,"e_flare_decoy",-.9f,ms)});
 const auto before=capture(3,-.032f);
 check(before.sprites>0&&before.changed>0,"Original flare start failed to draw");
 publish(220,{pose(1,"e_flare_decoy",.9f,220)});
 const auto moved=capture(3,-.032f);
 check(moved.column>before.column+48,"Local flare failed to follow its projectile");
 const auto secondEye=capture(3,.032f);
 check(secondEye.sprites==moved.sprites&&secondEye.pixels!=moved.pixels&&secondEye.changed>0,"Flare stereo projection or population");
 check(moved.pixels==capture(3,-.032f).pixels,"Second eye advanced the flare emitter");
 const auto same=pose(1,"e_flare_decoy",.9f,220);
 publish(220,{same,same});
 check(moved.pixels==capture(3,-.032f).pixels,"Duplicate serial or repeated simulation tick changed the flare");
 const auto low=capture(1,-.032f);
 check(low.sprites<moved.sprites,"Native medium glow ignored its effects quality");
 for(int ms=240;ms<=1500;ms+=20)publish(ms,{pose(1,"e_flare_decoy",.9f-1.8f*(ms-240)/1260,ms)});
 const auto trail=capture(3,-.032f);
 publish(1510,{});
 const auto detached=capture(3,-.032f);
 check(detached.sprites>0&&detached.sprites<trail.sprites&&detached.changed>0,"Flare trail did not detach from disappearing local lights");
 publish(4050,{});
 check(capture(3,-.032f).sprites==0,"Flare trail did not expire");
 effects.clearCountermeasureSprites();
 for(int ms=0;ms<=250;ms+=25)publish(ms,{pose(2,"e_SmokeGrenade",0,ms)});
 const auto firstCloud=capture(2,-.032f);
 check(firstCloud.sprites>0&&firstCloud.changed>0&&capture(1,-.032f).sprites==0,"Original smoke layer delay or quality");
 for(int ms=275;ms<=750;ms+=25)publish(ms,{pose(2,"e_SmokeGrenade",0,ms)});
 const auto lowCloud=capture(1,.032f);
 check(lowCloud.sprites>0&&lowCloud.changed>0,"Original delayed smoke did not draw");
 publish(4000,{});
 const auto lasting=capture(1,.032f);
 check(lasting.sprites>0&&lasting.changed>0,"Armoured vehicle smoke lost the detached cloud");
 publish(11000,{});
 check(capture(3,.032f).sprites==0,"Armoured vehicle smoke exceeded its original particle lifetime");
 effects.clearCountermeasureSprites();
 std::cout<<"COUNTERMEASURES PASS flare sprites "<<moved.sprites<<" stereo pixels "<<moved.changed<<"/"<<secondEye.changed
          <<" detached smoke "<<detached.sprites<<"/"<<detached.changed<<" early/late ground smoke pixels "
          <<firstCloud.changed<<"/"<<lowCloud.changed<<"/"<<lasting.changed<<" expiry 0\n";
}
