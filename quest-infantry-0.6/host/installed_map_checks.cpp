#include "../app/installed_maps.h"
#include <iostream>
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const installed_maps::Inventory inventory(argv[1]);
 for(const auto& level:preparedLevels)if(inventory.available(level))std::cout<<level.folder<<'\n';
}
