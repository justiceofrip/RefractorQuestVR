// BF2's point.dds is circular, so it cannot by itself detect incorrect
// billboard rotation. A vertical stripe makes the velocity axis measurable.
static void checkVelocityAlignedQuad(const XrMatrix4x4f& projection,int width,int height){
 // A two-texel stripe in a sixteen-texel cell retains >3:1 aspect after
 // the original shader zooms into the cell by sqrt(2).
 constexpr int cell=16;
 std::array<unsigned char,cell*cell*4> stripe{};
 for(int y=0;y<cell;++y)for(int x=cell/2-1;x<=cell/2;++x)
  std::fill_n(stripe.data()+4*(y*cell+x),4,255);
 GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,cell,cell,0,GL_RGBA,GL_UNSIGNED_BYTE,stripe.data());
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 questmap::Emitter emitter;emitter.texture=int(texture);
 MapParticles renderer;renderer.initialize({},{},{});
 MapEnvironment env;
 std::vector<MapParticles::Sprite> sprites={{{0,0,-1},{1,1,1},.25f,0,1,1,0,&emitter}};
 auto readBounds=[&](const XrPosef& eye){
  XrMatrix4x4f view,pose,vp;
  const XrVector3f one{1,1,1};XrMatrix4x4f_CreateTranslationRotationScale(&pose,&eye.position,&eye.orientation,&one);
  XrMatrix4x4f_InvertRigidBody(&view,&pose);XrMatrix4x4f_Multiply(&vp,&projection,&view);
  glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
  renderer.renderSprites(sprites,vp,eye,env);
  std::vector<unsigned char> rgba(width*height*4);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
  int xMin=width,xMax=-1,yMin=height,yMax=-1;
  for(int y=0;y<height;++y)for(int x=0;x<width;++x)if(rgba[(y*width+x)*4]>128){
   xMin=std::min(xMin,x);xMax=std::max(xMax,x);yMin=std::min(yMin,y);yMax=std::max(yMax,y);
  }
  if(xMax<xMin)throw std::runtime_error("Velocity alignment diagnostic disappeared");
  return std::pair{xMax-xMin+1,yMax-yMin+1};
 };
 for(float eyeX:{-.032f,.032f}){
  XrPosef eye{{0,0,0,1},{eyeX,0,0}};
  sprites[0].velocity={0,1,0};auto vertical=readBounds(eye);
  sprites[0].velocity={1,0,0};auto horizontal=readBounds(eye);
  eye.orientation={0,0,.70710678f,.70710678f};auto rolled=readBounds(eye);
  if(vertical.second<3*vertical.first||horizontal.first<3*horizontal.second||rolled.second<3*rolled.first)
   throw std::runtime_error("Sprite UV direction failed velocity or head-roll readback");
 }
 renderer.destroy();glDeleteTextures(1,&texture);
}
// Replay each BF2 layer in isolation so a bright flash cannot mask missing smoke.
static void checkHeldSprites(WeaponVisual& visual,const WeaponDefinition& definition,const std::string& output,
                             const XrMatrix4x4f& projection,int width,int height){
 std::ofstream audit(output+".sprites.tsv",std::ios::app);
 if(!audit)throw std::runtime_error("Cannot write sprite replay");
 for(auto& layer:definition.firstPersonSprites){
  if(layer.alignToSpeed)checkVelocityAlignedQuad(projection,width,height);
  WeaponDefinition isolated;isolated.firstPersonSprites.push_back(layer);
  auto origin=obf2::transformPoint(layer.attachment,{});
  // Keep sub-centimetre particles sampleable in the 320-pixel test eye.
  const float viewDistance=std::min(1.4f,std::max(.20f,60*layer.particle.size));
  auto item=obf2::translation({-origin.x,-origin.y,-viewDistance-origin.z});
  constexpr std::int64_t start=1000000000;
  MapEnvironment env;env.range[1]=300;
  auto render=[&](float x,int quality){
   XrMatrix4x4f view,vp;XrMatrix4x4f_CreateTranslation(&view,-x,0,0);XrMatrix4x4f_Multiply(&vp,&projection,&view);
   return visual.drawHeldSprites(vp,XrPosef{{0,0,0,1},{x,0,0}},env,quality);
  };
  visual.clearHeldFlash();visual.updateHeldSprites(nullptr,start+10000000000);
  visual.startHeldSprites(isolated,item,start,layer.particle.quality-1);
  visual.updateHeldSprites(&item,start+10000000);
  if(render(0,3)!=0)throw std::runtime_error("Quality-disabled particle emitted: "+layer.name);

  visual.startHeldSprites(isolated,item,start,3);
  std::array<unsigned,2> peak{};
  std::vector<unsigned char> rgba(width*height*4);
  auto visiblePixels=[&](float x){
   glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   render(x,3);
   glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
   unsigned count=0;for(size_t i=0;i<rgba.size();i+=4)count+=std::max({rgba[i],rgba[i+1],rgba[i+2]})>3;
   return count;
  };
  const std::array times={0,5,10,20,35,55,80,120,175,245,360};
  for(int ms:times){
   visual.updateHeldSprites(&item,start+ms*1000000LL);
   for(unsigned eye=0;eye<2;++eye){
    peak[eye]=std::max(peak[eye],visiblePixels(eye?.032f:-.032f));
   }
  }
  if(!peak[0]||!peak[1]||glGetError()!=GL_NO_ERROR)throw std::runtime_error("Missing stereo sprite pixels: "+layer.name);
  visual.updateHeldSprites(&item,start+10000000000);
  if(render(0,3)!=0)throw std::runtime_error("Expired layer emitted: "+layer.name);
  // Freeze the simulation clock after observing an actual emitted sprite.
  // A local sprite must follow its mount off screen. An emitted world sprite
  // must retain the exact pixels even if the item is subsequently stowed.
  constexpr std::int64_t second=start+11000000000;
  visual.startHeldSprites(isolated,item,second,3);
  const auto moved=obf2::translation({100,0,0})*item;
  bool checked=false;
  for(int ms:times){
   const auto now=second+ms*1000000LL;
   visual.updateHeldSprites(&item,now);
   if(!visiblePixels(0))continue;
   auto initial=rgba;
   visual.updateHeldSprites(&moved,now);
   unsigned atMoved=visiblePixels(0);
   if(layer.local?atMoved!=0:rgba!=initial)throw std::runtime_error("Sprite transform changed incorrectly: "+layer.name);
   visual.updateHeldSprites(&item,now);
   visiblePixels(0);
   if(rgba!=initial)throw std::runtime_error("Frozen sprite changed between eye submissions: "+layer.name);
   visual.clearHeldFlash();visual.updateHeldSprites(nullptr,now);
   unsigned stowed=visiblePixels(0);
   if(layer.local?stowed!=0:rgba!=initial)throw std::runtime_error("Stowed sprite lost authored space: "+layer.name);
   checked=true;break;
  }
  if(!checked)throw std::runtime_error("No visible sprite to compare during motion: "+layer.name);
  visual.updateHeldSprites(nullptr,second+10000000000);
  const auto& e=layer.particle;
  audit<<definition.name<<'\t'<<layer.name<<'\t'<<layer.texture<<'\t'<<layer.local<<'\t'<<e.quality<<'\t'<<e.additive
       <<'\t'<<layer.prewarm<<'\t'<<layer.duration<<'\t'<<e.frequency<<'\t'<<e.life<<'\t'<<e.frames
       <<'\t'<<origin.x<<'\t'<<origin.y<<'\t'<<origin.z<<'\t'<<layer.alignToSpeed<<'\t'<<peak[0]<<'\t'<<peak[1]<<'\n';
 }
}
