// Compare the eye raster with the original Particles.fx vertex equations and
// the D3D renderer's four signed UV corners. The atlas has a different colour
// at every sample, so a rotated quad or a wrong animation cell changes pixels.
static void checkBillboardShader(){
 constexpr int side=128,texSide=64;
 std::array<unsigned char,texSide*texSide*4> atlas{};
 for(int y=0;y<texSide;++y)for(int x=0;x<texSide;++x){
  const size_t p=4*(y*texSide+x);
  atlas[p]=32+x*3;atlas[p+1]=16+y*3;atlas[p+2]=127;atlas[p+3]=255;
 }
 GLuint texture;
 glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,texSide,texSide,0,GL_RGBA,GL_UNSIGNED_BYTE,atlas.data());
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 MapParticles renderer;
 renderer.initialize({}, {}, {});
 questmap::Emitter e;
 e.texture=texture;e.frames=8;e.columns=4;
 const MapEnvironment fog{};
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.65f,.65f,.65f,-.65f},.05f,100.f);
 glViewport(0,0,side,side);
 unsigned compared=0,failed=0,worst=0;
 questmap::StationaryPlane slope;
 constexpr float diagonal=.7071067811865475f;
 slope.basis={obf2::Vec3f{1,0,0},obf2::Vec3f{0,diagonal,-diagonal},obf2::Vec3f{0,diagonal,diagonal}};
 for(bool planar:{false,true})for(float angle:{0.f,.37f,1.5707963f,-.95f})for(float stereo:{-.032f,.032f}){
  XrPosef eye{{0,0,0,1},{stereo,0,0}};
  XrMatrix4x4f view,vp;
  XrMatrix4x4f_CreateTranslation(&view,-stereo,0,0);
  XrMatrix4x4f_Multiply(&vp,&projection,&view);
  constexpr float depth=2.f,extent=.8f;
  const int frame=5;
  std::vector<MapParticles::Sprite> sprites{{{0,0,-depth},{1,1,1},extent,angle,1,depth*depth,frame,&e}};
  if(planar)sprites.front().plane=&slope;
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  renderer.renderSprites(sprites,vp,eye,fog);
  std::array<unsigned char,side*side*4> image;
  glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
  for(int y=1;y<side;y+=3)for(int x=1;x<side;x+=3){
   const double rayX=(2.*(x+.5)/side-1)/projection.m[0],rayY=(2.*(y+.5)/side-1)/projection.m[5];
   // In render space the sloped test surface is y + z = -depth.
   const double distance=planar?depth/(1-rayY):depth;
   const double u=(rayX*distance+stereo)/extent;
   const double v=rayY*distance/(extent*(planar?diagonal:1.f));
   const double edge=std::max(std::abs(u),std::abs(v));
   if(std::abs(edge-1)<.007)continue;
   std::array<int,3> expected{};
   if(edge<1){
    // D3D SHORT2 encodes the negative corner as -32768, positive as +32767.
    const double uu=(u+1)*.5*(1+32768./32767.)-32768./32767.;
    const double vv=(v+1)*.5*(1+32768./32767.)-32768./32767.;
    const double projectedU=((1+(uu*std::cos(angle)-vv*std::sin(angle))/std::sqrt(2.))*.5 + frame%4)*texSide/4.;
    const double projectedV=((1-(uu*std::sin(angle)+vv*std::cos(angle))/std::sqrt(2.))*.5 + frame/4)*texSide/2.;
    if(std::abs(projectedU-std::round(projectedU))<.008 ||
       std::abs(projectedV-std::round(projectedV))<.008)continue;
    const size_t p=4*(int(projectedV)*texSide+int(projectedU));
    expected={atlas[p],atlas[p+1],atlas[p+2]};
   }
   const size_t p=4*(y*side+x);
   for(int c=0;c<3;++c){
    ++compared;
    const unsigned error=std::abs(int(image[p+c])-expected[c]);
    worst=std::max(worst,error);
    if(error>2)++failed;
   }
  }
 }
 renderer.destroy();glDeleteTextures(1,&texture);
 std::cout<<"BILLBOARD AND PLANAR shader samples="<<compared<<" failed="<<failed<<" maxChannelError="<<worst<<'\n';
 if(failed || !compared || glGetError()!=GL_NO_ERROR)throw std::runtime_error("Stock billboard shader raster differs");
}
// Draw the genuine FuShe scene into the ordinary sRGB eye framebuffer. Coordinates are
// native level-space observation positions near StaticObjects.con's dam and chimney.
static void checkFuSheEnvironment(const char* directory,const char* prefix){
 checkBillboardShader();
 Scene scene;
 scene.load(std::string(directory)+"/fushe_pass.bfq");
 struct View {const char* name; XrVector3f camera; float tilt,yaw=0;};
 const View views[]={
  {"range-150",{4.671f,277.971f,354.409f},-1.5707963f},
  {"range-178",{4.671f,305.971f,354.409f},-1.5707963f},
  {"range-258",{4.671f,385.971f,354.409f},-1.5707963f},
  {"range-285",{4.671f,412.971f,354.409f},-1.5707963f},
  {"range-350",{4.671f,477.971f,354.409f},-1.5707963f},
  {"range-382",{4.671f,509.971f,354.409f},-1.5707963f},
  {"dam",{5.0f,120.f,325.f},0.f},
  {"upper",{4.671f,128.f,342.f},0.f},
  {"impact",{5.398f,118.f,331.f},-.16f},
  {"chimney",{137.843f,122.f,182.f},0.f},
  {"chimney1-mouth",{137.843f,120.705f,192.29f},0.f},
  {"chimney2-mouth",{-146.352f,101.886f,5.467f},0.f},
  {"roadside-smoke",{666.714f,104.473f,777.318f},0.f,3.14159265f},
  {"upper1-downstream",{4.67100f,126.97100f,346.40900f},-.22f,6.2831853f},
  {"upper2-downstream",{-190.11606f,84.34800f,153.90780f},-.22f,1.0943214f},
  {"upper3-downstream",{-187.11306f,84.34800f,159.72180f},-.22f,1.0943214f},
  {"upper4-downstream",{-537.69462f,96.79200f,102.85275f},-.22f,2.3876104f},
  {"upper5-downstream",{-542.74162f,96.79200f,107.58675f},-.22f,2.3876104f},
  {"impact1-overhead",{5.398f,134.851f,345.040f},-1.5707963f},
  {"impact2-overhead",{-186.510f,86.134f,161.038f},-1.5707963f},
  {"impact3-overhead",{-188.126f,86.134f,153.396f},-1.5707963f},
  {"impact4-overhead",{-538.262f,108.822f,100.923f},-1.5707963f},
  {"impact5-overhead",{-543.309f,108.822f,105.657f},-1.5707963f}
 };
 constexpr int side=256;
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.67f,.67f,.67f,-.67f},.05f,scene.environment.viewDistance);
 glViewport(0,0,side,side);
 glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);
 std::vector<unsigned char> reference(side*side*4),image(reference.size());
 for(const View& v:views){
  for(int quality:{1,2,3}){
   VideoOptions video;
   video.effects=quality;
   scene.map->options(video);
   for(int eye:{0,1}){
    const XrVector3f at{v.camera.x-scene.spawn[0]+(eye?.032f:-.032f),v.camera.y-scene.spawn[1],scene.spawn[2]-v.camera.z},one{1,1,1};
    const auto sy=std::sin(v.yaw*.5f),cy=std::cos(v.yaw*.5f),sp=std::sin(v.tilt*.5f),cp=std::cos(v.tilt*.5f);
    const XrQuaternionf rotation{cy*sp,sy*cp,-sy*sp,cy*cp};
    XrMatrix4x4f model,view,vp;
    XrMatrix4x4f_CreateTranslationRotationScale(&model,&at,&rotation,&one);
    XrMatrix4x4f_InvertRigidBody(&view,&model);
    XrMatrix4x4f_Multiply(&vp,&projection,&view);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    scene.drawMap(vp,at);
    scene.map->drawGrowth(vp,at,scene.environment);
    glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,reference.data());
    const unsigned sprites=scene.map->drawEffects(vp,{rotation,at},4.375f,scene.environment);
    glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
    unsigned changed=0;
    for(size_t i=0;i<image.size();i+=4)
     if(std::memcmp(&reference[i],&image[i],3))++changed;
    std::cout<<"FUSHE "<<v.name<<" quality="<<quality<<" eye="<<eye<<" sprites="<<sprites<<" changedPixels="<<changed<<" triangles="<<scene.drawnTriangles<<'\n';
    const bool rangeView=std::string_view(v.name).starts_with("range-");
    if(glGetError()!=GL_NO_ERROR || !scene.drawnTriangles || (!rangeView && (!sprites || !changed)))
     throw std::runtime_error(std::string("FuShe particle scene: ")+v.name);
    if(quality==3 || rangeView){
     const auto detail=rangeView?"-q"+std::to_string(quality):"";
     std::ofstream file(std::string(prefix)+"-"+v.name+detail+"-"+std::to_string(eye)+".rgba",std::ios::binary);
     file.write(reinterpret_cast<const char*>(image.data()),image.size());
     if(!file)throw std::runtime_error("FuShe eye image write");
    }
   }
  }
 }
 scene.destroy();
}
