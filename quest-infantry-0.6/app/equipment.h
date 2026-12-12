#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <span>
#include "weapon_state.h"
#include "vr_slot_layout.h"

inline std::string equipmentAssetPrefix(std::string_view army){
    return army=="us"?std::string{}:std::string(army)+"-";
}

struct KitLoadout {
    std::string name,label;
    float abilityRestoreRate=0;
    std::array<std::string,7> slots;
};
class Equipment {
public:
    void load(const obf2::game::Registry&,obf2::FileSystem&,const std::string& modelManifest,std::span<const std::string,7> kitNames);
    const std::array<KitLoadout,7>& kits()const{return definitions;}
    const KitLoadout& kit()const{return definitions[kitIndex];}
    unsigned selectedKit()const{return kitIndex;}
    int selectedSlot()const{return slot;}
    const WeaponDefinition& definition(const std::string& name)const{return items.at(name).definition;}
    bool armed()const{return held;}
    bool selectKit(unsigned index);
    bool equip(int slotIndex);
    void stow();
    void cycle(int direction);
    void reset();
    void pause();
    void resupply();
    bool replenishReserves(float percent);
    void autoReload(bool enabled);
    WeaponState& weapon(){return items.at(kit().slots[slot]);}
    const WeaponState& weapon()const{return items.at(kit().slots[slot]);}
    const WeaponState* inSlot(int index)const;
private:
    std::map<std::string,WeaponState> items; // Immutable nodes keep audio pointers stable.
    std::array<KitLoadout,7> definitions;
    unsigned kitIndex=5;
    int slot=2;
    bool held=true;
};

class TorsoHeading {
public:
    void update(float headYaw,float elapsed,bool reset);
    float yaw()const{return angle;}
private:
    bool initialized=false;
    float angle=0;
};

// Holsters are attached to the tracked body. Both head and grip positions
// are in OpenXR tracking space, including when the player turns with a stick.
class BodySlots {
public:
    void placement(bool chest,float height,const VrSlotLayout& slots,float radius){
        pistolChest=chest;hipHeight=height;layout=slots;grabRadius=radius;
    }
    void update(obf2::Vec3f head,float headYaw,float elapsed,bool reset=false);
    bool track(obf2::Vec3f head,float headYaw,std::uint64_t tick,std::uint64_t origin);
    void invalidate(){initialized=false;}
    bool available()const{return initialized;}
    obf2::Vec3f anchor(int slot)const;
    CleanVR::Mat nativeAnchor(int slot)const;
    int hover(obf2::Vec3f hand,const Equipment&)const;
private:
    obf2::Vec3f slotOffset(int i)const;
    bool pistolChest=true;
    float hipHeight=.72f,grabRadius=.15f;
    VrSlotLayout layout;
    obf2::Vec3f head{};
    TorsoHeading heading;
    std::uint64_t lastTick=0,lastOrigin=0;
    bool initialized=false;
};
