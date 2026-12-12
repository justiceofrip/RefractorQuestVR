#pragma once
#include <cstdint>

// Matches PCVR r194 ControllerInput::Global and WindowPointer::Update.
// These are controller gestures, independent of BF2's native Flash/.con widgets.
struct MenuButtons {
    bool focused=true, leftMenu=false, leftStick=false, rightStick=false;
    bool frontend=false, grenadePrimed=false, playing=true;
    bool menuAvailable=true, leftStickAvailable=true, rightStickAvailable=true;
};
struct MenuGestures {
    bool kit=false, escape=false, recenter=false, vrSettings=false, chord=false, suppressStickActions=false, rightTap=false, rightUtilityHold=false;
};
class MenuControls {
public:
    MenuGestures update(const MenuButtons&,std::uint64_t milliseconds);
    void suspend(){initialized=false;}
private:
    bool initialized=false,blocked[3]{},menuWas=false,bothWas=false;
    bool menuConsumed=false,chordConsumed=false,rightWas=false,rightCandidate=false;
    std::uint64_t menuSince=0,chordSince=0,rightSince=0;
};
class EquipmentCycleInput {
public:
    int update(float x,float y,bool tap,bool classic,bool modifier,bool chord);
    void reset(){verticalArmed=false;}
private:
    bool verticalArmed=false;
};
struct MenuPointerEvent {
    bool moved=false,pressed=false,released=false,held=false;
    float u=0,v=0;
};
class MenuClick {
public:
    MenuPointerEvent update(bool valid,float u,float v,float trigger);
    MenuPointerEvent release();
private:
    bool armed=false,held=false;
    float lastU=.5f,lastV=.5f;
};
struct MenuPoint {float x=0,y=0,z=0;};
struct MenuHit {bool valid=false;float u=0,v=0;};
class MenuPanel {
public:
    // OpenXR coordinates: forward is -Z. A level, LOCAL-space panel stays put
    // while the user looks around, exactly like the PCVR cinema menu.
    void place(MenuPoint eye,float yaw);
    void invalidate(){valid=false;}
    MenuHit intersect(MenuPoint origin,MenuPoint forward)const;
    bool ready()const{return valid;}
    MenuPoint center{};
    float yaw=0,distance=2.15f,scale=.62f,pointerLift=.12f,aspect=16.f/9.f;
    float width()const{return 1.15f+1.55f*scale;}
private:
    bool valid=false;
};
