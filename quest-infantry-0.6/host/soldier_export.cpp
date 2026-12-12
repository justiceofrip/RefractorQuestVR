// Bake a small, interpolatable animation cache from the owner's actual BF2
// models, skeleton and animation graph. No guessed replacement soldier mesh.
#include <filesystem>
#include <fstream>
#include <map>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <array>
#include <stdexcept>
#include "obf2/session/remote_world.h"
#include "obf2/game/soldier_model.h"
#include "obf2/game/object_mesh.h"
#include "obf2/mesh/skinning.h"
#include "obf2/anim/player.h"
using namespace obf2;
template<class T> void put(std::ostream& out,const T& v){out.write((const char*)&v,sizeof(v));}
void text(std::ostream& out,const std::string& s){put(out,uint32_t(s.size()));out.write(s.data(),s.size());}
#include "soldier_hit_export.h"
#include "animation_value_checks.h"
int main(int argc,char** argv)try{
 if(argc==4 && std::string_view(argv[1])=="--stock-gait")return checkAnimationValueHolders(argv[2],argv[3]);
 if(argc!=3&&argc!=4)throw std::runtime_error("soldier_export MOD_DIRECTORY OUTPUT_DIRECTORY");
 const std::filesystem::path mod=argv[1],out=argv[2];std::filesystem::create_directories(out);
 FileSystem fs;std::string error;
 for(auto name:{"Objects_server.zip","Objects_client.zip"})if(!fs.mountArchive(mod/name,"Objects",&error))throw std::runtime_error(error);
 auto registry=session::buildRegistry(fs);
 const std::string side=argc==4?argv[3]:"mec";
 if(side!="us"&&side!="mec"&&side!="ch"&&side!="eu")throw std::runtime_error("Unknown army");
 const auto light=side=="eu"?"eu_soldier":side+"_light_soldier";
 auto model=game::soldierModel(registry,light,side+"_medic");
 if(!model||!model->kit||!model->weapon)throw std::runtime_error("Original soldier mesh, kit, or weapon could not be resolved");
 auto load=[&](const game::SoldierPart& part){
  auto path=game::resolveGeometryPath(fs,part.templateFile,part.geometryName,&registry);
  auto m=game::loadMesh(fs,path,part.geometry,0,false);
  if(!m)throw std::runtime_error("Missing mesh: "+path);mesh::compactVertices(*m);return *m;
 };
 auto bind=load(model->body);mesh::appendSkinned(bind,load(*model->kit));auto weapon=load(*model->weapon);
 mesh::bindPartsToBones(weapon);mesh::appendSkinned(bind,weapon);mesh::compactVertices(bind);
 auto bytes=fs.read(model->skeleton3p);auto skeleton=bytes?mesh::loadSkeleton(*bytes,&error):std::nullopt;
 auto legs=anim::System::load(fs,model->animationSystem3p,&error);
 auto upper=anim::System::load(fs,model->weaponAnimationSystem3p,&error);
 if(!skeleton||!legs||!upper)throw std::runtime_error("Skeleton/animation system missing: "+error);
 std::vector<SoldierHitExport> hitProfiles;
 for(const auto& body:{light,side+"_heavy_soldier"})hitProfiles.emplace_back(registry,*skeleton,body);
 std::map<std::string,mesh::BoneAnimation> clips;
 auto clip=[&](const std::string& path)->const mesh::BoneAnimation&{
  auto it=clips.find(path);if(it==clips.end()){auto b=fs.read(path);auto c=b?mesh::loadBoneAnimation(*b,&error):std::nullopt;
   if(!c)throw std::runtime_error("Clip missing: "+path+" "+error);it=clips.emplace(path,std::move(*c)).first;
  }return it->second;
 };
 auto transitionClip=[&](const anim::System& graph,const std::string& script){
  const auto& down=graph.bundles().at("stilltoprone");
  const auto& up=graph.bundles().at("pronetostill");
  bool inReverse=false,backward=false;
  con::Interpreter source(fs,[&](const con::Command& command){
   if(command.lowerPath=="animationsystem.createbundle")inReverse=normalizeAssetPath(command.argStr(0))=="pronetostill";
   if(inReverse && command.lowerPath=="animationbundle.playbackward")backward=command.argBool(0).value_or(false);
  });
  // The blend from the previous movement is a graph property. It does not
  // change the keyed clip that this exporter samples in both directions.
  if(!source.runFile(script) || !backward || down.looping || up.looping || down.animations.size()!=1 ||
     up.animations!=down.animations)throw std::runtime_error("Unsupported prone transition in "+script);
  return std::pair{down.animations.front(),up.fadeInTime};
 };
 auto [lowerPath,reverseFade]=transitionClip(*legs,model->animationSystem3p);
 auto [upperPath,upperFade]=transitionClip(*upper,model->weaponAnimationSystem3p);
 const auto& lowerProne=clip(lowerPath);
 const auto& upperProne=clip(upperPath);
 const auto transitionFrames=lowerProne.frameCount;
 if(transitionFrames<2 || transitionFrames>120 || upperProne.frameCount!=transitionFrames || upperFade!=reverseFade)
  throw std::runtime_error("Inconsistent native prone transition clocks");
 const std::array<std::string,4> directionNames{"forwardtoprone","backwardtoprone","lefttoprone","righttoprone"};
 std::array<std::string,4> directionPaths;
 std::array<float,4> directionFades{};
 unsigned extraFrames=transitionFrames;
 for(unsigned i=0;i<directionNames.size();++i){
  const auto& bundle=upper->bundles().at(directionNames[i]);
  if(bundle.looping || bundle.animations.size()!=1)throw std::runtime_error("Invalid moving prone bundle");
  directionPaths[i]=bundle.animations.front();directionFades[i]=bundle.fadeInTime;
  const auto& movement=clip(directionPaths[i]);
  for(auto bone:lowerProne.boneIds)
   if(std::find(movement.boneIds.begin(),movement.boneIds.end(),bone)==movement.boneIds.end())
    throw std::runtime_error("The directional prone clip does not key the full lower body");
  extraFrames+=movement.frameCount;
 }
 auto writeTransitions=[&](std::ostream& stream){
  put(stream,transitionFrames);put(stream,reverseFade);
  for(unsigned i=0;i<directionPaths.size();++i){put(stream,uint32_t(clip(directionPaths[i]).frameCount));put(stream,directionFades[i]);}
 };
 std::ofstream file(out/"soldier.raw",std::ios::binary),report(out/"soldier-source.txt");
 file.write("BQA4",4);const uint32_t frames=48;put(file,uint32_t(bind.vertices.size()));put(file,uint32_t(bind.indices.size()));put(file,uint32_t(bind.ranges.size()));put(file,frames*6+extraFrames);put(file,mesh::kAnimationFramesPerSecond);
 // Idle period in seconds, then forward stride length in metres, for each stance.
 std::array<float,6> cycles{};
 auto cycleHeader=file.tellp();for(float period:cycles)put(file,period);
 writeTransitions(file);
 file.write((const char*)bind.indices.data(),bind.indices.size()*4);
 for(auto& r:bind.ranges){put(file,r.indexStart);put(file,r.indexCount);std::string diffuse;
  for(auto& p:r.maps)if(p.find("_c.")!=std::string::npos||p.find("_c")+2==p.size()){diffuse=p;break;}
  if(diffuse.empty()&&!r.maps.empty())diffuse=r.maps.front();if(diffuse.empty())throw std::runtime_error("Missing diffuse texture");
  text(file,diffuse);report<<"texture "<<diffuse<<'\n';
 }
 const auto* crawl=legs->holderForBundle("prone_move");
 if(!crawl || !(crawl->extra>0 && crawl->contains(crawl->extra)))throw std::runtime_error("Missing native prone movement range");
 const std::array<float,3> sampleSpeeds{1.5f,1.5f,crawl->extra};
 auto writePose=[&](const std::vector<mesh::PoseStage>& stages){
  if(stages.empty())throw std::runtime_error("No original soldier animation selected");
  auto pose=mesh::poseSkeleton(*skeleton,stages);
  for(auto& profile:hitProfiles)profile.sample(pose);
  mesh::RenderMesh posed;mesh::skinMesh(bind,pose,posed);
  std::vector<float> v;v.reserve(bind.vertices.size()*8);
  if(posed.vertices.size()!=bind.vertices.size())throw std::runtime_error("Skinning produced no vertices");
  for(auto& p:posed.vertices){float values[]={p.position.x,p.position.y,-p.position.z,p.normal.x,p.normal.y,-p.normal.z,p.uv[0],p.uv[1]};for(float x:values){if(!std::isfinite(x))throw std::runtime_error("Invalid posed vertex");v.push_back(x);}}
  file.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(float));
 };
 for(unsigned sequence=0;sequence<6;sequence++){
 const unsigned movement=sequence%2,stance=sequence/2;
 anim::Player lp,up;auto duration=[&](const std::string& p){return clip(p).duration();};lp.setLengthOf(duration);up.setLengthOf(duration);
 anim::State state;auto random=[](size_t){return size_t(0);};
 state.pose=static_cast<anim::Pose>(stance);
 state.speed=movement?sampleSpeeds[stance]:0.f;
 lp.update(*legs,state,0,random);up.update(*upper,state,0,random);
 for(const auto& stage:lp.playing()){
  if(stage.weight<=.001f)continue;
  const auto& bundle=legs->bundles().at(normalizeAssetPath(stage.bundle));
  const auto* holder=legs->holderForBundle(bundle.name);
  if(movement && (bundle.animations.size()!=4 || !holder || holder->extra<=0))continue;
  if(!bundle.looping)throw std::runtime_error("Expected looping body animation: "+bundle.name);
  float longest=0;
  for(const auto& path:bundle.animations)longest=std::max(longest,duration(path));
  cycles[sequence]=longest*(movement?holder->extra:1.f);
  report<<"body-cycle "<<bundle.name<<" clip="<<stage.path<<" duration="<<longest;
  if(movement)report<<" referenceSpeed="<<holder->extra;
  report<<" cycle="<<cycles[sequence]<<'\n';
  break;
 }
 if(!(cycles[sequence]>0))throw std::runtime_error("No native body cycle in selected soldier graph");
 const float step=cycles[sequence]/(frames*(movement?state.speed:1.f));
 report<<"sequence "<<(movement?"walk":"idle")<<" stance="<<stance<<" speed="<<state.speed<<'\n';
 for(auto* player:{&lp,&up})for(auto& p:player->playing())if(p.weight>.001f)report<<"selected "<<p.path<<" weight="<<p.weight<<'\n';
 for(unsigned f=0;f<frames;f++){
  std::vector<mesh::PoseStage> stages;
  for(auto* player:{&lp,&up})for(auto& p:player->playing())if(p.weight>.001f)stages.push_back({&clip(p.path),p.time*24,p.weight});
  writePose(stages);
  lp.update(*legs,state,step,random);up.update(*upper,state,step,random);
 }
 }
 for(unsigned f=0;f<transitionFrames;++f)writePose({{&lowerProne,float(f),1},{&upperProne,float(f),1}});
 report<<"prone-transition lower="<<lowerPath<<" upper="<<upperPath<<" frames="<<transitionFrames<<" reverseFade="<<reverseFade<<'\n';
 for(unsigned i=0;i<directionPaths.size();++i){
  const auto& movingProne=clip(directionPaths[i]);
  for(unsigned frame=0;frame<movingProne.frameCount;++frame)writePose({{&movingProne,float(frame),1.f}});
  report<<"moving-prone "<<directionNames[i]<<" clip="<<directionPaths[i]<<" frames="<<movingProne.frameCount<<" fade="<<directionFades[i]<<'\n';
 }
 for(auto& [path,c]:clips)report<<"clip "<<path<<" frames="<<c.frameCount<<'\n';
 report<<"body="<<model->body.templateName<<" weapon="<<model->weapon->templateName<<" vertices="<<bind.vertices.size()<<" triangles="<<bind.indices.size()/3<<" frames="<<frames*6+extraFrames<<'\n';
 std::ofstream hitFile(out/"soldier.hitposes",std::ios::binary);
 file.seekp(cycleHeader);for(float period:cycles)put(file,period);
 hitFile.write("BQH6",4);put(hitFile,frames);put(hitFile,mesh::kAnimationFramesPerSecond);put(hitFile,uint32_t(hitProfiles.size()));
 for(float speed:sampleSpeeds)put(hitFile,speed);
 for(float cycle:cycles)put(hitFile,cycle);
 writeTransitions(hitFile);
 for(const auto& profile:hitProfiles)profile.write(hitFile,frames*6+extraFrames);
 hitFile.close();file.close();report.close();
 if(!hitFile||!file||!report)throw std::runtime_error("Export write failed");
 std::cout<<"Exported "<<side<<" medic: "<<bind.vertices.size()<<" vertices, "<<bind.indices.size()/3<<" triangles, "<<clips.size()<<" animation clips\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
