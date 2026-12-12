// Numeric fixtures derive from the PC radial sampler and 10 ms free-sprite update.
static void checkRadialMath(){
 using obf2::Vec3f;
 auto almostEqual=[](Vec3f a,Vec3f b){return obf2::length(a-b)<.0001f;};
 auto require=[](bool value){if(!value)throw std::runtime_error("Original radial sampler, wind or drag differs");};
 questmap::RadialEmitter ring;
 ring.mode=questmap::RadialEmitter::Mode::Radial;
 ring.angle=90;
 const std::array<float,3> values{.25f,.5f,.75f};
 const auto spark=ring.sample({}, {0,1,0},.5f,values);
 require(almostEqual(spark.offset,{.25f,.5f,0})&&almostEqual(spark.direction,{0,1,0}));
 ring.mode=questmap::RadialEmitter::Mode::RadialDirection;
 ring.angle=0;ring.randomAngle=360;
 const auto smoke=ring.sample({0,0,.2f},{0,0,1},.5625f,{1,1,.25f});
 require(almostEqual(smoke.offset,{.70710678f,.70710678f,.25f})&&almostEqual(smoke.direction,{.70710678f,.70710678f,0}));
 const auto vertical=ring.sample({0,1,0},{},.5f,values);
 require(almostEqual(vertical.offset,{0,.5f,.75f})&&almostEqual(vertical.direction,{0,0,1}));
 questmap::SpriteAxisRange reversed{1,0,true,true};
 require(std::abs(reversed.sample(.25f,true)+.75f)<.00001f);
 questmap::SpriteMotion still{{},{75,0,0}},wind=still,noDrag=still;
 still.step({},0,.6f,-8);
 wind.step({50,0,0},0,.6f,-8);
 noDrag.step({50,0,0},1,0,-8);
 require(almostEqual(still.position,{.58125f,-.0004f,0})&&almostEqual(still.velocity,{41.25f,-.08f,0}));
 require(almostEqual(wind.position,still.position)&&almostEqual(noDrag.velocity,{75,-.08f,0}));
 questmap::SpriteMotion responding{{},{75,0,0}};
 responding.step({50,0,0},1,.6f,-8);
 require(almostEqual(responding.velocity,{71.25f,-.08f,0})&&almostEqual(responding.position,{.73125f,-.0004f,0}));
}
static void renderRadialWindows(WeaponVisual& fx){
 checkRadialMath();
 constexpr int size=512;
 glViewport(0,0,size,size);
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.65f,.65f,.65f,-.65f},.05f,100.f);
 struct Sample{unsigned population=0,pixels=0;std::uint64_t hash=14695981039346656037ull;};
 auto capture=[&](float x,int quality){
  XrPosef eye{{0,0,0,1},{x,0,0}};
  XrMatrix4x4f view,vp;XrMatrix4x4f_CreateTranslation(&view,-x,0,0);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  Sample sample;sample.population=fx.drawCountermeasureSprites(vp,eye,{},quality);
  std::vector<unsigned char> buffer(size*size*4);glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,buffer.data());
  for(size_t i=0;i<buffer.size();i+=4){
   if(buffer[i]||buffer[i+1]||buffer[i+2])++sample.pixels;
   for(int c=0;c<3;++c){sample.hash^=buffer[i+c];sample.hash*=1099511628211ull;}
  }
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Radial GLES readback");
  return sample;
 };
 for(const char* bundle:{"e_flare_decoy","e_SmokeGrenade"}){
  fx.clearCountermeasureSprites();
  for(int ms=0;ms<=1200;ms+=10){
   VehicleCountermeasurePose pose{1,bundle,obf2::translation({0,0,-4.f}),ms*.001f};
   fx.updateCountermeasureSprites({pose},std::int64_t(ms)*1000000,3);
   if(ms!=90&&ms!=180&&ms!=490&&ms!=560&&ms!=760&&ms!=1200)continue;
   for(int quality=1;quality<=3;++quality){
    const auto left=capture(-.032f,quality),right=capture(.032f,quality);
    if(left.population!=right.population||left.hash!=capture(-.032f,quality).hash)
     throw std::runtime_error("Drawing the second eye advanced radial simulation");
    std::cout<<"RADIAL "<<bundle<<" "<<ms<<" "<<quality<<" "<<left.population<<" "<<left.pixels
             <<" "<<right.pixels<<" "<<left.hash<<" "<<right.hash<<"\n";
   }
  }
 }
}
