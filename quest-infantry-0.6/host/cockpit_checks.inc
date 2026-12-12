static constexpr int cockpitSize=256;
struct CockpitFrame {std::vector<uint8_t> pixels;uint64_t triangles;};

static CockpitFrame drawCockpitEye(Scene& scene,const obf2::Mat4& relative,bool inWorld,
                                   const JetSurfacePoses* parts){
  XrMatrix4x4f eye,view,projection,vp;
  for(int col=0;col<4;++col)for(int row=0;row<4;++row)
   eye.m[4*col+row]=relative.m[4*col+row]*((row==2)!=(col==2)?-1.f:1.f);
  XrMatrix4x4f_InvertRigidBody(&view,&eye);
  XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.83f,.83f,.83f,-.83f},
                                    .05f,inWorld?scene.environment.viewDistance:55.f);
  XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glViewport(0,0,cockpitSize,cockpitSize);
  if(inWorld)glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);
  else glClearColor(.11f,.18f,.24f,1);
  glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  const XrVector3f eyePosition{eye.m[12],eye.m[13],eye.m[14]};
  scene.drawMap(vp,eyePosition,true,parts);
  if(inWorld){
   XrQuaternionf facing;XrMatrix4x4f_GetRotation(&facing,&eye);
   scene.map->drawGrowth(vp,eyePosition,scene.environment);
   scene.map->drawEffects(vp,{facing,eyePosition},1.f,scene.environment);
  }
  CockpitFrame frame{std::vector<uint8_t>(cockpitSize*cockpitSize*4),scene.map->stats.triangles-scene.map->stats.rotorTriangles};
  glReadPixels(0,0,cockpitSize,cockpitSize,GL_RGBA,GL_UNSIGNED_BYTE,frame.pixels.data());
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Cockpit eye readback failed");
  return frame;
}

static void writeCockpitStereo(const std::string& path,const std::array<CockpitFrame,2>& frames){
 std::ofstream stream(path,std::ios::binary);
 stream.exceptions(std::ios::failbit|std::ios::badbit);
 for(int row=0;row<cockpitSize;++row)for(const auto& frame:frames)
  stream.write(reinterpret_cast<const char*>(frame.pixels.data()+row*cockpitSize*4),cockpitSize*4);
}

// The original driver's Camera is in BF2 local space. Place two identical hulls
// above the map to isolate their pixels while exercising the production renderer.
static void checkOccupiedView(Scene& scene,const Bf2World& world,const char* name,
                              uint64_t nativeCockpitTriangles,unsigned& revision,const char* output){
 const auto& spawned=world.roundAssets();
 auto original=std::find_if(spawned.begin(),spawned.end(),[&](const auto& asset){
  return asset.templateName==name && asset.driver && asset.driver->camera;
 });
 if(original==spawned.end())throw std::runtime_error("Missing original camera for "+std::string(name));
 std::vector<RoundAsset> pair(2,*original);
 for(size_t i=0;i<pair.size();++i){
  pair[i].spawner=i;
  pair[i].position={scene.spawn[0]+i*150.f,scene.spawn[1]+1800.f,scene.spawn[2]};
  pair[i].rotation={0,0,0};
 }
 auto capture=[&](const RoundAsset& hull,float eyeOffset,bool inWorld=false,const JetSurfacePoses* parts=nullptr){
  // Use the deployed seat transform. The diagnostic sky view tilts toward
  // the instruments; at the original spawn the tracked head stays neutral.
  const auto relative=obf2::translation({-scene.spawn[0],-scene.spawn[1],-scene.spawn[2]})*
      hull.transform()*hull.driver->camera.value()*
      obf2::rotationYawPitchRoll(0,inWorld?0.f:16.f,0)*obf2::translation({eyeOffset,0,0});
  return drawCockpitEye(scene,relative,inWorld,parts);
 };
 const auto fail=[&](const char* message){throw std::runtime_error(std::string(name)+": "+message);};
 std::array<CockpitFrame,2> empty,exterior,seated;
 const std::array<float,2> offsets{-.032f,.032f};
 scene.map->syncRoundAssets({},++revision);
 for(size_t i=0;i<2;++i)empty[i]=capture(pair[1],offsets[i]);
 scene.map->syncRoundAssets(pair,++revision);
 for(size_t i=0;i<2;++i)exterior[i]=capture(pair[1],offsets[i]);
 const auto neighbour=capture(pair[0],offsets[0]);
 scene.map->syncRoundAssets(pair,revision,1);
 if(capture(pair[0],offsets[0]).pixels!=neighbour.pixels)fail("boarding changed another instance");
 unsigned minimumLit=cockpitSize*cockpitSize;
 uint64_t triangleCount=0;
 for(size_t i=0;i<2;++i){
  seated[i]=capture(pair[1],offsets[i]);
  triangleCount=seated[i].triangles-empty[i].triangles;
  // The aircraft counts are from the root mesh's authored cockpit LOD0 index
  // ranges. The Humvee driver explicitly uses the shared exterior group.
  if(nativeCockpitTriangles && triangleCount!=nativeCockpitTriangles)
   throw std::runtime_error(std::string(name)+" cockpit triangle count "+std::to_string(triangleCount)+
                            " expected "+std::to_string(nativeCockpitTriangles));
  if((seated[i].pixels==exterior[i].pixels)!=(nativeCockpitTriangles==0))
   fail("occupied pixels disagree with PC camera geometry selection");
  unsigned lit=0;
  std::array<bool,256> tones{};
  for(size_t p=0;p<seated[i].pixels.size();p+=4){
   const auto* a=&empty[i].pixels[p];const auto* b=&seated[i].pixels[p];
   if(std::max({std::abs(a[0]-b[0]),std::abs(a[1]-b[1]),std::abs(a[2]-b[2])})<=3)continue;
   auto value=std::max({b[0],b[1],b[2]});
   if(value>12){++lit;tones[value]=true;}
  }
  if(lit<140 || std::count(tones.begin(),tones.end(),true)<12)fail("missing or unlit interior");
  minimumLit=std::min(minimumLit,lit);
 }
 if(seated[0].pixels==seated[1].pixels)fail("seated eyes produced the same frame");
 if(original->driver->wheelPart>=0){
  const auto& rig=*original->driver;
  JetSurfacePoses wheelPose;
  std::array<unsigned,2> changed{};
  for(float degrees:{rig.minRotation.value(),rig.maxRotation.value()}){
   wheelPose[{pair[1].spawner,rig.wheelPart}]=rigidPartDelta(rig.wheel,rig.wheelRotation(degrees));
   for(size_t eye=0;eye<2;++eye){
    const auto turned=capture(pair[1],offsets[eye],false,&wheelPose);
    unsigned pixels=0;
    for(size_t p=0;p<turned.pixels.size();p+=4)
     if(!std::equal(turned.pixels.begin()+p,turned.pixels.begin()+p+3,seated[eye].pixels.begin()+p))++pixels;
    if(!pixels||turned.triangles!=seated[eye].triangles)fail("authored steering wheel did not turn in this eye");
    changed[eye]+=pixels;
   }
   if(capture(pair[0],offsets[0],false,&wheelPose).pixels!=neighbour.pixels)fail("wheel changed the adjacent Humvee");
  }
  std::cout<<"STEERING WHEEL GLES PASS "<<name<<" part="<<rig.wheelPart<<" changedPixels="<<changed[0]<<"/"<<changed[1]<<'\n';
 }
 // Move only the occupied hull beyond the isolated camera's far plane.
 // A changed pose must update its mesh, culling bounds and rotor mounts
 // without a seat change, respawn or structural revision.
 const auto parked=pair[1];
 pair[1].position.x+=112.f;
 pair[1].rotation={33.f,-8.f,12.f};
 scene.map->syncRoundAssets(pair,revision,1);
 for(size_t i=0;i<2;++i){
  if(capture(parked,offsets[i]).pixels!=empty[i].pixels)fail("vehicle mesh stayed at the old hull position");
  const auto moved=capture(pair[1],offsets[i]);
  if(moved.triangles<=empty[i].triangles||moved.pixels==empty[i].pixels)fail("moving hull lost its camera geometry");
 }
 pair[1]=parked;
 scene.map->syncRoundAssets(pair,revision,1);
 for(size_t i=0;i<2;++i)if(capture(pair[1],offsets[i]).pixels!=seated[i].pixels)
  fail("returning the vehicle to its original pose did not restore the cockpit");
 scene.map->syncRoundAssets(pair,revision);
 for(size_t i=0;i<2;++i)if(capture(pair[1],offsets[i]).pixels!=exterior[i].pixels)
  fail("dismount left the cockpit mesh visible");
 auto saveStereo=[&](const char* suffix,const std::array<CockpitFrame,2>& frames){
  writeCockpitStereo(std::string(output)+suffix+name,frames);
 };
 if(output)saveStereo(".cockpit-",seated);
 if(output && original->driver->aircraft){
  const auto index=static_cast<size_t>(original-spawned.begin());
  scene.map->syncRoundAssets({},++revision);
  const auto scenery=capture(*original,offsets[0],true);
  if(scenery.triangles<=empty[0].triangles)fail("native spawn view drew only sky");
  scene.map->syncRoundAssets(spawned,++revision);
  for(size_t i=0;i<2;++i)exterior[i]=capture(*original,offsets[i],true);
  scene.map->syncRoundAssets(spawned,revision,index);
  for(size_t i=0;i<2;++i){
   seated[i]=capture(*original,offsets[i],true);
   if(seated[i].pixels==exterior[i].pixels)fail("original spawn did not display occupied geometry");
   if(seated[i].triangles<=nativeCockpitTriangles)fail("original spawn scenery was not submitted");
  }
  if(seated[0].pixels==seated[1].pixels)fail("original spawn did not produce distinct stereo eyes");
  saveStereo(".cockpit-spawn-",seated);
  auto seat=original->transform()*original->driver->camera.value();
  auto seatPosition=obf2::transformPoint(seat,{}),forward=obf2::transformDirection(seat,{0,0,1});
  const auto degrees=180.f/3.14159265f;
  std::cout<<"COCKPIT SPAWN PASS "<<name<<" spawner="<<original->spawner
           <<" hull="<<original->position.x<<"/"<<original->position.y<<"/"<<original->position.z
           <<" camera="<<seatPosition.x<<"/"<<seatPosition.y<<"/"<<seatPosition.z
           <<" yawDeg="<<std::atan2(forward.x,forward.z)*degrees
           <<" pitchDownDeg="<<std::atan2(-forward.y,std::hypot(forward.x,forward.z))*degrees
           <<" leftEyeOffsetM="<<offsets[0]<<" rightEyeOffsetM="<<offsets[1]
           <<" staticTriangles="<<scenery.triangles
           <<" leftTriangles="<<seated[0].triangles<<" rightTriangles="<<seated[1].triangles
           <<" eyes=2\n";
 }
 std::cout<<"COCKPIT GLES PASS "<<name<<" triangles="<<triangleCount<<" minLit="<<minimumLit
          <<" eyes=2 otherInstance=unchanged dismount=restored motion=followed\n";
}

static void captureHelicopterFlight(Scene& scene,Bf2World& world,const char* output,std::string_view level){
 auto capture=[&](const char* phase){
  const int seat=world.occupiedSeat();
  if(seat!=0 && std::string_view(phase)!="hover")return;
  const auto occupied=world.occupiedVehicleIndex();
  scene.map->syncRoundAssets(world.roundAssets(),world.assetRevision(),occupied,&world.rotorFrames(),seat);
  const auto center=world.vehicleCamera();
  std::array<CockpitFrame,2> eyes;
  for(size_t eye=0;eye<eyes.size();++eye){
   const auto view=center*obf2::translation({eye?.032f:-.032f,0,0});
   eyes[eye]=drawCockpitEye(scene,view,true,&world.jetSurfacePoses());
  }
  if(!eyes[0].triangles || !eyes[1].triangles || eyes[0].pixels==eyes[1].pixels)
   throw std::runtime_error("Incomplete helicopter stereo flight view");
  if(seat==1 || seat==2){
   const auto& vehicle=world.roundAssets().at(occupied.value());
   const bool door=vehicle.templateName=="chthe_z8";
   if(door || (seat==1 && (vehicle.templateName=="ahe_ah1z" || vehicle.templateName=="ahe_havoc" || vehicle.templateName=="ahe_z10" || vehicle.templateName=="xpak2_tiger"))){
    // The original door cameras select group 1. The forward gunner cameras select group 0.
    for(size_t eye=0;eye<eyes.size();++eye){
     const auto view=center*obf2::translation({eye?.032f:-.032f,0,0});
     scene.map->syncRoundAssets(world.roundAssets(),world.assetRevision(),occupied,&world.rotorFrames(),0);
     const auto interior=drawCockpitEye(scene,view,true,&world.jetSurfacePoses());
     scene.map->syncRoundAssets(world.roundAssets(),world.assetRevision(),std::nullopt,&world.rotorFrames());
     const auto exterior=drawCockpitEye(scene,view,true,&world.jetSurfacePoses());
     const auto& native=door?exterior:interior;
     if(eyes[eye].pixels!=native.pixels || interior.pixels==exterior.pixels)
      throw std::runtime_error("Gunner eye differs from original camera geometry: "+vehicle.templateName);
     size_t changed=0;
     for(size_t i=0;i<interior.pixels.size();i+=4)
      if(!std::equal(interior.pixels.begin()+i,interior.pixels.begin()+i+3,exterior.pixels.begin()+i))++changed;
     if(door)std::printf("Z8 DOOR MESH F%d eye=%zu exteriorDifferingPixels=0 interiorDifferingPixels=%zu\n",seat+1,eye,changed);
     else std::printf("F2 MESH %s eye=%zu interiorDifferingPixels=0 exteriorDifferingPixels=%zu\n",
                 vehicle.templateName.c_str(),eye,changed);
    }
    scene.map->syncRoundAssets(world.roundAssets(),world.assetRevision(),occupied,&world.rotorFrames(),seat);
   }
  }
  const auto label=std::string(phase)+"-F"+std::to_string(seat+1);
  const auto& model=world.roundAssets().at(world.occupiedVehicleIndex().value()).templateName;
  const bool transport=level=="operation_clean_sweep";
  writeCockpitStereo(std::string(output)+"."+(transport?"uh60":model)+"-"+label,eyes);
  if(transport)std::cout<<"HELO STEREO PASS "<<label<<'\n';
  else if(level=="songhua_stalemate")std::cout<<"Z8 STEREO PASS "<<label<<'\n';
  else std::cout<<"ATTACK HELO STEREO PASS "<<model<<' '<<label<<'\n';
 };
 if(level=="zatar_wetlands" || level=="dalian_plant")world.runCapturedHelicopterChecks(true,capture);
 else if(level=="operationsmokescreen")world.runSmokeFlightChecks(true,capture);
 else if(level=="songhua_stalemate")world.runSonghuaFlightChecks(true,capture);
 else if(level=="daqing_oilfields" || level=="dragon_valley")world.runBaseHelicopterChecks(true,capture);
 else if(level=="operation_clean_sweep")world.runHelicopterFlightChecks(true,nullptr,nullptr,capture);
 else throw std::runtime_error("No original helicopter replay for this level");
}
