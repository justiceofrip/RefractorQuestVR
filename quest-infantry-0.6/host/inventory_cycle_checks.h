#pragma once
#include "menu_controls.h"

static void checkInventoryCycle(const char* directory,const char* level){
    const auto* map=preparedLevel(level);
    require(map,"Unknown inventory test level");
    std::ifstream scene(std::filesystem::path(directory)/(std::string(map->stem)+".bfq"),std::ios::binary);
    WorldPoint origin{};
    scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing inventory test scene");
    Bf2World world;
    world.load(directory,origin,{},*map);
    auto& items=world.equipment();
    for(unsigned k=0;k<items.kits().size();++k){
        require(items.selectKit(k),"Cannot select original kit");
        for(int slot=0;slot<int(items.kit().slots.size());++slot){
            const auto* item=items.inSlot(slot);
            if(!item)continue;
            for(int direction:{-1,0,1,2}){
                require(items.equip(slot),"Cannot equip inventory start item");
                items.stow();
                items.cycle(direction);
                std::cout<<"CYCLE "<<items.kit().name<<" "<<slot<<" "<<item->definition.name<<" "
                         <<item->definition.itemIndex<<" "<<direction<<" "<<items.weapon().definition.itemIndex
                         <<" "<<items.armed()<<"\n";
            }
        }
    }
    EquipmentCycleInput stick;
    auto sample=[&](float x,float y,bool tap=false,bool classic=true,bool modifier=false,bool chord=false){
        return stick.update(x,y,tap,classic,modifier,chord);
    };
    require(sample(0,1)==0,"Unarmed stick selected an item");
    require(sample(0,0)==0 && sample(0,1,true)==-1 && sample(0,1)==0,"Tap and upward flick must select once");
    require(sample(0,0)==0 && sample(0,-1)==1 && sample(0,-1)==0,"Downward flick repeated");
    require(sample(0,.30f)==0 && sample(0,1)==0,"Rearmed above deadband");
    require(sample(0,.29f)==0 && sample(0,.70f)==0 && sample(.9f,.9f)==0 && sample(.8f,.9f)==-1,"Wrong vertical threshold");
    require(sample(0,0)==0 && sample(0,-1,false,false)==0 && sample(0,-1)==0,"Late item draw after mode or seat change");
    require(sample(0,0)==0 && sample(0,1,false,true,true)==0 && sample(0,1)==0,"Late item draw after utility hold");
    require(sample(0,0)==0 && sample(0,1,true,true,false,true)==0,"Chord selected an item");
    stick.reset();
    require(sample(0,1)==0 && sample(0,0,true)==1,"Invalid tracking recovery or tap");
    MenuControls menu; MenuButtons buttons;
    menu.update(buttons,100);buttons.rightStick=true;
    require(!menu.update(buttons,110).rightUtilityHold && !menu.update(buttons,359).rightUtilityHold
            && menu.update(buttons,360).rightUtilityHold,"Wrong classic utility threshold");
    buttons.rightStick=false;
    require(menu.update(buttons,380).rightTap,"Short classic release must select");
    std::cout<<"INVENTORY INPUT PASS\n";
}
