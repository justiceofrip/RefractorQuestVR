#include "menu_controls.h"
#include <cmath>

MenuGestures MenuControls::update(const MenuButtons& in,std::uint64_t now){
    MenuGestures result;
    if(!in.focused){suspend();return result;}
    const bool raw[]={in.leftMenu,in.leftStick,in.rightStick};
    if(!initialized){
        for(int i=0;i<3;i++)blocked[i]=raw[i];
        initialized=true;menuWas=bothWas=menuConsumed=chordConsumed=rightWas=rightCandidate=false;
    }
    // OpenXR can deactivate a single action while the session stays focused.
    // Its default false value carries no information about a physical release.
    const bool available[]={in.menuAvailable,in.leftStickAvailable,in.rightStickAvailable};
    const bool lostChord=bothWas&&(!in.leftStickAvailable||!in.rightStickAvailable);
    if(lostChord){
        bothWas=false;
        blocked[1]=blocked[2]=true;
    }
    if(!in.menuAvailable)menuWas=false;
    if(!in.rightStickAvailable)rightCandidate=false;
    bool usable[3]{};
    for(int i=0;i<3;i++){
        if(!available[i])blocked[i]=true;
        else if(!raw[i])blocked[i]=false;
        usable[i]=available[i]&&raw[i]&&!blocked[i];
    }
    bool menu=usable[0]&&!in.grenadePrimed;
    bool chord=usable[1]&&usable[2]&&!in.grenadePrimed;
    if(menu&&!menuWas){menuSince=now;menuConsumed=false;}
    if(chord)menuConsumed=true;
    if((menu||menuWas)&&!menuConsumed&&now>=menuSince&&now-menuSince>=600){menuConsumed=true;result.escape=true;}
    if(!menu&&menuWas&&!menuConsumed&&!chord&&!bothWas&&!in.frontend)result.kit=true;
    menuWas=menu;
    if(chord&&!bothWas){chordSince=now;chordConsumed=false;}
    if((chord||bothWas)&&!chordConsumed&&now>=chordSince&&now-chordSince>=600){chordConsumed=true;result.vrSettings=true;}
    if(!chord){
        if(bothWas&&!chordConsumed)result.recenter=true;
        if(bothWas){blocked[1]=raw[1];blocked[2]=raw[2];}
        chordConsumed=false;
    }
    result.suppressStickActions=chord||bothWas||lostChord||(raw[1]&&blocked[1])||(raw[2]&&blocked[2]);result.chord=chord;bothWas=chord;
    if(result.suppressStickActions||!in.playing)rightCandidate=false;
    else if(usable[2]&&!rightWas){rightCandidate=true;rightSince=now;}
    else if(!usable[2]&&rightWas){result.rightTap=rightCandidate&&now>=rightSince&&now-rightSince<400;rightCandidate=false;}
    result.rightUtilityHold=rightCandidate&&usable[2]&&now>=rightSince&&now-rightSince>=250;
    rightWas=usable[2];
    return result;
}
int EquipmentCycleInput::update(float x,float y,bool tap,bool classic,bool modifier,bool chord){
    if(std::abs(y)<.30f)verticalArmed=true;
    int direction=tap && classic && !chord?1:0;
    if(verticalArmed && !chord && std::abs(y)>.70f && std::abs(y)>std::abs(x)){
        verticalArmed=false;
        if(classic && !modifier)direction=y>0?-1:1;
    }
    return direction;
}
MenuPointerEvent MenuClick::release(){
    MenuPointerEvent event;event.released=held;event.u=lastU;event.v=lastV;
    held=armed=false;return event;
}
MenuPointerEvent MenuClick::update(bool valid,float u,float v,float trigger){
    const bool pressed=std::isfinite(trigger)&&trigger>.55f;
    if(!pressed)armed=true;
    valid=valid&&std::isfinite(u)&&std::isfinite(v)&&u>=0&&u<=1&&v>=0&&v<=1;
    MenuPointerEvent event;event.u=lastU;event.v=lastV;
    if(!valid){
        if(pressed)armed=false;
        event.released=held;held=false;return event;
    }
    lastU=u;lastV=v;event.u=u;event.v=v;event.moved=true;
    bool down=pressed&&armed;event.pressed=down&&!held;event.released=!down&&held;held=down;event.held=held;
    return event;
}
void MenuPanel::place(MenuPoint eye,float angle){
    yaw=angle;center={eye.x-std::sin(yaw)*distance,eye.y,eye.z-std::cos(yaw)*distance};valid=true;
}
MenuHit MenuPanel::intersect(MenuPoint origin,MenuPoint ray)const{
    MenuHit hit;
    if(!valid||!std::isfinite(origin.x+origin.y+origin.z+ray.x+ray.y+ray.z)||aspect<=0)return hit;
    ray.y+=pointerLift;float len=std::sqrt(ray.x*ray.x+ray.y*ray.y+ray.z*ray.z);if(len<1e-6f)return hit;
    ray.x/=len;ray.y/=len;ray.z/=len;
    const float s=std::sin(yaw),c=std::cos(yaw);
    float denominator=-s*ray.x-c*ray.z;if(denominator<.05f)return hit;
    float t=(-s*(center.x-origin.x)-c*(center.z-origin.z))/denominator;if(t<=0)return hit;
    float dx=origin.x+ray.x*t-center.x,dz=origin.z+ray.z*t-center.z;
    hit.u=.5f+(c*dx-s*dz)/width();hit.v=.5f-(origin.y+ray.y*t-center.y)/(width()/aspect);
    hit.valid=std::isfinite(hit.u+hit.v)&&hit.u>=0&&hit.u<=1&&hit.v>=0&&hit.v<=1;return hit;
}
