#include <algorithm>
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <unordered_map>
#include "map_asset.h"
#include "track_uv_motion.h"
#include "driver_rig.h"
#include "mesh_particle.h"
#include "jet_gear_tree.h"
#include "obf2/conscript/interpreter.h"
#include "particle_template_read.h"
#include "obf2/core/path.h"
#include "obf2/app/scene_build.h"
#include "obf2/session/remote_world.h"
#include "obf2/game/object_mesh.h"
#include "obf2/game/scene.h"
#include "obf2/level/gameplay.h"
#include "obf2/mesh/material.h"
using namespace obf2;
using namespace questmap;
namespace {
template<class T> void put(std::ostream& out,const T& v){out.write(reinterpret_cast<const char*>(&v),sizeof(v));}
template<class T> void array(std::ostream& out,const std::vector<T>& v){
 put(out,uint32_t(v.size()));out.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(T));
}
struct Textures {
 FileSystem& fs;
 std::vector<std::string> names;
 std::unordered_map<std::string,int> ids;
 std::set<std::string> missing;
 int get(std::string path){
  if(path.empty()||path[0]=='#')return -1;
  path=normalizeAssetPath(path);
  if(path.ends_with(".tga"))path.replace(path.size()-4,4,".dds");
  if(!path.ends_with(".dds"))path+=".dds";
  if(!fs.exists(path))path=joinAssetPath("objects",path);
  if(!fs.exists(path)){missing.insert(path);return -1;}
  if(auto it=ids.find(path);it!=ids.end())return it->second;
  int id=int(names.size());names.push_back(path);ids[path]=id;return id;
 }
};
struct Model {mesh::RenderMesh geometry;std::vector<Range> ranges;std::vector<uint8_t> uvChannels;};
std::vector<uint8_t> bundledUvChannels(const mesh::Mesh& mesh,int geometry,int lod){
 const auto attribute=std::find_if(mesh.attributes.begin(),mesh.attributes.end(),[](const auto& entry){
  return entry.flag==0 && entry.usage==2 && entry.vartype==4;
 });
 if(attribute==mesh.attributes.end() || attribute->offset+4>mesh.vertexStride)
  throw std::runtime_error("Missing bundled-mesh palette attribute");
 const auto* bytes=reinterpret_cast<const uint8_t*>(mesh.vertexData.data());
 std::vector<uint8_t> result;
 bool animated=false;
 for(const auto& material:mesh.geometries.at(geometry).lods.at(lod).materials){
  const auto technique=normalizeAssetPath(material.technique);
  const bool usesPalette=technique=="animateduvcolormapgloss" || technique=="animateduvalpha_testcolormapgloss";
  for(uint32_t i=0;i<material.indexCount;++i){
   const size_t index=material.vertexStart+size_t(mesh.indices.at(material.indexStart+i));
   if(index>=mesh.vertexCount)throw std::runtime_error("Invalid bundled-mesh vertex index");
   const uint8_t slot=usesPalette?bytes[index*mesh.vertexStride+attribute->offset+3]:0;
   if(slot>=8)throw std::runtime_error("Invalid authored vehicle UV palette index");
   result.push_back(slot);
   animated|=slot!=0;
  }
 }
 return animated?result:std::vector<uint8_t>{};
}
struct SpawnerModels {
 std::array<int32_t,3> exterior{};
 int32_t driver=-1;
 std::vector<std::pair<std::string,RotorModels>> rotors;
};
int seatGeometrySetting(const game::ObjectTemplate& seat,const char* key){
 const auto* setting=seat.property(key);
 if(!setting)return 0;
 auto value=setting->asInt();
 if(!value || *value<0)throw std::runtime_error(seat.name+": invalid "+key);
 return *value;
}
struct Export {
 Textures tex;
 std::vector<Model> models;
 std::vector<Instance> instances;
 std::map<std::string,std::pair<int,int>> particleMeshPaths;
 std::vector<ParticleMeshSurface> particleGeometry;
 std::vector<MeshLayer> meshLayers;
 std::vector<PlacedBoxEmitter> boxes;
 std::vector<PlacedStandardEmitter> standards;
 std::vector<StandardSpriteForces> standardForces;
 std::vector<StandardSpriteDirection> standardDirections;
 int add(mesh::RenderMesh&& m,Surface type,const std::vector<uint8_t>& sourceUv={}){
  if(!sourceUv.empty() && sourceUv.size()!=m.indices.size())
   throw std::runtime_error("Bundled-mesh UV index order mismatch");
  mesh::compactVertices(m);
  Model result;
  if(!sourceUv.empty()){
   result.uvChannels.resize(m.vertices.size());
   for(size_t i=0;i<sourceUv.size();++i)result.uvChannels.at(m.indices[i])=sourceUv[i];
  }
  for(auto& r:m.ranges){
   if(!r.indexCount)continue;
   Range part;part.first=r.indexStart;part.count=r.indexCount;part.mode=r.leaf?Leaf:type;
   part.cutout=mesh::materialAlphaTest(r.technique,r.alphaMode)||r.leaf;
   part.blend=type==Water||mesh::materialAlphaBlend(r.technique,r.alphaMode)?AlphaBlend:Opaque;
   if(normalizeAssetPath(r.technique)=="alpha_one")part.blend=AdditiveGlow;
   auto texture=[&](int i){return i>=0&&i<int(r.maps.size())?tex.get(r.maps[i]):-1;};
   if(type==Terrain||type==Road||type==Sky||type==FarTerrain){
    for(int i=0;i<std::min<int>(5,r.maps.size());i++)part.texture[i]=texture(i);
   }else if(type!=Water){
    auto layout=mesh::materialLayout(r.technique);
    // Bundled and skinned effects put the colour map in slot zero.
    part.texture[0]=texture(layout.count?layout.base:0);
    part.texture[1]=texture(layout.detail);part.texture[2]=texture(layout.dirt);
    part.texture[3]=texture(layout.crack);
    part.texture[4]=texture(layout.normalBase>=0?layout.normalBase:layout.normalDetail);
    part.normalUV=layout.normalBase>=0?1:2;
    part.texture[5]=texture(layout.normalCrack);
   }
   result.ranges.push_back(part);
  }
  if(result.ranges.empty()||m.vertices.empty())return -1;
  result.geometry=std::move(m);models.push_back(std::move(result));return int(models.size()-1);
 }
 void fixed(mesh::RenderMesh m,Surface type,Mat4 matrix=Mat4::identity(),float blend=1){
  Instance i;int id=add(std::move(m),type);if(id<0)return;
  std::fill_n(i.meshes,3,id);i.matrix=matrix;i.roadMix=blend;instances.push_back(i);
 }
};
#include "map_rotors.inc"
#include "map_wings.inc"
#include "map_terrain.inc"
#include "map_emitters.inc"
}
int main(int argc,char** argv)try{
 if(argc!=8)throw std::runtime_error("map_export MOD LEVEL DEST COVERAGE TEXTURE_INVENTORY ORIGIN_XZ VIEW_DISTANCE");
 std::string error;const std::filesystem::path mod=argv[1];const std::string name=argv[2];
 FileSystem fs;
 for(const char* prefix:{"Common","Objects","Booster"})for(const char* suffix:{"_server.zip","_client.zip"}){
  auto p=mod/(std::string(prefix)+suffix);
  if(std::filesystem::exists(p)&&!fs.mountArchive(p,std::string(prefix)=="Booster"?"Objects":prefix,&error))throw std::runtime_error(error);
 }
 // Level archives also carry global-path overrides such as Common/Terrain and Objects/StaticObjects.
 for(const char* archive:{"server.zip","client.zip"})
  if(!fs.mountArchive(mod/"Levels"/name/archive,"",&error))throw std::runtime_error(error);
 if(!level::mountLevel(fs,mod,name,&error))throw std::runtime_error(error);
 auto level=level::loadLevel(fs,name,&error);if(!level)throw std::runtime_error(error);
 auto& l=*level;auto registry=session::buildRegistry(fs);Export e{{fs}};
 std::vector<Emitter> emitters;
 std::vector<StationaryPlane> planes;
 std::vector<ParticleLayerLighting> particleLayerLighting;
 Environment env;const auto& light=l.lighting;const auto& t=l.terrain;
 env.sun=light.staticSunColor;env.sky=light.staticSkyColor;env.specular=light.staticSpecularColor;
 env.direction=light.sunDirection;env.point=light.singlePointColor;env.treeSun=light.treeSunColor;
 env.treeAmbient=light.treeAmbientColor;env.terrainSun=t.terrainSunColor;env.terrainSky=t.terrainSkyColor;env.water=t.waterColor;
 env.skyRotation=l.sky.domeRotation;env.patchWidth=t.patchSize*l.primary.scale.x;
 env.farTiling[0]=t.farSideTiling[0];env.farTiling[1]=t.farSideTiling[1];env.farTiling[2]=t.farTopTilingHi;
 env.farTiling[3]=t.farYOffset;env.lowTop=t.farTopTilingLow;env.lowTexture=e.tex.get(level::lowDetailTexturePath(l,fs));
 if(t.materials.empty()||t.materials.size()>6)throw std::runtime_error("Unsupported number of compiled terrain materials: "+std::to_string(t.materials.size()));
 for(size_t j=0;j<t.materials.size();j++){auto& a=env.materials[j];const auto& m=t.materials[j];a.texture=e.tex.get(m.texture);
  a.triplanar=m.triPlanar;a.tiling[0]=m.sideTilingX;a.tiling[1]=m.sideTilingY;a.tiling[2]=m.topTiling;a.tiling[3]=m.yOffset;
  if(a.texture<0)throw std::runtime_error("Missing terrain material "+m.texture);}
 auto patches=level::buildTerrainPatches(l,fs);
 int grid=(l.primary.size-1)/t.patchSize;
 std::vector<int32_t> groundLights(size_t(grid)*grid,-1);
 for(auto& patch:patches){
  groundLights[patch.row*grid+patch.column]=e.tex.get(patch.lightmap);
  tileGrid(e,patch.geometry,t.patchSize,Terrain,32);
 }
 int secondary=surroundingTerrain(e,l,name);
 for(auto& r:l.roads)e.fixed(std::move(r.geometry),Road,translation(r.position),r.blendFactor);
 e.fixed(level::buildWaterPlane(l),Water);
 auto sky=level::buildSkyDome(l,fs);if(!sky)throw std::runtime_error("Missing original sky dome");e.fixed(std::move(*sky),Sky);
 auto baked=level::ObjectLightmaps::load(fs,name);
 std::unordered_map<std::string,std::array<int32_t,3>> variants;
 std::set<std::string> visible,missing;
 size_t trees=0,mapped=0,statics=0;
 for(const auto& object:l.objects){
  auto transform=object.hasTransform?object.transform:translation(object.position)*rotationYawPitchRoll(object.rotation.x,object.rotation.y,object.rotation.z);
  addEmitters(e,registry,object.templateName,transform,emitters,particleLayerLighting,planes,light.defaultEffectLightAffectionFactor);
  auto it=variants.find(object.templateName);
  if(it==variants.end()){
   std::array<int32_t,3> v{-1,-1,-1};
   for(int j=0;j<3;j++){
    auto m=game::buildObjectMesh(fs,registry,object.templateName,-1,j,false);
    if(m&&!m->indices.empty())v[j]=e.add(std::move(*m),Static);
    if(v[j]<0 && j)v[j]=v[j-1];
    if(v[0]<0)break;
   }
   it=variants.emplace(object.templateName,v).first;
  }
  if(it->second[0]<0){missing.insert(object.templateName);continue;}
  Instance i;std::copy_n(it->second.begin(),3,i.meshes);
  i.matrix=object.hasTransform?object.transform:translation(object.position)*rotationYawPitchRoll(object.rotation.x,object.rotation.y,object.rotation.z);
  if(const auto* a=baked.find(object.templateName,object.position);a&&e.models[i.meshes[0]].geometry.hasLightmapUv){
   i.lightmap=e.tex.get(baked.atlasPath(a->atlas));i.atlas[0]=a->scaleU;i.atlas[1]=a->scaleV;i.atlas[2]=a->offsetU;i.atlas[3]=a->offsetV;
   if(i.lightmap>=0)++mapped;
  }
  visible.insert(normalizeAssetPath(object.templateName));e.instances.push_back(i);if(object.isOvergrowth)++trees;else ++statics;
 }
 // Export both sides of every placed spawner. A round can gain control of a
 // site whose other faction uses an entirely different vehicle.
 std::map<std::string,SpawnerModels> assetModels;
 std::vector<WingSpan> wingSpans;
 auto gameplay=level::loadGameplayObjects(fs,name,"sp1",16,&error);
 if(!gameplay)throw std::runtime_error(error);
 for(const auto& site:gameplay->spawners)for(const auto& [side,original]:site.templateByTeam){
  const auto key=normalizeAssetPath(original);
  if(assetModels.contains(key) || key.empty())continue;
  const auto* root=registry.find(key);
  if(!root)throw std::runtime_error("Unknown spawner asset "+key);
  const auto path=game::resolveGeometryPath(fs,root->file,std::string(root->text("geometry")),&registry);
  int exterior=-1,driverGeometry=-1,driverLod=0;
  std::optional<mesh::Mesh> trackSource;
  if(!path.empty()){
   auto data=fs.read(path);auto kind=mesh::kindFromExtension(assetExtension(path));
   if(!data||!kind)throw std::runtime_error("Unreadable spawner asset "+path);
   auto parsed=mesh::load(*data,*kind,&error);
   if(!parsed)throw std::runtime_error(path+": "+error);
   exterior=int(game::pickGeometry(*parsed,0));
   if(normalizeAssetPath(root->className)=="playercontrolobject" && root->property("setSoldierExitLocation")){
    driverGeometry=seatGeometrySetting(*root,"cockpitSubGeom");
    driverLod=seatGeometrySetting(*root,"cockpitLod");
    if(const auto rig=loadDriverRig(registry,key);rig && rig->camera){
     driverGeometry=rig->cockpit.geometry;
     driverLod=rig->cockpit.lod;
    }
    if(size_t(driverGeometry)>=parsed->geometries.size() ||
       size_t(driverLod)>=parsed->geometries[driverGeometry].lods.size())
     throw std::runtime_error(key+": authored cockpit geometry or LOD is missing");
   }
   if(hasVerifiedTrackUvs(key))trackSource=std::move(*parsed);
  }
  SpawnerModels models;
  auto& lods=models.exterior;
  for(int lod=0;lod<3;lod++){
   auto geometry=game::buildObjectMesh(fs,registry,key,exterior,lod,false);
   int id=geometry?e.add(std::move(*geometry),Static,trackSource?bundledUvChannels(*trackSource,exterior,lod):std::vector<uint8_t>{}):-1;
   if(id<0 && lod==0)throw std::runtime_error("Missing exterior geometry: "+key);
   lods[lod]=id>=0?id:lods[lod-1];
  }
  if(driverGeometry>=0){
   if(driverGeometry==exterior && driverLod<int(lods.size()))models.driver=lods[driverLod];
   else{
    auto cockpit=game::buildObjectMesh(fs,registry,key,driverGeometry,driverLod,false);
    if(cockpit)models.driver=e.add(std::move(*cockpit),Static,trackSource?bundledUvChannels(*trackSource,driverGeometry,driverLod):std::vector<uint8_t>{});
   }
   if(models.driver<0)throw std::runtime_error(key+": cockpit geometry contains no drawable ranges");
   std::cout<<"COCKPIT "<<key<<" geom="<<driverGeometry<<" lod="<<driverLod
            <<" model="<<models.driver<<" triangles="<<e.models[models.driver].geometry.indices.size()/3<<"\n";
  }
  models.rotors=exportRotors(fs,registry,key,e);
  exportVehiclePartSpans(wingSpans,registry,*root,models,e);
  assetModels.emplace(key,models);
  std::cout<<"EXTERIOR "<<key<<" geom="<<exterior<<" triangles="<<e.models[lods[0]].geometry.indices.size()/3<<"\n";
 }
 std::ofstream out(argv[3],std::ios::binary);out.exceptions(std::ios::badbit|std::ios::failbit);
 const bool sortedEmitters=std::any_of(emitters.begin(),emitters.end(),[](const Emitter& e){return !e.additive;});
 ParticleSceneLighting particleSceneLighting;
 {
  particleSceneLighting.sun=light.effectSunColor;particleSceneLighting.shadow=light.effectShadowColor;
  con::Interpreter sky(fs,[&](const con::Command& c){
   if(c.lowerPath!="hemimapmanager.setbasehemimap")return;
   auto center=c.argVec3(1);if(!center)throw std::runtime_error("Missing effect hemisphere map center");
   particleSceneLighting.center={center->x,center->y,center->z};
   particleSceneLighting.hemisphereTexture=e.tex.get(std::string(c.argStr(0)));
   particleSceneLighting.width=c.argFloat(2).value_or(0);
   particleSceneLighting.altitude=c.argFloat(3).value_or(500);
  });
  sky.runFile("Levels/"+name+"/Sky.con");
 }
 const bool hasParticleLighting=particleSceneLighting.width>0 && particleSceneLighting.hemisphereTexture>=0;
 if(sortedEmitters && !hasParticleLighting)throw std::runtime_error("Missing original effect hemisphere map on "+name);
 const bool hasRotors=std::any_of(assetModels.begin(),assetModels.end(),
   [](const auto& entry){return !entry.second.rotors.empty();});
 const bool hasTrackUvs=std::any_of(e.models.begin(),e.models.end(),[](const Model& model){return !model.uvChannels.empty();});
 const unsigned version=!e.standardDirections.empty()?17:hasTrackUvs?16:!e.boxes.empty()?13:!e.meshLayers.empty()?12:!planes.empty()?11:!wingSpans.empty()?10:hasParticleLighting?9:hasRotors?8:7;
 out.write("BFQ1",4);put(out,uint32_t(version));put(out,uint32_t(e.tex.names.size()));put(out,uint32_t(e.models.size()));
 put(out,uint32_t(l.primary.size));put(out,l.primary.scale.x);
 std::string anchor=argv[6];auto split=anchor.find(',');if(split==anchor.npos)throw std::runtime_error("Expected x,z");
 float x=std::stof(anchor.substr(0,split)),z=std::stof(anchor.substr(split+1));const int ix=int(x/l.primary.scale.x+l.halfExtent()),iz=int(z/l.primary.scale.z+l.halfExtent());
 float a=x/l.primary.scale.x+l.halfExtent()-ix,b=z/l.primary.scale.z+l.halfExtent()-iz;
 float y=(1-b)*((1-a)*l.heightAt(ix,iz)+a*l.heightAt(ix+1,iz))+b*((1-a)*l.heightAt(ix,iz+1)+a*l.heightAt(ix+1,iz+1));
 put(out,Vec3f{x,y,z});put(out,std::stof(argv[7]));put(out,t.fogColor);put(out,t.fogStart);put(out,t.fogEnd);put(out,t.fogBase);put(out,t.fogFloor);
 out.write(reinterpret_cast<const char*>(l.heights.data()),l.heights.size()*4);put(out,env);array(out,groundLights);
 std::ofstream inventory(argv[5]);uint64_t textureBytes=0;
 for(auto& path:e.tex.names){auto bytes=fs.read(path);if(!bytes)throw std::runtime_error(path);
  textureBytes+=bytes->size();array(out,*bytes);inventory<<path<<'\n';}
 for(auto& m:e.models){
  const uint32_t flags=uint32_t(m.geometry.hasLightmapUv)|(m.uvChannels.empty()?0u:2u);
  put(out,flags);array(out,m.geometry.vertices);array(out,m.geometry.indices);array(out,m.ranges);
  if(!m.uvChannels.empty())array(out,m.uvChannels);
 }
 array(out,e.instances);array(out,emitters);
 put(out,uint32_t(assetModels.size()));
 for(const auto& [key,models]:assetModels){
  put(out,uint32_t(key.size()));out.write(key.data(),key.size());put(out,models.exterior);put(out,models.driver);
 }
 if(version>=8){
  uint32_t count=0;for(const auto& entry:assetModels)count+=uint32_t(entry.second.rotors.size());
  put(out,count);
  for(const auto& [key,models]:assetModels)for(const auto& [engine,rig]:models.rotors){
   put(out,uint32_t(key.size()));out.write(key.data(),key.size());
   put(out,uint32_t(engine.size()));out.write(engine.data(),engine.size());put(out,rig);
  }
 }
 if(version>=10)put(out,uint32_t(hasParticleLighting));
 if(hasParticleLighting){
  put(out,particleSceneLighting);array(out,particleLayerLighting);
 }
 if(version>=10)array(out,wingSpans);
 if(version>=11)array(out,planes);
 if(version>=12){
  put(out,uint32_t(e.particleGeometry.size()));
  for(const auto& m:e.particleGeometry){array(out,m.vertices);array(out,m.indices);}
  array(out,e.meshLayers);
 }
 if(version>=13)array(out,e.boxes);
 if(version>=14)array(out,e.standards);
 if(version>=15){
  // WindManager starts with zero speed and a world-space +Z direction.
  float windSpeed=0;
  Vec3f windDirection{0,0,1};
  con::Interpreter wind(fs,[&](const con::Command& c){
   if(c.lowerPath=="windmanager.globalwindspeed")windSpeed=c.argFloat(0).value_or(windSpeed);
   if(c.lowerPath=="windmanager.globalwinddirection"){
    if(const auto v=c.argVec3(0))windDirection={v->x,v->y,v->z};
   }
  });
  wind.runFile("Levels/"+name+"/Init.con");
  put(out,windDirection*windSpeed);
  array(out,e.standardForces);
 }
 if(version>=17)array(out,e.standardDirections);
 out.close();
 std::ofstream coverage(argv[4]);coverage<<"BF2QUEST_MAP_COVERAGE 1 "<<name<<'\n';for(auto& s:visible)coverage<<s<<'\n';
 std::cout<<"MAP "<<name<<" terrainPatches="<<patches.size()<<" secondaryTiles="<<secondary<<" emitters="<<emitters.size()<<" standardRadiusEmitters="<<e.standards.size()<<" boxEmitters="<<e.boxes.size()<<" planarEmitters="<<planes.size()<<" meshEmitters="<<e.meshLayers.size()<<" particleMeshes="<<e.particleGeometry.size()<<" roads="<<l.roads.size()<<" trees="<<trees<<" statics="<<statics<<" lightmapped="<<mapped<<" instances="<<e.instances.size()<<" meshes="<<e.models.size()<<" textures="<<e.tex.names.size()<<" ddsBytes="<<textureBytes<<" missingTextures="<<e.tex.missing.size()<<"\n";
 for(auto& s:e.tex.missing)std::cout<<"MISSING TEXTURE "<<s<<'\n';for(auto& s:missing)std::cout<<"NO GEOMETRY "<<s<<'\n';
 return 0;
}catch(const std::exception& e){std::cerr<<"Map import failed: "<<e.what()<<'\n';return 1;}
