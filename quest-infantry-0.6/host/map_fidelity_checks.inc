// Shaders_client.zip Particles.fx/FXCommon.fx implement quality-specific lighting of sorted particles.
static void checkMapParticleLighting(){
 const std::array<unsigned char,4> white{255,255,255,255};
 const std::array<unsigned char,16> quadrants{255,255,255,0,255,255,255,64,255,255,255,128,255,255,255,255};
 GLuint textures[2];glGenTextures(2,textures);
 for(int index=0;index<2;++index){
  unsigned width=index+1;glBindTexture(GL_TEXTURE_2D,textures[index]);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,width,0,GL_RGBA,GL_UNSIGNED_BYTE,index?quadrants.data():white.data());
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 }
 constexpr int width=96;glViewport(0,0,width,width);
 XrMatrix4x4f proj;XrMatrix4x4f_CreateProjectionFov(&proj,GRAPHICS_OPENGL_ES,{-.65f,.65f,.65f,-.65f},.05f,20.f);
 questmap::ParticleSceneLighting scene{{.92f,.82f,.72f},{.15f,.23f,.38f},{10,0,20},4.f,15.f,1};
 auto verify=[&](obf2::Vec3f placed,float offset,float affection,int quality,bool additive,float expectedGround){
  questmap::Emitter e;e.position=placed;e.texture=0;e.additive=additive;
  MapParticles renderer;renderer.initialize({e},{textures[0]},{placed.x,placed.y,placed.z});
  renderer.setLighting(scene,{{affection,offset}},textures[1]);
  for(float dx:{-.032f,.032f}){
   XrPosef eye{{0,0,0,1},{dx,0,2}};XrMatrix4x4f view,vp;
   XrMatrix4x4f_CreateTranslation(&view,-dx,0,-2);XrMatrix4x4f_Multiply(&vp,&proj,&view);
   glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   if(renderer.draw(vp,eye,.25f,quality,MapEnvironment{})!=1)throw std::runtime_error("Particle lighting count");
   std::array<unsigned char,4> rgba;glReadPixels(width/2,width/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
   auto colour=scene.shadow*(1-expectedGround)+scene.sun*expectedGround;
   if(quality==1||additive)colour={1,1,1};else colour=obf2::Vec3f{1,1,1}*(1-affection)+colour*affection;
   std::array<float,3> expected{colour.x,colour.y,colour.z};
   for(int c=0;c<3;++c)if(std::abs(int(rgba[c])-255.f*expected[c])>2.f)
    throw std::runtime_error("Particle ground/sun lighting mismatch quality="+std::to_string(quality)+" channel="+std::to_string(c)+" read="+std::to_string(rgba[c])+" expected="+std::to_string(expected[c]));
  }
  renderer.destroy();
 };
 verify({9,15,21},0,1,1,false,1);
 verify({9,15,21},0,1,2,false,1);
 verify({9,15,21},0,1,3,false,0);
 verify({11,15,19},0,1,3,false,1);
 verify({10,15,20},0,1,3,false,447.f/1020.f);
 verify({9,20,21},.2f,.5f,3,false,.7f);
 verify({9,15,21},-.4f,0,3,false,0);
 verify({9,30,21},0,1,3,false,1);
 verify({9,15,21},0,1,3,true,1);
 glDeleteTextures(2,textures);
 if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Particle lighting GLES error");
 std::cout<<"MAP PARTICLE LIGHTING PASS nine techniques and authored inputs in both eyes\n";
}
// Original Particles.fx vsParticle caps the size curve then adds the per-birth offset.
static void checkMapParticleSize(){
 constexpr int width=192;
 std::array<unsigned char,4> white{255,255,255,255};
 GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white.data());
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 questmap::Emitter particle;particle.texture=0;particle.position={0,0,1.5f};particle.size=.9f;particle.sizeCurve={0,0,1.4f,.2f};
 auto hidden=particle;hidden.quality=3;
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.6f,.6f,.6f,-.6f},.05f,10.f);
 XrPosef eye{{0,0,0,1},{}};MapEnvironment env;
 glViewport(0,0,width,width);
 std::array<std::array<int,3>,2> widthAtAge{};
 for(int varied=0;varied<=1;++varied){
  particle.randomSize=varied?.18f:0.f;
  MapParticles renderer;renderer.initialize({hidden,particle},{texture},{});
  const std::array<float,3> ages{.10f,.75f,.95f};
  for(size_t i=0;i<ages.size();++i){
   glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   if(renderer.draw(projection,eye,ages[i],1,env)!=1)throw std::runtime_error("Size test emission count");
   std::array<unsigned char,width*4> row{};glReadPixels(0,width/2,width,1,GL_RGBA,GL_UNSIGNED_BYTE,row.data());
   for(int x=0;x<width;++x)if(row[4*x]>127)++widthAtAge[varied][i];
  }
  renderer.destroy();
 }
 glDeleteTextures(1,&texture);
 int earlyDifference=widthAtAge[1][0]-widthAtAge[0][0],lateDifference=widthAtAge[1][1]-widthAtAge[0][1];
 if(widthAtAge[0][0]<=5||widthAtAge[1][0]<=5||std::abs(lateDifference)<5||
    widthAtAge[0][1]!=widthAtAge[0][2]||widthAtAge[1][1]!=widthAtAge[1][2]||
    std::abs(earlyDifference-lateDifference)>2||glGetError()!=GL_NO_ERROR)
  throw std::runtime_error("Map particle size curve or per-birth offset mismatch");
 std::cout<<"MAP PARTICLE SIZE PASS capped endpoint and stable birth offset across three ages\n";
}
// Match the sorted and additive pass states specified by the original
// Shaders_client.zip/Particles.fx on the same sRGB framebuffer as the game.
static void checkMapParticleFogDepth(){
 const std::array<unsigned char,4> white={255,255,255,255};
 GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white.data());
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 MapParticles renderer;renderer.initialize({},{},{});
 questmap::Emitter effect;effect.texture=int(texture);
 std::vector<MapParticles::Sprite> sprites={{{0,0,-1},{1,0,0},.6f,0,.5f,1,0,&effect}};
 XrMatrix4x4f projection;XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.6f,.6f,.6f,-.6f},.05f,10.f);
 XrPosef eye{{0,0,0,1},{0,0,0}};
 MapEnvironment clear,fog;fog.range[1]=1;fog.color[0]=fog.color[1]=0;fog.color[2]=1;
 glViewport(0,0,64,64);
 auto wipe=[](float z){glDepthMask(GL_TRUE);glClearDepthf(z);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);};
 auto read=[&](const MapEnvironment& env,float z){
  glDepthRangef(z,z);renderer.renderSprites(sprites,projection,eye,env);
  std::array<unsigned char,4> rgba{};glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());return rgba;
 };
 glDepthFunc(GL_LESS);
 wipe(.5f);auto sorted=read(clear,.5f);
 wipe(.5f);auto hazy=read(fog,.5f);
 if(sorted[0]<100||sorted[2]>2||hazy[0]>2||std::abs(int(hazy[2])-sorted[0])>2)
  throw std::runtime_error("Sorted fog changed opacity or failed equal-depth draw");
 effect.additive=1;
 wipe(.5f);auto glow=read(clear,.5f);
 wipe(.5f);auto farGlow=read(fog,.5f);
 if(std::abs(int(glow[0])-128)>2||glow[2]>2||farGlow!=glow)
  throw std::runtime_error("Additive fog or blend state differs from Particles.fx");
 // The existing opaque surface must occlude both techniques. Another
 // particle behind the first must still render when that surface is absent.
 for(int additive:{0,1}){
  effect.additive=additive;sprites[0].alpha=1;sprites[0].colour={1,0,0};
  wipe(.25f);auto hidden=read(clear,.75f);if(hidden[0]>2)throw std::runtime_error("Particle visible through nearer surface");
  wipe(1);read(clear,.25f);sprites[0].colour={0,1,0};
  auto behind=read(clear,.75f);if(behind[1]<250)throw std::runtime_error("Particle pass wrote depth");
 }
 GLint restored;glGetIntegerv(GL_DEPTH_FUNC,&restored);
 if(restored!=GL_LESS||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Particle depth state leak");
 glDepthRangef(0,1);glClearDepthf(1);renderer.destroy();glDeleteTextures(1,&texture);
 std::cout<<"MAP PARTICLE FOG/DEPTH PASS sorted opacity, fog-free additive, equal depth and opaque occlusion\n";
}
// The installed BF2 RendDX9.dll (SHA-256
// a407aa8b3b009fffb702588479aef2ba1216e0ac28be6d1c39d41a2cdff3cdc1)
// selects ParticleLow/Medium/High and AdditiveLow/High/High for indices 1/2/3
// of particleSystemShaderQuality. Shapes and colors below isolate the original
// Shaders_client.zip/Particles.fx texture interpolation from emission counts.
// Two unambiguous cells exercise the real ambient map emitter and fragment
// shader, independently of existing smoke movement or emitter-quality culling.
static void checkMapSpriteAtlas(){
 const std::array<unsigned char,8> pixels{255,0,0,255,0,255,0,255};
 GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.6f,.6f,.6f,-.6f},.05f,10.f);
 XrPosef eye{{0,0,0,1},{0,0,0}};MapEnvironment env;
 constexpr int width=64;glViewport(0,0,width,width);
 for(bool additive:{false,true})for(bool once:{false,true}){
  questmap::Emitter e;e.texture=0;e.position={0,0,1};e.size=.8f;e.frames=e.columns=2;
  e.animationSpeed=2;e.additive=additive;e.playOnce=once;
  MapParticles renderer;renderer.initialize({e},{texture},{});
  auto check=[&](int quality,float seconds,int red,int green){
   glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   if(renderer.draw(projection,eye,seconds,quality,env)!=1)throw std::runtime_error("Atlas emission count");
   std::array<unsigned char,4> rgba;glReadPixels(width/2,width/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
   if(std::abs(int(rgba[0])-red)>3||std::abs(int(rgba[1])-green)>3||rgba[2]>3||glGetError()!=GL_NO_ERROR)
    throw std::runtime_error("Map particle filmstrip sample mismatch, quality="+std::to_string(quality)+
                             " rgb="+std::to_string(rgba[0])+","+std::to_string(rgba[1])+","+std::to_string(rgba[2]));
  };
  check(1,.125f,255,0);
  check(2,.125f,191,64);
  check(3,.125f,191,64);
  check(3,.625f,once?0:64,once?255:191);
  renderer.destroy();
 }
 glDeleteTextures(1,&texture);
 std::cout<<"MAP PARTICLE ATLAS PASS single sample, frame blend, looping and play-once\n";
}
// Repeatable native SP16 spawn poses, independent of head tracking or AI.
void checkKarkandViews(Scene& scene,Bf2World& world,SoldierVisual& actors,const std::string& output){
 checkMapParticleLighting();checkMapParticleSize();checkMapParticleFogDepth();checkMapSpriteAtlas();glViewport(0,0,1024,1024);
 struct Pose{const char* name;float x,y,z,yaw;};
 const Pose poses[]={{"hotel",-189.879f,155.901f,26.337f,-104.100f},{"square",-182.523f,155.901f,58.151f,0},{"market",-218.125f,149.899f,164.839f,90},{"gasstation",-252.868f,163.399f,-159.375f,100.525f},{"street",-205.f,155.800f,-22.f,0}};
 auto& map=*scene.map;std::vector<unsigned char> pixels(1024*1024*4);
 XrVector3f one{1,1,1};XrFovf fov{-.78f,.78f,.78f,-.78f};
 XrPosef camera;XrMatrix4x4f view,vp,projection,model;
 auto move=[&](const Pose& p){
  auto a=world.toRender({p.x,p.y,p.z});float yaw=-p.yaw*.01745329252f;
  camera.position={a.x,a.y+1.65f,a.z};camera.orientation={0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
 };
 auto draw=[&](Scene& target,float scale=1.f,bool effects=false,float animation=3.125f){
  glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,scene.nativeViewDistance*scale);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  if(target.map)target.map->setAnimationTime(animation);
  target.drawMap(vp,camera.position);
  if(target.map)target.map->drawGrowth(vp,camera.position,target.environment);
  if(effects)target.map->drawEffects(vp,camera,animation,target.environment);
 };
 auto read=[&]{glReadPixels(0,0,1024,1024,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());};
 auto save=[&](const std::string& name){std::ofstream file(output+"."+name,std::ios::binary);file.write((const char*)pixels.data(),pixels.size());if(!file)throw std::runtime_error("Map capture "+name);};
 auto changed=[&](const std::vector<unsigned char>& other){
  size_t n=0;for(size_t i=0;i<pixels.size();i+=4)if(std::max({std::abs(int(other[i])-pixels[i]),std::abs(int(other[i+1])-pixels[i+1]),std::abs(int(other[i+2])-pixels[i+2])})>1)n++;return n;
 };
 std::optional<Scene> legacy;std::filesystem::path legacyPath=std::filesystem::path(output).parent_path()/"baseline.bfq";
 if(std::filesystem::exists(legacyPath)){legacy.emplace();legacy->load(legacyPath.string());}
 VideoOptions high;high.lighting=3;map.options(high);
 for(const auto& p:poses){
  move(p);draw(scene,1,true);read();save(p.name);
  if(legacy){draw(*legacy);read();save(std::string(p.name)+"-previous");}
  std::array<float,7> times;for(auto& t:times){
   auto start=std::chrono::steady_clock::now();draw(scene,1,true);glFinish();
   t=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-start).count();
  }
  std::sort(times.begin(),times.end());std::cout<<"VIEW "<<p.name<<" eye=1024x1024 draws="<<map.stats.draws<<" triangles="<<map.stats.triangles<<" medianMs="<<times[3]<<" maxMs="<<times[6]<<'\n';
 }
 // Cameras reconstructed from the owner's four PC screenshots by flag range and bearing.
 struct Reference{Pose pose;float pitch;};
 const Reference references[]={
  {{"reference-crosswalk",-205.455f,155.800f,-24.208f,-1.302f},-2.292f},
  {{"reference-fence",-244.218f,155.800f,-18.538f,17.150f},-2.023f},
  {{"reference-overlook",-166.548f,162.313f,-89.598f,-18.369f},-12.450f},
  {{"reference-base",-143.875f,162.497f,-123.014f,-31.825f},-3.198f}
 };
 VideoOptions pcProfile=high;pcProfile.lighting=2;map.options(pcProfile);
 const auto normalFov=fov;fov={-.8323f,.8323f,.8870f,-.8870f};
 for(const auto& ref:references){
  move(ref.pose);float yaw=-ref.pose.yaw*.00872664626f,pitch=ref.pitch*.00872664626f;
  camera.orientation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),-std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
  draw(scene,1,true);read();save(ref.pose.name);
  if(legacy){draw(*legacy);read();save(std::string(ref.pose.name)+"-previous");}
 }
 fov=normalFov;map.options(high);
 // Across the canal, terrain lies below Karkand's native 146 m sea level.
 move({"canal",-76.f,148.f,72.f,90.f});camera.orientation={0,-.70710678f,0,.70710678f};
 XrQuaternionf pitch{-.13f,0,0,.99151397f},aim;XrQuaternionf_Multiply(&aim,&camera.orientation,&pitch);camera.orientation=aim;
 XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
 draw(scene,1,false,1.f);read();auto canal=pixels;save("canal");draw(scene,1,false,1.08f);read();
 auto waterPixels=changed(canal);std::cout<<"WATER animatedPixels="<<waterPixels<<'\n';
 if(waterPixels<50)throw std::runtime_error("No animated water visible from the canal bank");
 auto grass=map.growthProbe();move({"grass",grass.x,grass.y+.5f,grass.z-3.5f,0});
 camera.orientation={-.22f,0,0,.9754999f};XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);
 XrMatrix4x4f_InvertRigidBody(&view,&model);draw(scene);read();auto plants=pixels;save("undergrowth");
 glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);scene.drawMap(vp,camera.position);read();size_t grassPixels=changed(plants);
 std::cout<<"UNDERGROWTH visiblePixels="<<grassPixels<<'\n';if(grassPixels<25)throw std::runtime_error("Grass atlas/coverage check");
 if(legacy)legacy->destroy();
 move(poses[4]);draw(scene);read();auto baseline=pixels;save("street-high");
 for(auto name:{"terrain","geometry","texture","lighting","filter","distance"}){
  VideoOptions low=high;std::string key=name;
  if(key=="terrain")low.terrain=1;else if(key=="geometry")low.geometry=1;else if(key=="texture")low.texture=1;
  else if(key=="lighting")low.lighting=1;else if(key=="filter")low.filter=1;else low.distance=.5f;
  map.options(low);draw(scene,low.distance);read();auto n=changed(baseline);
  std::cout<<"VIDEO "<<name<<" changedPixels="<<n<<" submittedTriangles="<<map.stats.triangles<<'\n';
  if(n==0)throw std::runtime_error("No visual response for "+key);save("low-"+key);
 }
 // This pose is chosen relative to an actual placed emitter and its selection
 // threshold. Compare the same time for both settings and a later animation frame.
 auto e=map.qualityEmitter();auto point=world.toRender(e);
 auto low=high;low.effects=1;size_t difference=0;std::vector<unsigned char> effect;
 for(int side=0;side<4;side++){
  float yaw=side*1.57079632679f;
  camera.position={point.x+std::sin(yaw)*4,point.y+.35f,point.z+std::cos(yaw)*4};camera.orientation={0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)};
  XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
  map.options(high);draw(scene,1,true);read();effect=pixels;save("ambient");
  map.options(low);draw(scene,1,true);read();difference=changed(effect);
  if(difference)break;
 }
 std::cout<<"VIDEO effects changedPixels="<<difference<<'\n';if(!difference)throw std::runtime_error("Effects quality did not change a visible native emitter");
 map.options(high);draw(scene,1,true,3.5f);read();if(!changed(effect))throw std::runtime_error("Static particle filmstrip");
 // Reuse the actual light attached to the M16 template. A nearby flat surface
 // makes the genuine two-metre attenuation range observable at the camera.
 move(poses[4]);auto light=world.equipment().definition("usrif_m16a2").muzzleLight;if(light.outer<=0)throw std::runtime_error("No M16 light in original effect bundle");
 obf2::Vec3f flash{camera.position.x,camera.position.y-.9f,camera.position.z-1.6f};
 std::vector<ActiveMuzzleLight> flashes{{flash,light,.04f}};map.options(high);map.setMuzzleLights(flashes,camera.position);
 draw(scene);read();difference=changed(baseline);std::cout<<"VIDEO dynamicLights changedPixels="<<difference<<" radius="<<light.outer<<'\n';
 if(!difference)throw std::runtime_error("Dynamic muzzle light absent from road");save("muzzle-light");
 low=high;low.dynamicLights=0;map.options(low);draw(scene);read();if(changed(baseline)>8)throw std::runtime_error("Dynamic light remained on after disabling");
 map.setMuzzleLights({},camera.position);map.options(high);
 // Select an actual moving infantry model for the directional depth map.
 auto& enemies=world.encounter().enemies();difference=0;
 for(auto& bot:enemies){
  if(bot.team!=1||bot.health<=0)continue;
  auto b=world.toRender(bot.feet);
  for(int side=0;side<4;++side){
   float yaw=side*1.57079632679f;XrQuaternionf turn{0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)},pitch{-.26f,0,0,.9656086f};
   camera.position={b.x+5*std::sin(yaw),b.y+3,b.z+5*std::cos(yaw)};XrQuaternionf_Multiply(&camera.orientation,&turn,&pitch);
   XrMatrix4x4f_CreateTranslationRotationScale(&model,&camera.position,&camera.orientation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
   map.clearShadows();draw(scene);read();auto noShadow=pixels;
   auto ortho=map.beginShadows(camera.position);actors.draw(ortho,world);map.finishShadows();
   draw(scene);read();difference=changed(noShadow);
   if(difference){save("soldier-shadow");break;}
  }
  if(difference)break;
 }
 std::cout<<"VIDEO dynamicShadows changedPixels="<<difference<<'\n';if(!difference)throw std::runtime_error("No visible soldier shadow at any live caster");map.clearShadows();
 // Render the same road through the runtime eye-target implementation, including resolve.
 EyeTarget testEye;testEye.create(1024,1024,GL_SRGB8_ALPHA8);GLuint tex,readFbo;glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);glTexStorage2D(GL_TEXTURE_2D,1,GL_SRGB8_ALPHA8,1024,1024);
 GLint previous;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&previous);glGenFramebuffers(1,&readFbo);
 move(poses[4]);for(int samples:{0,2,4}){
  testEye.begin(tex,samples);GLint actual;glGetIntegerv(GL_SAMPLES,&actual);draw(scene);testEye.resolve();
  glBindFramebuffer(GL_FRAMEBUFFER,readFbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);read();
  if(samples==0)baseline=pixels;else {difference=changed(baseline);std::cout<<"VIDEO antiAlias requested="<<samples<<" actual="<<actual<<" changedPixels="<<difference<<'\n';
   if(actual!=samples||!difference)throw std::runtime_error("MSAA eye target mismatch");}
 }
 glBindFramebuffer(GL_FRAMEBUFFER,previous);glDeleteFramebuffers(1,&readFbo);testEye.destroy();glDeleteTextures(1,&tex);
 map.options(VideoOptions{});if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Map fidelity GLES error");
 std::cout<<"MAP FIDELITY PASS five fixed camera views and ten video controls\n";
}
