#include "menu_controls.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
int main(){try{
    unsigned count=0;auto test=[&](bool value,const char* why){++count;if(!value)throw std::runtime_error(why);};
    MenuControls controls;MenuButtons input;controls.update(input,0);
    input.leftMenu=true;auto a=controls.update(input,1);test(!a.kit&&!a.escape,"press is undecided");
    input.leftMenu=false;a=controls.update(input,599);test(a.kit&&!a.escape,"short left menu opens kit on release");
    input.leftMenu=true;controls.update(input,1000);a=controls.update(input,1600);test(a.escape&&!a.kit,"hold opens pause at 600ms");
    a=controls.update(input,1800);test(!a.escape,"hold is one-shot");input.leftMenu=false;a=controls.update(input,1900);test(!a.kit,"hold release cannot open kit");
    input.leftMenu=true;controls.update(input,2000);input.leftMenu=false;a=controls.update(input,2650);test(a.escape&&!a.kit,"slow release frame still recognizes hold");
    input.frontend=true;input.leftMenu=true;controls.update(input,3000);input.leftMenu=false;a=controls.update(input,3100);test(!a.kit,"main menu never opens in-map kit");
    input.leftStick=input.rightStick=true;controls.update(input,4000);input.leftStick=false;a=controls.update(input,4200);test(a.recenter&&!a.vrSettings,"both-stick tap recenters");
    input.leftStick=true;a=controls.update(input,4300);test(!a.chord&&a.suppressStickActions,"remaining held stick is blocked");input.leftStick=input.rightStick=false;controls.update(input,4400);
    input.leftStick=input.rightStick=true;controls.update(input,5000);a=controls.update(input,5600);test(a.vrSettings&&!a.recenter,"both-stick hold opens settings");
    input.leftStick=input.rightStick=false;a=controls.update(input,5700);test(!a.recenter,"settings hold cannot recenter on release");
    input.focused=false;controls.update(input,5800);input.leftMenu=true;input.focused=true;a=controls.update(input,6000);a=controls.update(input,7000);test(!a.escape,"held button after refocus is blocked");input.leftMenu=false;a=controls.update(input,7100);test(!a.kit,"focus restoration cannot generate tap");
    MenuControls staggered;MenuButtons stick;staggered.update(stick,0);
    stick.rightStick=true;test(!staggered.update(stick,10).rightTap,"right press waits for chord");
    stick.leftStick=true;staggered.update(stick,35);stick.leftStick=false;
    a=staggered.update(stick,150);test(a.recenter&&!a.rightTap,"staggered click recenters without changing equipment");
    stick.rightStick=false;test(!staggered.update(stick,175).rightTap,"last released button cannot cycle");
    stick.rightStick=true;staggered.update(stick,200);stick.rightStick=false;test(staggered.update(stick,300).rightTap,"single click survives on release");
    for(int lost=0;lost<2;++lost){
        MenuControls sequence;
        MenuButtons keys;
        sequence.update(keys,0);
        keys.leftStick=keys.rightStick=true;
        sequence.update(keys,10);
        bool& available=lost?keys.rightStickAvailable:keys.leftStickAvailable;
        bool& pressed=lost?keys.rightStick:keys.leftStick;
        available=false;pressed=false;
        a=sequence.update(keys,625);
        test(!a.recenter&&!a.vrSettings&&!a.rightTap&&a.suppressStickActions,"lost stick cancels a pending chord at the hold boundary");
        available=true;pressed=true;
        a=sequence.update(keys,1300);
        test(!a.chord&&!a.vrSettings&&!a.rightTap&&a.suppressStickActions,"restored held stick needs a physical release");
        keys.leftStick=keys.rightStick=false;
        a=sequence.update(keys,1310);
        test(!a.recenter&&!a.rightTap,"cancelled chord releases quietly");
        keys.leftStick=keys.rightStick=true;sequence.update(keys,1350);
        keys.leftStick=false;a=sequence.update(keys,1400);
        test(a.recenter&&!a.vrSettings,"fresh chord works after rearming");
    }
    MenuControls interrupted;MenuButtons keys;interrupted.update(keys,0);
    keys.leftMenu=keys.rightStick=true;interrupted.update(keys,10);
    keys.menuAvailable=keys.rightStickAvailable=keys.leftMenu=keys.rightStick=false;
    a=interrupted.update(keys,115);test(!a.kit&&!a.rightTap,"unavailable buttons cannot act as tap releases");
    keys.menuAvailable=true;interrupted.update(keys,130);
    keys.leftMenu=true;interrupted.update(keys,150);
    keys.leftMenu=false;a=interrupted.update(keys,200);test(a.kit,"left menu works with an unavailable right controller");
    MenuClick pointer;a={};auto p=pointer.update(true,.5f,.5f,1);test(!p.pressed,"held trigger when menu opens does not click");
    pointer.update(true,.5f,.5f,0);p=pointer.update(true,.9f,.1f,.56f);test(p.pressed&&p.u==.9f&&p.v==.1f,"coordinate and press same event");
    p=pointer.update(true,.9f,.8f,1);test(p.held&&!p.pressed&&p.moved,"drag retains down without repeat");
    p=pointer.update(false,2,2,1);test(p.released&&!p.held,"leaving panel releases mouse");p=pointer.update(true,.1f,.1f,1);test(!p.pressed,"reenter held trigger cannot click");
    pointer.update(true,.1f,.1f,0);p=pointer.update(true,.1f,.1f,1);test(p.pressed,"release rearms");p=pointer.release();test(p.released,"focus/menu transition releases mouse");
    pointer.update(true,0,0,0);p=pointer.update(true,std::numeric_limits<float>::quiet_NaN(),0,1);test(!p.pressed,"reject NaN coordinates");
    MenuPanel panel;test(!panel.intersect({},{0,0,-1}).valid,"unplaced panel rejects hit");
    for(int angle=-8;angle<=8;angle++){
        panel.place({3,1.7f,-8},angle*.37f);auto center=panel.center;
        for(int y=0;y<=10;y++)for(int x=0;x<=10;x++){
            float u=.01f+.098f*x,v=.01f+.098f*y,s=std::sin(panel.yaw),c=std::cos(panel.yaw);
            MenuPoint origin{3,1.3f,-8};float dx=(u-.5f)*panel.width(),dy=(.5f-v)*panel.width()/panel.aspect;
            MenuPoint ray{center.x+c*dx-origin.x,center.y+dy-origin.y,center.z-s*dx-origin.z};
            // pointerLift is added to the unit aim vector by both implementations.
            // Use zero lift for exact edge/corner projection; check calibrated lift below.
            panel.pointerLift=0;auto hit=panel.intersect(origin,ray);
            test(hit.valid&&std::abs(hit.u-u)<1e-5f&&std::abs(hit.v-v)<1e-5f,"same quad geometry at all yaw/corners");
        }
        test(panel.center.x==center.x&&panel.center.z==center.z,"head movement must not move anchored panel");
    }
    panel.pointerLift=.12f;panel.place({0,0,0},0);auto lifted=panel.intersect({0,0,0},{0,-.12f,-std::sqrt(1-.12f*.12f)});test(lifted.valid&&std::abs(lifted.v-.5f)<1e-5f,"PCVR pointer lift calibration");
    test(!panel.intersect({0,0,0},{0,0,1}).valid,"behind controller rejected");
    std::printf("MENU CONTROLS PASS %u checks; PCVR r194 gesture/pointer behavior\n",count);return 0;
}catch(const std::exception& e){std::fprintf(stderr,"MENU CONTROLS FAIL %s\n",e.what());return 1;}}
