#include "equipment.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <fstream>
#include <array>
#include <stdexcept>
using obf2::Vec3f;
static std::string inventoryName(std::string name){
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
    return name;
}
void Equipment::load(const obf2::game::Registry& registry,obf2::FileSystem& files,const std::string& manifest,std::span<const std::string,7> names){
    const char* labels[]={"Special Forces","Sniper","Assault","Support","Engineer","Medic","Anti-Tank"};
    std::map<std::string,int> models;std::ifstream input(manifest);int model;std::string name;
    while(input>>model>>name){if(model<10||model>1000||!models.emplace(name,model).second)throw std::runtime_error("Invalid equipment model manifest");}
    if(models.empty())throw std::runtime_error("Empty equipment model manifest: "+manifest);
    for(unsigned i=0;i<7;i++){
        auto* native=registry.find(names[i]);if(!native)throw std::runtime_error("Native kit missing: "+names[i]);
        auto& kit=definitions[i];kit.name=names[i];kit.label=labels[i];kit.slots.fill({});
        kit.abilityRestoreRate=native->number("abilityRestoreRate").value_or(0);
        std::array<const obf2::game::ObjectTemplate*,10> numbered{};
        for(const auto& child:native->children){
            auto* item=registry.find(child.name);if(!item||item->className!="GenericFireArm")continue;
            const auto key=inventoryName(item->name);
            const int index=int(item->number("itemIndex").value_or(0));
            if(index<1 || index>9 || key=="nightvisiongoggles" || key=="gasmask" || key.find("parachute")!=std::string::npos)continue;
            if(numbered[index])throw std::runtime_error("Duplicate native kit item index");
            numbered[index]=item;
        }
        for(int index=1;index<=9;++index){
            if(!numbered[index])continue;
            const auto& key=numbered[index]->name;
            if(!items.contains(key)){WeaponState state;state.definition=loadItemDefinition(registry,files,key);state.definition.model=models.at(key);items.emplace(key,std::move(state));}
            const auto name=inventoryName(key);
            const bool grenade=name.find("hgr_")!=std::string::npos || name.find("grenade")!=std::string::npos || name=="rgo";
            int target=index==1 && name.find("knife")!=std::string::npos?5:index==2?3:index==3?2:grenade?4:-1;
            if(target<0)for(int candidate:{0,1,6})if(kit.slots[candidate].empty()){target=candidate;break;}
            if(target<0||!kit.slots[target].empty())throw std::runtime_error("Native kit exceeds physical slots");
            kit.slots[target]=key;
        }
        if(kit.slots[2].empty()||kit.slots[3].empty()||kit.slots[5].empty())throw std::runtime_error("Native kit lacks primary/pistol/knife");
    }
    reset();
}
bool Equipment::selectKit(unsigned index){if(index>=definitions.size())return false;pause();kitIndex=index;reset();return true;}
bool Equipment::equip(int index){if(index<0||index>=7||kit().slots[index].empty())return false;weapon().holster();slot=index;held=true;weapon().cancelInput();return true;}
void Equipment::stow(){weapon().holster();held=false;}
void Equipment::cycle(int direction){
    if(direction!=1 && direction!=-1)return;
    const int current=weapon().definition.itemIndex;
    for(int step=1;step<9;++step){
        const int next=(current-1+direction*step+9)%9+1;
        for(int bodySlot=0;bodySlot<int(kit().slots.size());++bodySlot){
            const auto* item=inSlot(bodySlot);
            if(item && item->definition.itemIndex==next){equip(bodySlot);return;}
        }
    }
}
void Equipment::reset(){for(auto& [name,item]:items)item.reset();slot=2;held=true;}
void Equipment::pause(){for(auto& [name,item]:items)item.cancelInput();}
void Equipment::autoReload(bool enabled){for(auto& [name,item]:items){auto kind=item.definition.kind;item.autoReloadEnabled=enabled&&(kind==ItemKind::Gun||kind==ItemKind::Rocket||kind==ItemKind::Launcher);}}
bool Equipment::replenishReserves(float percent){
    bool supplied=false;
    for(const auto& name:kit().slots){
        if(name.empty())continue;
        if(items.at(name).replenishReserves(percent))supplied=true;
    }
    return supplied;
}
void Equipment::resupply(){for(const auto& name:kit().slots)if(!name.empty()){auto& item=items.at(name);item.ammo=item.definition.capacity;item.spareMagazines=item.definition.startingReserves();item.reserveFraction=0;item.reloadRemaining=0;item.cancelInput();}}
const WeaponState* Equipment::inSlot(int index)const{if(index<0||index>=7||kit().slots[index].empty())return nullptr;return &items.at(kit().slots[index]);}
namespace{
float wrap(float a){return std::remainder(a,6.283185307f);}
Vec3f turn(Vec3f p,float yaw){float c=std::cos(yaw),s=std::sin(yaw);return {c*p.x+s*p.z,p.y,-s*p.x+c*p.z};}
}
Vec3f BodySlots::slotOffset(int i)const{
    const auto p=CleanVR::InventoryGameplay::SlotBase(i,hipHeight,pistolChest);
    const auto& offset=layout.placements[VrSlotLayout::index(i,pistolChest)].offset;
    return {p.x+offset[0],p.y+offset[1],-p.z-offset[2]};
}
void TorsoHeading::update(float yaw,float elapsed,bool reset){
    if(!std::isfinite(yaw))return;
    if(!initialized||reset){angle=yaw;initialized=true;return;}
    const float delta=wrap(yaw-angle);
    if(std::abs(delta)>.4f)angle=wrap(angle+(delta-std::copysign(.4f,delta))*(1-std::exp(-std::clamp(elapsed,0.f,.05f)/.14f)));
}
void BodySlots::update(Vec3f position,float yaw,float elapsed,bool reset){
    if(!std::isfinite(yaw)||!std::isfinite(position.x)||!std::isfinite(position.y)||!std::isfinite(position.z)){invalidate();return;}
    head=position;heading.update(yaw,elapsed,reset||!initialized);initialized=true;
}
bool BodySlots::track(Vec3f position,float yaw,std::uint64_t tick,std::uint64_t origin){
    const bool continuous=initialized && origin==lastOrigin && tick>=lastTick && tick-lastTick<=150;
    const float dt=continuous?float(tick-lastTick)*.001f:0.f;
    update(position,yaw,dt,!continuous);
    lastOrigin=origin;lastTick=tick;
    return continuous&&initialized;
}
Vec3f BodySlots::anchor(int i)const{return head+turn(slotOffset(i),heading.yaw());}
CleanVR::Mat BodySlots::nativeAnchor(int i)const{
    auto torso=CleanVR::Yaw(-heading.yaw());CleanVR::SetPosition(torso,{head.x,head.y,-head.z});
    return layout.anchor(i,pistolChest,hipHeight,torso);
}
int BodySlots::hover(Vec3f hand,const Equipment& equipment)const{
    if(!initialized)return -1;hand=turn(hand-head,-heading.yaw());int result=-1;float nearest=1;
    for(int i=0;i<7;i++)if(equipment.inSlot(i)){
        Vec3f p=slotOffset(i),d=hand-p;float distance=obf2::length(d)/grabRadius;
        if(i<2){if(hand.y<p.y-.23f||(i==0?hand.x>p.x+.19f:hand.x<p.x-.19f))continue;distance=obf2::length({d.x/.27f,d.y/.34f,d.z/.34f});}
        else if(i==6){if(hand.z<p.z-.13f)continue;distance=obf2::length({d.x/.20f,d.y/.28f,d.z/.23f});}
        if(distance<nearest){nearest=distance;result=i;}
    }
    return result;
}
