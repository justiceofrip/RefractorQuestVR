#pragma once
#include "menu_controls.h"
#include "vr_slot_layout.h"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

struct VrPreferences {
    VrSlotLayout slots;
    bool smoothTurn=true,snapTurn=false,pistolChest=true,headMovement=true,bodySlots=true,fireHaptics=true;
    bool virtualStock=true,aimSmoothing=true,sniperStabilization=false;
    bool physicalDefib=true;
    bool manualReload=true,magazineGuide=true;
    bool firingCameraShake=false;
    float firingCameraStrength=25,flightStickSpeed=300;
    bool gunnerPositionLock=true;
    float turretControl=0;
    float vehicleLookSpeed=75.f;
    bool immersiveDriving=false;
    int weatherVisibility=0;
    float drivingPedalMode=0;
    bool roomscale=true;
    float roomscaleRadius=.18f;
    float sniperStability=60,slotRadius=.15f;
    float turnSpeed=240,snapAngle=45,hudScale=.85f,hudDepth=12,hipHeight=.72f,hapticPercent=100;
    float turn(float x,float y,float seconds,bool chord,bool& armed)const;
};
class VrSettingsPanel {
public:
    VrSettingsPanel();
    ~VrSettingsPanel();
    void initialize(const std::filesystem::path& profile,const std::vector<std::uint8_t>& fonts);
    void open();
    void close();
    bool active()const;
    int weatherVisibility()const;
    SlotHaptic updateSlots(const CleanVR::SlotFrame& frame);
    const SlotPreview* preview()const;
    // A missing/focus-lost sample disarms the trigger until a real release.
    void input(MenuHit hit,float trigger,bool tracked,std::uint64_t now);
    bool render(std::uint64_t now,std::vector<std::uint8_t>& rgba);
    const VrPreferences& preferences()const;
    static MenuPanel geometry();
private:
    struct State;
    std::unique_ptr<State> state;
};
