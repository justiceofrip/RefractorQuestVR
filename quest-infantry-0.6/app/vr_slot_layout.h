#pragma once
#include "pcvr/InventoryGameplay.h"
#include "pcvr/SlotManipulation.h"
#include <array>

struct SlotPlacement {
    float offset[3]{}, rotation[3]{};
};
struct VrSlotLayout {
    std::array<SlotPlacement,8> placements{};
    VrSlotLayout(){placements[7]={{.03f,-.03f,-.20f},{}};}
    static int index(int slot,bool chest){return slot==3&&chest?7:slot;}
    CleanVR::Mat anchor(int slot,bool chest,float height,const CleanVR::Mat& torso)const{
        const auto& p=placements[index(slot,chest)];
        return CleanVR::SlotManipulation::Anchor(CleanVR::InventoryGameplay::SlotBase(slot,height,chest),p.offset,p.rotation,torso);
    }
    static CleanVR::Mat gear(int slot,bool chest,const CleanVR::Mat& anchor){
        return CleanVR::Mul(CleanVR::RotateBetween({0,0,1},CleanVR::InventoryGameplay::BarrelDirection(slot,chest)),anchor);
    }
};
struct SlotPreview {
    CleanVR::Mat torso{};
    std::array<CleanVR::Mat,7> anchors{};
    bool chest=true;
    int selected=0;
};
struct SlotHaptic {int hand=-1;float strength=0;int milliseconds=0;};
