// Export held items and arm meshes from the level-authored kit definitions.
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <vector>
#include "obf2/session/remote_world.h"
#include "obf2/level/level.h"
#include "obf2/game/object_mesh.h"
using namespace obf2;
template<class T> void put(std::ostream& o,const T& v){o.write((const char*)&v,sizeof(v));}
void str(std::ostream& o,const std::string& s){put(o,uint32_t(s.size()));o.write(s.data(),s.size());}
#include "first_person_export.h"
#include "../app/control_flag_model.h"
#include <memory>
int main(int argc,char** argv)try{
 if(argc!=3&&argc!=4)throw std::runtime_error("equipment_export MOD OUTPUT");
 std::filesystem::path mod=argv[1],out=argv[2];std::filesystem::create_directories(out);
 FileSystem fs;std::string error;
 for(auto name:{"Objects_server.zip","Objects_client.zip"})if(!fs.mountArchive(mod/name,"Objects",&error))throw std::runtime_error(error);
 const std::string_view mode=argc==4?argv[3]:"";
 const bool flags=mode=="flags" || mode=="base-flags";
 std::vector<std::string> kits={"US_Specops","US_Sniper","US_Assault","US_Support","US_Engineer","US_Medic","US_AT"};
 std::array<std::string,2> bodies={"us_light_soldier","us_heavy_soldier"};
 if(argc==4 && !flags){
  for(const char* archive:{"server.zip","client.zip"})if(!fs.mountArchive(mod/"Levels"/argv[3]/archive,"",&error))throw std::runtime_error(error);
  if(!level::mountLevel(fs,mod,argv[3],&error))throw std::runtime_error(error);
  auto layout=level::loadLevel(fs,argv[3],&error);if(!layout)throw std::runtime_error(error);
  kits.assign(std::begin(layout->kits[2]),std::end(layout->kits[2]));
  bodies={layout->kitSoldiers[2][0],layout->kitSoldiers[2][2]};
 }
 auto registry=session::buildRegistry(fs);std::set<std::string> names;
 for(const auto& kitName:kits){
  auto* kit=registry.find(kitName);if(!kit)throw std::runtime_error("Kit missing");
  for(const auto& child:kit->children){auto* item=registry.find(child.name);if(item&&item->className=="GenericFireArm"&&item->number("itemIndex").value_or(9)<9)names.insert(item->name);}
 }
 if(flags){
  names.clear();
  for(const auto name:controlFlagTemplates)if(name!="flag_eu" || mode=="flags")names.emplace(name);
 }
 std::ofstream list(out/(flags?"flag-models.txt":"equipment-models.txt"));unsigned id=10;
 std::unique_ptr<FirstPersonExport> grips;
 if(!flags)grips=std::make_unique<FirstPersonExport>(fs,registry,out,unsigned(names.size()),bodies);
 for(const auto& name:names){
  auto mesh=game::buildObjectMesh(fs,registry,name,0,0,false);
  if(flags && name!="flagpole")mesh=game::loadMesh(fs,"Objects/Common/Flags/"+name+"/meshes/"+name+".skinnedmesh",0,0,false);
  if(!mesh||mesh->vertices.empty()||mesh->indices.empty())throw std::runtime_error("Original item model missing: "+name);
  if(!flags)appendItemAttachments(*mesh,fs,registry,name);
  mesh::compactVertices(*mesh);std::ofstream file(out/(name+".raw"),std::ios::binary);
  put(file,uint32_t(mesh->vertices.size()));put(file,uint32_t(mesh->indices.size()));put(file,uint32_t(mesh->ranges.size()));
  for(const auto& v:mesh->vertices){float a[]={v.position.x,v.position.y,-v.position.z,v.normal.x,v.normal.y,-v.normal.z,v.uv[0],v.uv[1]};file.write((char*)a,sizeof(a));}
  file.write((char*)mesh->indices.data(),mesh->indices.size()*4);
  for(const auto& r:mesh->ranges){put(file,r.indexStart);put(file,r.indexCount);str(file,r.maps.empty()?"":r.maps.front());if(!flags){put(file,r.alphaMode);str(file,r.technique);}}
  if(!file)throw std::runtime_error("Model write failed");
  if(grips)grips->item(*registry.find(name),id);
  list<<(flags?*controlFlagModel(name):id++)<<' '<<name<<'\n';std::cout<<name<<" vertices="<<mesh->vertices.size()<<" triangles="<<mesh->indices.size()/3<<'\n';
 }
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
