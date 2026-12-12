#include "obf2/session/remote_world.h"
#include "obf2/game/object_mesh.h"
#include "obf2/server/collision_objects.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
using namespace obf2;
void require(bool pass,const char* reason) { if(!pass) throw std::runtime_error(reason); }
int main(int argc,char** argv) try {
  require(argc==3,"usage: crate_alias_check MOD LEVEL");
  const std::filesystem::path mod=argv[1];
  FileSystem fs;std::string error;
  for(const char* prefix:{"Common","Objects","Booster"}) for(const char* end:{"_server.zip","_client.zip"}){
    const auto path=mod/(std::string(prefix)+end);
    if(std::filesystem::exists(path)) require(fs.mountArchive(path,std::string(prefix)=="Booster"?"Objects":prefix,&error),error.c_str());
  }
  require(level::mountLevel(fs,mod,argv[2],&error),error.c_str());
  auto registry=session::buildRegistry(fs);
  auto map=level::loadLevel(fs,argv[2],&error);require(map.has_value(),error.c_str());
  const std::string common="objects/staticobjects/common/destroyableobjects/woodencrate_destructible/meshes/woodencrate_destructible";
  auto visual=game::loadMesh(fs,common+".staticmesh",-1,0,false);
  auto bytes=fs.read(common+".collisionmesh");
  require(visual.has_value()&&bytes.has_value(),"The original mesh fixture was unavailable");
  const auto parsed=mesh::loadCollisionMesh(*bytes,&error);require(parsed.has_value(),error.c_str());
  const auto* expected=parsed->validLayer(0,0,mesh::ColType::Soldier);
  auto lib=server::CollisionLibrary(fs,registry);
  int aliases=0;
  for(const char* item:{"woodencrate_destructible_medical","woodencrate_destructible_tools","woodencrate_destructible"}){
    const auto* object=registry.find(item);require(object,"missing crate template");
    if(object->text("geometry")!=object->name) ++aliases;
    auto draw=game::buildObjectMesh(fs,registry,item,-1,0,false);
    require(draw&&draw->indices==visual->indices&&draw->vertices.size()==visual->vertices.size()&&draw->ranges.size()==visual->ranges.size(),"render indices, materials or vertex count differ from the original mesh");
    for(size_t i=0;i<draw->vertices.size();++i) {
      const auto a=draw->vertices[i],b=visual->vertices[i];
      require(a.position.x==b.position.x&&a.position.y==b.position.y&&a.position.z==b.position.z&&a.uv[0]==b.uv[0]&&a.uv[1]==b.uv[1],"render vertex differs");
    }
    for(size_t i=0;i<draw->ranges.size();++i)require(draw->ranges[i].maps==visual->ranges[i].maps&&draw->ranges[i].technique==visual->ranges[i].technique,"render textures differ");
    const auto& pieces=lib.soldierPieces(item);
    require(expected&&pieces.size()==1&&pieces[0].layer->vertices.size()==expected->vertices.size()&&pieces[0].layer->faces.size()==expected->faces.size(),"soldier collision differs");
    const auto* mesh=lib.meshOf(*object);
    require(mesh&&mesh->layers.size()==parsed->layers.size(),"collision LOD count differs");
    for(size_t i=0;i<mesh->layers.size();++i) {
      const auto& a=mesh->layers[i];const auto& b=parsed->layers[i];
      require(a.vertexMaterials==b.vertexMaterials&&a.type==b.type&&a.faces.size()==b.faces.size(),"source surface materials or faces differ");
      for(size_t j=0;j<a.faces.size();++j)require(a.faces[j].a==b.faces[j].a&&a.faces[j].b==b.faces[j].b&&a.faces[j].c==b.faces[j].c&&a.faces[j].material==b.faces[j].material,"source collision face differs");
    }
  }
  require(aliases==2,"expected medical and repair meshes to share the original resource");
  std::vector<level::StaticObject> crates;
  for(const auto& object:map->objects) if(object.templateName=="woodencrate_destructible_medical"||object.templateName=="woodencrate_destructible_tools") crates.push_back(object);
  auto world=server::buildCollisionWorld(lib,crates);
  require(world->triangleCount()==crates.size()*expected->faces.size(),"placed mesh triangle count is incorrect");
  for(const auto& crate:crates) {
    float hit=0.f;
    require(world->groundHeight(crate.position+Vec3f{0,4,0},8.f,.3f,&hit),"soldier missed a placed crate");
    std::printf("%s at %.3f/%.3f/%.3f upper collision Y %.5f\n",crate.templateName.c_str(),crate.position.x,crate.position.y,crate.position.z,hit);
  }
  if(std::string_view(argv[2])=="Daqing_oilfields") require(crates.size()==2,"Daqing must contain two original medical crate placements");
  std::printf("%s passed, %zu placed medical/repair crates; shared render %zu vertices, %zu triangles, %zu material ranges; %zu soldier triangles per placement\n",argv[2],crates.size(),visual->vertices.size(),visual->indices.size()/3,visual->ranges.size(),expected->faces.size());
  return 0;
} catch(const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
