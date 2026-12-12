#include "map_visual.h"
#include "map_shaders.h"
#include "quest_log.h"
#include "obf2/texture/dds.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
using namespace questmap;
using obf2::Vec3f;
using obf2::mesh::Vertex;
namespace {
template<class T> T read(std::istream& in){
 T value{};if(!in.read(reinterpret_cast<char*>(&value),sizeof(value)))throw std::runtime_error("Truncated BF2 map");return value;
}
template<class T> std::vector<T> readArray(std::istream& in,uint32_t limit){
 auto count=read<uint32_t>(in);if(count>limit)throw std::runtime_error("Map array exceeds limit");
 std::vector<T> v(count);if(count&&!in.read(reinterpret_cast<char*>(v.data()),sizeof(T)*count))throw std::runtime_error("Truncated map array");return v;
}
GLuint compile(GLenum stage,const char* source){
 GLuint id=glCreateShader(stage);glShaderSource(id,1,&source,nullptr);glCompileShader(id);
 GLint ok;glGetShaderiv(id,GL_COMPILE_STATUS,&ok);if(!ok){char error[2048];glGetShaderInfoLog(id,sizeof(error),nullptr,error);glDeleteShader(id);throw std::runtime_error(error);}return id;
}
GLuint solid(std::array<uint8_t,4> value){
 GLuint id;glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,1,1);
 glTexSubImage2D(GL_TEXTURE_2D,0,0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,value.data());return id;
}
bool extension(const char* name){
 GLint count;glGetIntegerv(GL_NUM_EXTENSIONS,&count);
 for(int i=0;i<count;i++)if(!std::strcmp(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i)),name))return true;return false;
}
bool outside(const XrMatrix4x4f& vp,Vec3f center,Vec3f extent){
 for(int axis=0;axis<3;axis++)for(float side:{-1.f,1.f}){
  float x=vp.m[3]+side*vp.m[axis],y=vp.m[7]+side*vp.m[4+axis],z=vp.m[11]+side*vp.m[8+axis];
  float distance=vp.m[15]+side*vp.m[12+axis]+x*center.x+y*center.y+z*center.z;
  if(distance+std::abs(x)*extent.x+std::abs(y)*extent.y+std::abs(z)*extent.z<0)return true;
 }return false;
}
}
void MapVisual::load(std::istream& in,uint32_t nt,uint32_t nm,XrVector3f origin,uint32_t version){
 spawn=origin;env=read<Environment>(in);auto lightPages=readArray<int32_t>(in,4096);grid=int(std::sqrt(lightPages.size()));
 if(grid<1||grid*grid!=lightPages.size()||env.patchWidth<=0||!std::isfinite(env.patchWidth))throw std::runtime_error("Invalid terrain grid");
 const bool dxt=extension("GL_EXT_texture_compression_s3tc");
 const bool bc1=dxt||extension("GL_EXT_texture_compression_dxt1");
 const bool bc2=dxt||extension("GL_ANGLE_texture_compression_dxt3");
 const bool bc3=dxt||extension("GL_ANGLE_texture_compression_dxt5");
 if(extension("GL_EXT_texture_filter_anisotropic"))glGetFloatv(0x84ff,&maxAniso);
 glPixelStorei(GL_UNPACK_ALIGNMENT,1);white=solid({255,255,255,255});black=solid({0,0,0,0});
 int pageSize=1;
 std::map<int,obf2::texture::Texture> groundImages;
 uint64_t storage=0;unsigned compressed=0;
 for(uint32_t ti=0;ti<nt;ti++){
  auto bytes=readArray<std::byte>(in,64*1024*1024);std::string error;
  auto d=obf2::texture::loadDds(bytes,&error);if(!d||d->mips.empty()||d->width>8192||d->height>8192)throw std::runtime_error("Map DDS: "+error);
  using F=obf2::texture::Format;
  GLenum format=(d->format==F::Bc1&&bc1)?0x83f1:(d->format==F::Bc2&&bc2)?0x83f2:(d->format==F::Bc3&&bc3)?0x83f3:GL_RGBA8;
  Texture t;glGenTextures(1,&t.id);glBindTexture(GL_TEXTURE_2D,t.id);t.levels=int(d->mips.size());
  glTexStorage2D(GL_TEXTURE_2D,t.levels,format,d->width,d->height);compressed+=format!=GL_RGBA8;
  for(int j=0;j<t.levels;j++){const auto& m=d->mips[j];
   if(format!=GL_RGBA8){glCompressedTexSubImage2D(GL_TEXTURE_2D,j,0,0,m.width,m.height,format,m.size,d->data.data()+m.offset);storage+=m.size;}
   else{auto rgba=obf2::texture::decodeRgba8(*d,j);if(rgba.empty())throw std::runtime_error("Map mip decode");glTexSubImage2D(GL_TEXTURE_2D,j,0,0,m.width,m.height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());storage+=rgba.size();}
  }
  if(std::find(lightPages.begin(),lightPages.end(),int(ti))!=lightPages.end()){
   if(d->height!=d->width)throw std::runtime_error("Non-square terrain lightmap");
   pageSize=std::max(pageSize,int(d->width));
   groundImages.emplace(ti,std::move(*d));
  }
  if(auto err=glGetError();err!=GL_NO_ERROR)throw std::runtime_error("Map texture "+std::to_string(ti)+" GLES "+std::to_string(err));
  textures.push_back(t);
 }
 // Roads can cross multiple baked pages in one draw. Pack the original texels
 // at their native dimensions and clamp sampling to each page's own edges.
 glGenTextures(1,&groundLight);glBindTexture(GL_TEXTURE_2D_ARRAY,groundLight);
 glTexStorage3D(GL_TEXTURE_2D_ARRAY,1,GL_RGBA8,pageSize,pageSize,lightPages.size());
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 std::array<GLint,4096> pageWidths{};
 for(size_t j=0;j<lightPages.size();++j){
  const int id=lightPages[j];
  if(id==-1){
   const std::array<uint8_t,4> empty{};
   pageWidths[j]=1;glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,j,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,empty.data());
   continue;
  }
  const auto image=groundImages.find(id);
  if(image==groundImages.end())throw std::runtime_error("Invalid terrain lightmap index");
  const auto& source=image->second;
  pageWidths[j]=source.width;
  auto rgba=obf2::texture::decodeRgba8(source,0);
  if(rgba.empty())throw std::runtime_error("Invalid terrain lightmap pixels");
  glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,j,source.width,source.height,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
 }
 groundImages.clear();
 glGenBuffers(1,&groundSizes);glBindBuffer(GL_UNIFORM_BUFFER,groundSizes);
 glBufferData(GL_UNIFORM_BUFFER,sizeof(pageWidths),pageWidths.data(),GL_STATIC_DRAW);
 if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Terrain lightmap upload");
 auto valid=[nt](int id){return id==-1||(id>=0&&uint32_t(id)<nt);};
 for(auto& layer:env.materials)if(!valid(layer.texture))throw std::runtime_error("Terrain texture index");
 for(uint32_t mi=0;mi<nm;mi++){
  Model m;const auto flags=read<uint32_t>(in);
  if(flags>(version>=16?3u:1u))throw std::runtime_error("Invalid map vertex flags");
  m.lightUv=bool(flags&1);auto v=readArray<Vertex>(in,4000000);
  auto indices=readArray<uint32_t>(in,6000000);m.parts=readArray<Range>(in,4096);
  if(v.empty()||indices.empty()||m.parts.empty())throw std::runtime_error("Empty map mesh");
  for(auto i:indices)if(i>=v.size())throw std::runtime_error("Map vertex index");
  for(auto& part:m.parts){
   if(part.mode<Static||part.mode>FarTerrain||part.first>indices.size()||part.count>indices.size()-part.first)throw std::runtime_error("Map mesh range");
   for(auto id:part.texture)if(!valid(id))throw std::runtime_error("Map texture index");
  }
  auto lo=v[0].position,hi=lo;for(const auto& point:v){auto p=point.position;
   if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))throw std::runtime_error("Invalid map coordinate");
   lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
  }
  m.center={(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2};m.extent={(hi.x-lo.x)/2,(hi.y-lo.y)/2,(hi.z-lo.z)/2};
  glGenVertexArrays(1,&m.vao);glBindVertexArray(m.vao);glGenBuffers(1,&m.vbo);glBindBuffer(GL_ARRAY_BUFFER,m.vbo);glBufferData(GL_ARRAY_BUFFER,v.size()*sizeof(Vertex),v.data(),GL_STATIC_DRAW);
  glGenBuffers(1,&m.ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,m.ibo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*4,indices.data(),GL_STATIC_DRAW);
  const size_t offsets[]={offsetof(Vertex,position),offsetof(Vertex,normal),offsetof(Vertex,uv),offsetof(Vertex,uv2),offsetof(Vertex,uvDirt),offsetof(Vertex,uvCrack),offsetof(Vertex,uvLightmap),offsetof(Vertex,alpha),offsetof(Vertex,tangent)};
  const GLint widths[]={3,3,2,2,2,2,2,1,3};for(int j=0;j<9;j++){glEnableVertexAttribArray(j);glVertexAttribPointer(j,widths[j],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsets[j]));}
  if(flags&2){
   auto channels=readArray<uint8_t>(in,4000000);
   if(channels.size()!=v.size() || std::any_of(channels.begin(),channels.end(),[](auto slot){return slot>=8;}))
    throw std::runtime_error("Invalid bundled-mesh UV palette");
   glGenBuffers(1,&m.trackUvBuffer);glBindBuffer(GL_ARRAY_BUFFER,m.trackUvBuffer);
   glBufferData(GL_ARRAY_BUFFER,channels.size(),channels.data(),GL_STATIC_DRAW);
   glEnableVertexAttribArray(9);glVertexAttribPointer(9,1,GL_UNSIGNED_BYTE,GL_FALSE,1,nullptr);
  }
  models.push_back(std::move(m));
 }
 for(auto& i:readArray<Instance>(in,500000)){
  if(!valid(i.lightmap))throw std::runtime_error("Map instance lightmap index");
  objects.push_back(placedObject(i));
 }
 staticCount=objects.size();
 auto emitters=readArray<Emitter>(in,10000);std::vector<GLuint> particleTextures;for(auto& t:textures)particleTextures.push_back(t.id);
 particles.initialize(std::move(emitters),particleTextures,origin);
 if(version>=6){
  auto count=read<uint32_t>(in);if(count>1024)throw std::runtime_error("Too many spawner templates");
  for(unsigned i=0;i<count;++i){
   auto text=readArray<char>(in,256);
   VehicleVisual vehicle{read<std::array<int32_t,3>>(in)};
   for(int id:vehicle.exterior)if(id<0 || size_t(id)>=models.size())throw std::runtime_error("Invalid exterior model index");
   if(version>=7){
    vehicle.driverView=read<int32_t>(in);
    if(vehicle.driverView < -1 || vehicle.driverView>=int32_t(models.size()))throw std::runtime_error("Invalid driver-view model index");
   }
   if(text.empty() || !assetModels.emplace(std::string(text.begin(),text.end()),vehicle).second)
    throw std::runtime_error("Invalid spawner template name");
  }
 }
 if(version>=8){
  const auto count=read<uint32_t>(in);if(count>2048)throw std::runtime_error("Too many rotor attachments");
  for(uint32_t i=0;i<count;++i){
   const auto key=readArray<char>(in,256),engine=readArray<char>(in,256);
   auto vehicle=assetModels.find(std::string(key.begin(),key.end()));
   const auto spec=read<RotorModels>(in);
   if(engine.empty()||vehicle==assetModels.end()||spec.axle<0||spec.axle>2||
      !(spec.engineRollLimit>0 && spec.engineRollAcceleration>0 && spec.engineTorque>0 && spec.engineDifferential>0))
    throw std::runtime_error("Invalid rotor attachment");
   for(const auto& geometry:spec.meshes)for(int id:geometry)if(id<0||size_t(id)>=models.size())
    throw std::runtime_error("Invalid rotor model index");
   vehicle->second.rotors.push_back({std::string(engine.begin(),engine.end()),spec});
  }
 }
 if(version==9 || (version>=10 && read<uint32_t>(in))){
  const auto light=read<ParticleSceneLighting>(in);
  auto layers=readArray<ParticleLayerLighting>(in,10000);
  if(light.hemisphereTexture<0||size_t(light.hemisphereTexture)>=textures.size())
   throw std::runtime_error("Invalid map particle hemisphere texture");
  particles.setLighting(light,std::move(layers),textures[light.hemisphereTexture].id);
 }
 if(version>=10){
  auto spans=readArray<WingSpan>(in,1000000);
  std::map<int,std::map<int,std::vector<WingSpan>>> byModel;
  for(const auto& span:spans){
   if(span.model<0 || size_t(span.model)>=models.size() || span.material<0 ||
      size_t(span.material)>=models[span.model].parts.size() || span.part< -1 ||
      !span.count || span.count%3)throw std::runtime_error("Invalid animated wing span");
   byModel[span.model][span.material].push_back(span);
  }
  for(const auto& [id,materials]:byModel){
   auto& model=models[id];auto original=std::move(model.parts);
   for(size_t index=0;index<original.size();++index){
    const auto& source=original[index];const auto spans=materials.find(int(index));
    if(spans==materials.end()){model.parts.push_back(source);model.movingParts.push_back(-1);continue;}
    uint32_t first=source.first,end=source.first+source.count;
    for(const auto& span:spans->second){
     if(span.first!=first || span.count>end-first)throw std::runtime_error("Discontinuous aircraft material");
     auto part=source;part.first=first;part.count=span.count;
     model.parts.push_back(part);model.movingParts.push_back(span.part);first+=span.count;
    }
    if(first!=end)throw std::runtime_error("Animated aircraft material is incomplete");
   }
  }
 }
 if(version>=11)particles.setPlanes(readArray<StationaryPlane>(in,10000),particleTextures);
 if(version>=12){
  const auto count=read<uint32_t>(in);
  if(count>1024)throw std::runtime_error("Invalid particle mesh count");
  std::vector<ParticleMeshSurface> geometry(count);
  for(auto& m:geometry){m.vertices=readArray<ParticleMeshVertex>(in,1048576);m.indices=readArray<uint32_t>(in,3145728);}
  particles.setMeshes(std::move(geometry),readArray<MeshLayer>(in,10000),particleTextures);
 }
 if(version>=13)particles.setBoxes(readArray<PlacedBoxEmitter>(in,10000));
 if(version>=14)particles.setStandards(readArray<PlacedStandardEmitter>(in,10000));
 if(version>=15){
  const auto wind=read<obf2::Vec3f>(in);
  particles.setStandardForces(wind,readArray<StandardSpriteForces>(in,10000));
 }
 if(version>=17)particles.setStandardDirections(readArray<StandardSpriteDirection>(in,10000));
 if(version>=4)water.load(in);
 if(version>=5){
  std::vector<GLuint> colours(grid*grid,white);
  for(auto& o:objects){
   const auto& part=models[o.data.meshes[0]].parts.front();
   if(part.mode!=Terrain||part.texture[0]<0)continue;
   int x=std::clamp(int(std::floor(o.center.x/env.patchWidth+grid*.5f)),0,grid-1);
   int z=std::clamp(int(std::floor(o.center.z/env.patchWidth+grid*.5f)),0,grid-1);
   colours[z*grid+x]=textures[part.texture[0]].id;
  }
  growth.load(in,std::move(colours),groundLight,groundSizes,env,origin);
 }
 if(in.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Trailing map data");
 // Compile BF2 surface techniques separately so an Adreno terrain fragment
 // never carries the object, sky, and road shaders' varyings and samplers.
 for(int surface=Static;surface<=FarTerrain;++surface){
 auto specialize=[surface](const char* source){
  std::string code=source;code.insert(code.find('\n')+1,"#define mode "+std::to_string(surface)+"\n");return code;
 };
 auto vert=specialize(mapVertex),frag=specialize(mapFragment);
 GLuint vs=compile(GL_VERTEX_SHADER,vert.c_str()),fs=compile(GL_FRAGMENT_SHADER,frag.c_str());
 GLuint shader=programs[surface].id=glCreateProgram();auto& at=programs[surface].at;glAttachShader(shader,vs);glAttachShader(shader,fs);glLinkProgram(shader);glDeleteShader(vs);glDeleteShader(fs);
 GLint ok;glGetProgramiv(shader,GL_LINK_STATUS,&ok);if(!ok){char s[2048];glGetProgramInfoLog(shader,sizeof(s),nullptr,s);throw std::runtime_error(s);}
 glUseProgram(shader);auto loc=[&](const char* s){return glGetUniformLocation(shader,s);};
 at={loc("vp"),loc("model"),loc("origin"),loc("eye"),loc("mode"),loc("cutout"),loc("normalUV"),loc("hasDetail"),loc("hasLight"),loc("atlas"),loc("roadMix"),loc("lighting"),loc("terrain"),loc("fogColor"),loc("fogRange"),loc("farTiling"),loc("groundGrid"),loc("transparent"),loc("shadowVP"),loc("shadowQuality"),loc("lightCount"),loc("pointPosition"),loc("pointColour"),loc("waterPhase"),loc("trackUv[0]")};
 const char* names[]={"baseMap","detailMap","dirtMap","crackMap","normalMap","normalCrack","bakeMap","farMap","layer0","layer1","layer2","layer3","layer4","layer5","groundMap","actorShadow"};
 for(int i=0;i<16;i++)glUniform1i(loc(names[i]),i);
 glUniform1i(loc("waterCube"),6);glUniform4fv(loc("waterSpecular"),1,water.specular.data());
 glUniform1f(loc("waterPower"),water.specularPower);
 auto color=[&](const char* name,Vec3f c){glUniform3f(loc(name),c.x,c.y,c.z);};
 color("sun",env.sun);color("sky",env.sky);color("specular",env.specular);color("toSun",env.direction*-1.f);
 color("pointColor",env.point);color("treeSun",env.treeSun);color("treeAmbient",env.treeAmbient);
 color("terrainSun",env.terrainSun);color("terrainSky",env.terrainSky);color("water",env.water);
 for(int j=0;j<6;j++){
  std::string index="["+std::to_string(j)+"]";glUniform4fv(loc(("nearTiling"+index).c_str()),1,env.materials[j].tiling);
  glUniform1i(loc(("triplanar"+index).c_str()),env.materials[j].triplanar);
 }
 glUniform1f(loc("patchWidth"),env.patchWidth);glUniform3f(at.origin,spawn.x,spawn.y,spawn.z);glUniform1i(at.groundGrid,grid);
 }
 glGenSamplers(4,samplers);options(video);
 __android_log_print(ANDROID_LOG_INFO,"BF2Quest","MAP imported %zu placements %u meshes %u DDS, compressed=%u GPUtextureMiB=%llu",objects.size(),nm,nt,compressed,(unsigned long long)(storage>>20));
}
MapVisual::Object MapVisual::placedObject(const Instance& instance)const{
 Object result;result.data=instance;
 Vec3f lo{1e20f,1e20f,1e20f},hi{-1e20f,-1e20f,-1e20f};
 const auto& a=instance.matrix.m;
 for(int id:instance.meshes){
  if(id<0 || size_t(id)>=models.size())throw std::runtime_error("Invalid placed model index");
  const auto& model=models[id];const auto c=model.center,h=model.extent;
  for(int j=0;j<3;++j){
   const float mid=a[12+j]+a[j]*c.x+a[4+j]*c.y+a[8+j]*c.z;
   const float ext=std::abs(a[j])*h.x+std::abs(a[4+j])*h.y+std::abs(a[8+j])*h.z;
   float& low=j==0?lo.x:j==1?lo.y:lo.z;float& high=j==0?hi.x:j==1?hi.y:hi.z;
   low=std::min(low,mid-ext);high=std::max(high,mid+ext);
  }
 }
 result.center=(hi+lo)*.5f;result.extent=(hi-lo)*.5f;return result;
}
void MapVisual::syncRoundAssets(const std::vector<RoundAsset>& assets,unsigned revision,std::optional<size_t> occupiedIndex,const RotorFrames* simulation,int seat){
 auto syncRotor=[&](const auto& key,PlacedRotor& rotor,bool mountChanged){
  rotor.simulated=false;
  if(simulation){
   const auto draw=simulation->find(key);
   if(draw!=simulation->end()){
    rotor.simulated=true;
    if(draw->second!=rotor.motion.frame){
     rotor.motion.frame=draw->second;
     mountChanged=true;
    }
   }
  }
  if(mountChanged)placeRotor(rotor);
 };
 if(assetRevision==revision && occupiedAsset==occupiedIndex && occupiedSeat==seat && objects.size()==staticCount+assets.size()){
  for(size_t i=0;i<assets.size();++i){
   const auto& asset=assets[i];
   auto& object=objects[staticCount+i];
   const auto hull=asset.transform();
   const bool moved=!std::equal(hull.m,hull.m+16,object.data.matrix.m);
   if(moved){
    auto instance=object.data;
    instance.matrix=hull;
    object=placedObject(instance);
    object.spawner=asset.spawner;
   }
   object.trackUvs=asset.trackUvs;
   if(!moved && rotors.empty())continue;
   for(const auto& attachment:assetModels.at(asset.templateName).rotors){
    const auto key=std::make_pair(asset.spawner,attachment.engine);
    auto& rotor=rotors.at(key);
    if(moved)rotor.mount=hull*attachment.spec.local;
    syncRotor(key,rotor,moved);
   }
  }
  return;
 }
 objects.resize(staticCount);
 auto previous=std::move(rotors);
 rotors.clear();
 for(size_t index=0;index<assets.size();++index){
  const auto& asset=assets[index];
  const auto found=assetModels.find(asset.templateName);
  if(found==assetModels.end())throw std::runtime_error("Missing level exterior: "+asset.templateName);
  Instance instance;
  const auto& visual=found->second;
  const bool sharedCockpit=asset.driver && seat>0 && size_t(seat)<=asset.driver->passengers.size() &&
                           asset.driver->passengers[seat-1].usesDriverCockpit;
  if(index==occupiedIndex && (seat==0 || sharedCockpit) && visual.driverView>=0){
   std::fill_n(instance.meshes,3,visual.driverView);
  }else{
   std::copy(visual.exterior.begin(),visual.exterior.end(),instance.meshes);
  }
  instance.matrix=asset.transform();
  objects.push_back(placedObject(instance));
  objects.back().spawner=asset.spawner;
  objects.back().trackUvs=asset.trackUvs;
  for(const auto& attachment:visual.rotors){
   const auto key=std::make_pair(asset.spawner,attachment.engine);
   auto& rotor=rotors[key];
   if(auto old=previous.find(key);old!=previous.end())rotor.motion=old->second.motion;
   rotor.attachment=&attachment;rotor.mount=instance.matrix*attachment.spec.local;
   rotor.powered=index==occupiedIndex && seat==0;
   syncRotor(key,rotor,true);
  }
 }
 assetRevision=revision;
 occupiedAsset=occupiedIndex;
 occupiedSeat=seat;
}
void MapVisual::placeRotor(PlacedRotor& rotor)const{
 const auto& spec=rotor.attachment->spec;
 Instance instance;
 const auto& ids=spec.meshes[rotor.motion.frame.blurred?1:0];
 std::copy(ids.begin(),ids.end(),instance.meshes);
 instance.matrix=rotor.mount*rotor.motion.rotation(spec);
 rotor.object=placedObject(instance);
}
void MapVisual::setAnimationTime(float seconds){
 if(seconds<waterTime)rotorTime=0;
 rotorTime+=std::max(0.f,seconds-waterTime);waterTime=seconds;
 constexpr double step=1.0/30;
 const int ticks=int(rotorTime/step);rotorTime-=ticks*step;
 for(auto& [key,rotor]:rotors){
  if(rotor.simulated || !ticks || (!rotor.powered && rotor.motion.coast<=0 && rotor.motion.driveRoll<=0))continue;
  for(int t=0;t<ticks;++t)rotor.motion.step(rotor.attachment->spec,rotor.powered);
  placeRotor(rotor);
 }
}
void MapVisual::options(const VideoOptions& v){
 video=v;water.options(v.texture);growth.options(v.texture);
 for(int i=0;i<4;i++){
  glSamplerParameteri(samplers[i],GL_TEXTURE_MIN_FILTER,(i==2&&v.filter==1)?GL_LINEAR_MIPMAP_NEAREST:GL_LINEAR_MIPMAP_LINEAR);
  glSamplerParameteri(samplers[i],GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glSamplerParameteri(samplers[i],GL_TEXTURE_WRAP_S,(i==1||i==3)?GL_CLAMP_TO_EDGE:GL_REPEAT);
  glSamplerParameteri(samplers[i],GL_TEXTURE_WRAP_T,i==1?GL_CLAMP_TO_EDGE:GL_REPEAT);
  if(maxAniso>1)glSamplerParameterf(samplers[i],0x84fe,i==0&&v.filter==3?std::min(2.f,maxAniso):1.f);
 }
 glActiveTexture(GL_TEXTURE0);for(auto& texture:textures){
  glBindTexture(GL_TEXTURE_2D,texture.id);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,std::min(texture.levels-1,3-v.texture));}
}
void MapVisual::setMuzzleLights(const std::vector<ActiveMuzzleLight>& lights,XrVector3f eye){
 lightCount=0;if(!video.dynamicLights)return;
 std::array<float,4> ranks{};size_t limit=video.dynamicLights==3?4:video.dynamicLights;
 for(auto& l:lights){
  auto delta=l.point-Vec3f{eye.x,eye.y,eye.z};float rank=obf2::dot(delta,delta);
  int slot=lightCount;
  if(size_t(slot)>=limit){slot=std::max_element(ranks.begin(),ranks.begin()+limit)-ranks.begin();if(rank>=ranks[slot])continue;}
  else ++lightCount;
  ranks[slot]=rank;auto* p=lightPositions.data()+slot*4;auto* c=lightColours.data()+slot*4;
  p[0]=spawn.x+l.point.x;p[1]=spawn.y+l.point.y;p[2]=spawn.z-l.point.z;p[3]=l.light.outer;
  c[0]=l.light.colour.x*l.light.intensity;c[1]=l.light.colour.y*l.light.intensity;c[2]=l.light.colour.z*l.light.intensity;c[3]=l.light.inner;
 }
}
void MapVisual::draw(const XrMatrix4x4f& vp,XrVector3f eye,const MapEnvironment& fog,bool cull,
                     const JetSurfacePoses* jetPoses){
 stats={};std::array<bool,FarTerrain+1> initialized{};
 glActiveTexture(GL_TEXTURE15);glBindSampler(15,0);glBindTexture(GL_TEXTURE_2D,shadowReady?shadows.depth:white);
 auto initializeView=[&](const Locations& at){
 glUniform1i(at.lightCount,video.dynamicLights?lightCount:0);glUniform4fv(at.lightPosition,lightCount,lightPositions.data());glUniform4fv(at.lightColour,lightCount,lightColours.data());
 glUniform1i(at.shadowQuality,shadowReady?video.shadows:0);glUniformMatrix4fv(at.shadowMatrix,1,GL_FALSE,shadows.matrix.m);
 glUniformMatrix4fv(at.vp,1,GL_FALSE,vp.m);glUniform3f(at.eye,eye.x,eye.y,eye.z);
 fog.storedFog().apply(at.fogColor,at.fogRange);
 glUniform1i(at.lighting,video.lighting);glUniform1i(at.terrain,video.terrain);
 glUniform4f(at.farTiling,env.farTiling[0],env.farTiling[1],video.terrain==1?env.lowTop:env.farTiling[2],env.farTiling[3]);
 };
 glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);
 std::array<GLuint,14> bound{},boundSampler{};bound.fill(~0u);boundSampler.fill(~0u);
 auto bind=[&](int unit,int texture,GLuint fallback,int sampler){
  GLuint id=texture<0?fallback:textures.at(texture).id;
  if(bound[unit]!=id){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,id);bound[unit]=id;}
  if(boundSampler[unit]!=samplers[sampler]){glBindSampler(unit,samplers[sampler]);boundSampler[unit]=samplers[sampler];}
 };
 bind(7,env.lowTexture,white,0);for(int j=0;j<6;j++)bind(8+j,env.materials[j].texture,white,0);
 glBindBufferBase(GL_UNIFORM_BUFFER,0,groundSizes);
 glActiveTexture(GL_TEXTURE14);glBindSampler(14,0);glBindTexture(GL_TEXTURE_2D_ARRAY,groundLight);
 struct Draw {const Object* obj;const Model* m;const Range* part;float dist;int layer;};
 std::vector<Draw> draws;draws.reserve(objects.size());
 auto gather=[&](const Object& o,bool rotor){
  bool skyMesh=models[o.data.meshes[0]].parts[0].mode==Sky;
  Vec3f c{o.center.x-spawn.x,o.center.y-spawn.y,spawn.z-o.center.z};
  if(cull&&!skyMesh&&outside(vp,c,o.extent)){++stats.culled;return;}
  float dx=c.x-eye.x,dy=c.y-eye.y,dz=c.z-eye.z,dist=std::sqrt(dx*dx+dy*dy+dz*dz);
  float radius=std::max({o.extent.x,o.extent.y,o.extent.z,.1f});
  const float factor=float(video.geometry+1)*2.5f;
  int lod=dist<radius*factor?0:dist<radius*factor*2?1:2;auto& m=models[o.data.meshes[lod]];++stats.lods[lod];
  for(auto& part:m.parts){int layer=part.mode==Sky?0:part.mode==Road?2:part.blend?3:1;draws.push_back({&o,&m,&part,dist,layer});if(rotor)stats.rotorTriangles+=part.count/3;}
 };
 for(const auto& object:objects)gather(object,false);
 for(const auto& entry:rotors)gather(entry.second.object,true);
 std::stable_sort(draws.begin(),draws.end(),[](const Draw& a,const Draw& b){
  if(a.layer!=b.layer)return a.layer<b.layer;
  if(a.layer==3)return a.dist>b.dist;
  if(a.layer==2)return false; // Original road priority and file order.
  if(a.part->mode!=b.part->mode)return a.part->mode<b.part->mode;
  return a.part->texture<b.part->texture;
 });
 int layer=-1,currentProgram=-1;for(auto& call:draws){const auto& o=call.obj->data;const auto& part=*call.part;auto& t=part.texture;
  auto& program=programs[part.mode];auto& at=program.at;
  if(currentProgram!=part.mode){glUseProgram(program.id);currentProgram=part.mode;
   if(!initialized[part.mode]){initializeView(at);initialized[part.mode]=true;}
  }
  if(call.layer!=layer){layer=call.layer;glDepthMask(layer==1?GL_TRUE:GL_FALSE);
   if(layer>=2)glEnable(GL_BLEND);else glDisable(GL_BLEND);
   if(layer==2){glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-1);}else glDisable(GL_POLYGON_OFFSET_FILL);
  }
  if(layer>=2){
   const GLenum destination=part.blend==AdditiveGlow?GL_ONE:GL_ONE_MINUS_SRC_ALPHA;
   glBlendFuncSeparate(GL_SRC_ALPHA,destination,GL_ZERO,GL_ONE);
  }
  if(call.m->trackUvBuffer){
   static constexpr TrackUvPalette identity{};
   const auto& palette=call.obj->trackUvs?*call.obj->trackUvs:identity;
   static_assert(sizeof(TrackUvMatrix)==6*sizeof(float));
   glUniformMatrix3x2fv(at.trackUv,8,GL_FALSE,&palette.front().xx);
  }
  auto transform=o.matrix;
  if(jetPoses && call.obj->spawner && !call.m->movingParts.empty()){
   const int partId=call.m->movingParts[call.part-call.m->parts.data()];
   if(partId>=0){
    auto pose=jetPoses->find({*call.obj->spawner,partId});
    if(pose!=jetPoses->end())transform=transform*pose->second;
   }
  }
  if(part.mode==Sky)transform=obf2::rotationY(env.skyRotation*.01745329252f);
  glUniformMatrix4fv(at.model,1,GL_FALSE,transform.m);glUniform1i(at.cutout,part.cutout);glUniform1i(at.transparent,part.blend);
  glUniform1i(at.normalUv,t[4]>=0?part.normalUV:0);glUniform1i(at.hasDetail,t[1]>=0);glUniform1f(at.roadMix,o.roadMix);
  glUniform1i(at.hasLight,call.m->lightUv&&o.lightmap>=0);glUniform4fv(at.atlas,1,o.atlas);
  bool tile=part.mode==Terrain||part.mode==FarTerrain;
  bind(0,t[0],white,tile||part.mode==Sky?1:part.mode==Road?3:0);bind(1,t[1],white,tile?1:0);
  bind(2,t[2],tile?black:white,tile?1:0);bind(3,t[3],black,tile?1:0);
  bind(4,t[4],black,tile?1:2);bind(5,t[5],black,2);bind(6,o.lightmap,white,1);
  if(part.mode==Water && water.ready()){
   water.bind(waterTime,at.waterPhase,samplers[0],samplers[1]);bound[0]=bound[1]=~0u;boundSampler[0]=boundSampler[1]=boundSampler[6]=~0u;
  }
  glBindVertexArray(call.m->vao);glDrawElements(GL_TRIANGLES,part.count,GL_UNSIGNED_INT,reinterpret_cast<void*>(size_t(part.first)*4));
  ++stats.draws;stats.triangles+=part.count/3;
 }
 for(int i=0;i<15;i++)glBindSampler(i,0);glActiveTexture(GL_TEXTURE0);glBindVertexArray(0);glDepthMask(GL_TRUE);glDepthFunc(GL_LESS);glDisable(GL_BLEND);glDisable(GL_POLYGON_OFFSET_FILL);
}
void MapVisual::destroy(){
 growth.destroy();water.destroy();particles.destroy();shadows.destroy();
 for(auto& m:models){glDeleteVertexArrays(1,&m.vao);glDeleteBuffers(1,&m.vbo);glDeleteBuffers(1,&m.ibo);glDeleteBuffers(1,&m.trackUvBuffer);}
 for(auto& t:textures)glDeleteTextures(1,&t.id);
 glDeleteTextures(1,&white);glDeleteTextures(1,&black);glDeleteTextures(1,&groundLight);glDeleteBuffers(1,&groundSizes);glDeleteSamplers(4,samplers);for(auto& program:programs)glDeleteProgram(program.id);
}
