// Render the same stationary view before and after changing the live setting.
// The fallback branch of the PCVR atmosphere table chooses its tint from the
// map's sRGB fog luminance when time of day is left at Map default.
static void checkWeatherPreview(const std::filesystem::path& data,const std::filesystem::path& output){
 constexpr int side=256;
 using EyePair=std::array<std::vector<unsigned char>,2>;
 const auto check=[](bool pass,const char* why){if(!pass)throw std::runtime_error(why);};
 std::vector<std::string> stems;
 const std::string suffix="-visible-templates.txt";
 for(const auto& file:std::filesystem::directory_iterator(data)){
  auto name=file.path().filename().string();
  if(name.ends_with(suffix))stems.push_back(name.substr(0,name.size()-suffix.size()));
 }
 std::sort(stems.begin(),stems.end());check(!stems.empty(),"No scenes for weather replay");
 for(const auto& stem:stems){
  Scene scene;scene.load((data/(stem+".bfq")).string());const auto original=scene.environment;
  const auto originalSrgb=original.storedFog();
  const bool dark=(.2126f*originalSrgb.color[0]+.7152f*originalSrgb.color[1]+.0722f*originalSrgb.color[2])*255.f<60.f;
  scene.environment.viewDistance*=.85f;const float userDistance=scene.environment.viewDistance;
  if(stem=="karkand"){
   const auto probe=scene.map->growthProbe();
   const XrVector3f eye{probe.x-scene.spawn[0],probe.y+12.f-scene.spawn[1],scene.spawn[2]-probe.z},one{1,1,1};
   XrQuaternionf tilt{-.70710678f,0,0,.70710678f};
   XrMatrix4x4f model,view,projection,vp;
   XrMatrix4x4f_CreateTranslationRotationScale(&model,&eye,&tilt,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
   XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.72f,.72f,.72f,-.72f},.05f,userDistance);
   XrMatrix4x4f_Multiply(&vp,&projection,&view);
   // Under the original Undergrowth.fx full-fog state, covered grass fragments
   // inherit the fog colour, while transparent blades retain the clear colour.
   MapEnvironment opaqueFog=original;opaqueFog.range[0]=0;opaqueFog.range[1]=.06f;
   opaqueFog.color[0]=0;opaqueFog.color[1]=1;opaqueFog.color[2]=0;
   glViewport(0,0,side,side);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   check(scene.map->drawGrowth(vp,eye,opaqueFog)>0,"No native grass instances");
   std::vector<unsigned char> blades(side*side*4);glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,blades.data());
   unsigned covered=0,unexpected=0;
   for(size_t i=0;i<blades.size();i+=4){
    if(blades[i+1]==255&&blades[i]==0&&blades[i+2]==0)++covered;
    else if(blades[i]||blades[i+1]||blades[i+2])++unexpected;
   }
   std::cout<<"WEATHER UNDERGROWTH pixels="<<covered<<" wrongTint="<<unexpected<<'\n';
   check(covered>100&&!unexpected,"Native grass did not receive the fog tint");
  }
  XrPosef pose{{0,0,0,1},{0,scene.ground(0,0)+8,0}};
  if(stem=="fushe_pass")pose.position={4.671f-scene.spawn[0],128.f-scene.spawn[1],scene.spawn[2]-342.f};
  if(stem=="sharqi"){
   const float a=79.262f*.00872664626f,b=-33.298f*.00872664626f;
   pose={{std::cos(a)*std::sin(b),std::sin(a)*std::cos(b),-std::sin(a)*std::sin(b),std::cos(a)*std::cos(b)},
         {-107.327f-scene.spawn[0],134.30f-scene.spawn[1],scene.spawn[2]+127.616f}};
  }
  const auto capture=[&](){
   EyePair result;
   for(int eye=0;eye<2;++eye){
    auto eyePose=pose;XrMatrix4x4f poseMatrix,view,projection,vp;
    XrVector3f one{1,1,1};
    XrMatrix4x4f_CreateTranslationRotationScale(&poseMatrix,&pose.position,&pose.orientation,&one);
    const float x=eye?.032f:-.032f;
    eyePose.position.x+=x*poseMatrix.m[0];eyePose.position.y+=x*poseMatrix.m[1];eyePose.position.z+=x*poseMatrix.m[2];
    XrMatrix4x4f_CreateTranslationRotationScale(&poseMatrix,&eyePose.position,&pose.orientation,&one);
    XrMatrix4x4f_InvertRigidBody(&view,&poseMatrix);
    XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.72f,.72f,.72f,-.72f},.05f,userDistance);
    XrMatrix4x4f_Multiply(&vp,&projection,&view);
    glViewport(0,0,side,side);glDepthMask(GL_TRUE);
    glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    scene.drawMap(vp,eyePose.position);scene.map->drawGrowth(vp,eyePose.position,scene.environment);
    scene.map->drawEffects(vp,eyePose,4.375f,scene.environment);
    auto& pixels=result[eye];pixels.resize(side*side*4);
    glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    check(scene.drawnTriangles>0&&glGetError()==GL_NO_ERROR,"Weather eye render failed");
   }
   return result;
  };
  const auto baseline=capture();
  EyePair previous=baseline,firstMist;
  for(int weather:{1,2,1,0}){
   check(scene.selectWeather(weather)&&!scene.selectWeather(weather),"Weather change or repeated selection failed");
   check(scene.environment.viewDistance==userDistance,"Weather changed draw distance");
   auto expected=original;
   if(weather){
    const std::array<int,3> rgb=weather==1
     ?(dark?std::array{18,23,32}:std::array{176,181,184})
     :(dark?std::array{30,25,24}:std::array{163,135,86});
    for(int c=0;c<3;++c)expected.color[c]=MapEnvironment::linear(rgb[c]/255.f);
    if(original.range[0]>=0){expected.range[0]=0;expected.range[1]=std::min(original.range[1],weather==1?120.f:75.f);}
   }
   for(int c=0;c<3;++c)check(scene.environment.color[c]==expected.color[c],"Weather differs from r194 fog tint");
   for(int c=0;c<4;++c)check(scene.environment.range[c]==expected.range[c],"Weather differs from r194 fog distance");
   auto actual=capture();
   for(int eye=0;eye<2;++eye){
    unsigned differences=0;for(size_t i=0;i<actual[eye].size();i+=4)
     if(std::memcmp(&actual[eye][i],&previous[eye][i],3))++differences;
    check(differences>0,"Weather toggle made no visible difference");
    if(!weather)check(actual[eye]==baseline[eye],"Map default did not restore the original pixels");
    if(weather==1&&!firstMist[eye].empty())check(actual[eye]==firstMist[eye],"Cycling back to mist changed its result");
    std::cout<<"WEATHER "<<stem<<" preset="<<weather<<" eye="<<eye<<" changedPixels="<<differences<<'\n';
    if(stem=="sharqi"){
     std::ofstream file(output.string()+"-"+std::to_string(weather)+"-"+std::to_string(eye)+".rgba",std::ios::binary);
     file.write(reinterpret_cast<const char*>(actual[eye].data()),actual[eye].size());check(bool(file),"Writing weather eye");
    }
   }
   if(weather==1&&firstMist[0].empty())firstMist=actual;
   previous=std::move(actual);
  }
  scene.destroy();
 }
 std::cout<<"WEATHER PASS "<<stems.size()<<" maps, original fog, stereo cycling and byte-identical restore\n";
}
