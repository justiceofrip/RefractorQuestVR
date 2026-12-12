// Parked UH-60 samples from the installed BF2 1.5 engine control, propeller
// load and Rotor update routines. EXE SHA-256 starts 2f08d8fced27d851.
// Inputs use 500 powered ticks, 120 unpowered ticks, then re-entry at 30 Hz.
static void checkNativeUh60Trace(){
 struct Sample {int tick;float main,tail;bool mainBlur,tailBlur;};
 constexpr Sample samples[]={
  {4,-2.5f,140.f,false,true},{29,-77.5f,-44.9999847f,false,true},
  {159,13.3337669f,145.000015f,true,true},{499,-38.2515869f,5.0000153f,true,true},
  {500,-45.6682549f,11.9222374f,false,false},{590,-68.1710358f,-123.076607f,false,false},
  {619,-68.1710358f,-123.076607f,false,false},{624,14.3284492f,16.9233952f,true,true},
 };
 questmap::RotorModels main,tail;
 main.changeLodAt=.15f;main.tolerance=1.52587e-6f;main.solidSpeed=-.5f;main.blurSpeed=-.05f;
 main.engineRollLimit=150;main.engineRollAcceleration=10;main.engineTorque=250;main.engineDifferential=400;
 tail.changeLodAt=.2f;tail.tolerance=3.05175e-6f;tail.solidSpeed=.3f;tail.blurSpeed=.07f;
 tail.engineRollLimit=100;tail.engineRollAcceleration=2000;tail.engineTorque=40;tail.engineDifferential=35;
 AircraftRotor head,back;
 size_t sample=0;
 for(int tick=0;tick<=624;++tick){
  const bool powered=tick<500||tick>=620;
  head.step(main,powered);back.step(tail,powered);
  if(tick!=samples[sample].tick)continue;
  const auto& pc=samples[sample++];
  if(std::abs(head.frame.degrees-pc.main)>.001f||std::abs(back.frame.degrees-pc.tail)>.001f||
     head.frame.blurred!=pc.mainBlur||back.frame.blurred!=pc.tailBlur)
   throw std::runtime_error("Grounded rotor differs from PC at tick "+std::to_string(tick));
 }
}
static void checkUh60RotorMotion(Scene& scene,const Bf2World& world,unsigned& revision){
 checkNativeUh60Trace();
 const auto& assets=world.roundAssets();
 auto found=std::find_if(assets.begin(),assets.end(),[](const auto& asset){return asset.templateName=="usthe_uh60";});
 if(found==assets.end()||!found->driver||!found->driver->camera)throw std::runtime_error("Missing UH-60 pilot");
 RoundAsset hull=*found;
 hull.position={scene.spawn[0],scene.spawn[1]+1500,scene.spawn[2]};hull.rotation={};
 scene.map->syncRoundAssets({},++revision);
 scene.map->syncRoundAssets({hull},++revision,0);
 auto capture=[&](const obf2::Mat4& local){
  const auto basis=obf2::translation({0,1500,0})*local;
  XrMatrix4x4f camera,view,projection,vp;
  for(int col=0;col<4;++col)for(int row=0;row<4;++row)
   camera.m[4*col+row]=basis.m[4*col+row]*((row==2)!=(col==2)?-1.f:1.f);
  XrMatrix4x4f_InvertRigidBody(&view,&camera);
  XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.83f,.83f,.83f,-.83f},.05f,50);
  XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glViewport(0,0,256,256);glClearColor(.11f,.18f,.24f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  scene.drawMap(vp,{camera.m[12],camera.m[13],camera.m[14]});
  std::vector<uint8_t> pixels(256*256*4);glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  if(!scene.map->stats.rotorTriangles || glGetError()!=GL_NO_ERROR)throw std::runtime_error("Rotor draw missing");
  return pixels;
 };
 auto change=[](const auto& a,const auto& b){
  unsigned count=0;
  for(size_t i=0;i<a.size();i+=4)if(std::max({std::abs(int(a[i])-b[i]),std::abs(int(a[i+1])-b[i+1]),
                                               std::abs(int(a[i+2])-b[i+2])})>4)++count;
  return count;
 };
 const auto pilot=*hull.driver->camera*obf2::rotationYawPitchRoll(0,-42,0);
 const auto exterior=obf2::translation({0,7,14})*obf2::rotationYawPitchRoll(180,22,0);
 scene.map->setAnimationTime(0);
 const auto stopped=capture(pilot);
 scene.map->setAnimationTime(1);const unsigned cockpitChanged=change(stopped,capture(pilot));
 scene.map->syncRoundAssets({hull},revision);
 const auto afterExit=capture(exterior);
 scene.map->setAnimationTime(1.4f);const unsigned coastChanged=change(afterExit,capture(exterior));
 scene.map->setAnimationTime(4.1f);const auto parked=capture(exterior);
 scene.map->setAnimationTime(5);const unsigned parkedChanged=change(parked,capture(exterior));
 if(cockpitChanged<16||coastChanged<16||parkedChanged!=0)
  throw std::runtime_error("UH-60 rotor pixel mismatch: cockpit="+std::to_string(cockpitChanged)+
                          " exterior="+std::to_string(coastChanged)+" parked="+std::to_string(parkedChanged));
 std::cout<<"UH-60 ROTOR GLES PASS cockpitMovingPixels="<<cockpitChanged
          <<" exteriorCoastPixels="<<coastChanged<<" parkedChanged="<<parkedChanged<<"\n";
}
