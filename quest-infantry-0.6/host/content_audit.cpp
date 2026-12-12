#include <iostream>
#include <fstream>
#include <filesystem>
#include "obf2/session/remote_world.h"
#include "obf2/level/gameplay.h"
#include "obf2/hud/kit_list.h"
using namespace obf2;
int main(int argc,char** argv)try{
 if(argc!=2)throw std::runtime_error("content_audit BF2_MOD_DIRECTORY");
 FileSystem fs;std::string error;std::filesystem::path dir=argv[1];
 if(!fs.mountArchive(dir/"Objects_server.zip","Objects",&error))throw std::runtime_error(error);
 auto registry=session::buildRegistry(fs);
 for(auto kitName:{"US_Specops","US_Sniper","US_Assault","US_Support","US_Engineer","US_Medic","US_AT"}){
  auto* kit=registry.find(kitName);if(!kit)throw std::runtime_error("Kit missing");
  std::cout<<"KIT "<<kitName<<'\n';
  for(const auto& child:kit->children){auto* item=registry.find(child.name);if(!item)continue;
   std::cout<<"ITEM "<<item->name<<" class="<<item->className<<" index="<<item->number("itemIndex").value_or(-1)<<" file="<<item->file<<'\n';
   for(auto key:{"geometry","projectileTemplate","velocity","weaponHud.weaponIcon","weaponHud.altWeaponIcon","healAmount","healRadius","supplyType","supplyRate"})if(!item->text(key).empty())std::cout<<"  "<<key<<'='<<item->text(key)<<'\n';
   for(auto& c:item->components){std::cout<<"  COMPONENT "<<c.name<<'\n';for(const auto& [key,history]:c.properties)if(!history.empty()){std::cout<<"    "<<key<<'=';for(auto& arg:history.back().args)std::cout<<arg<<' ';std::cout<<'\n';}}
  }
 }
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
