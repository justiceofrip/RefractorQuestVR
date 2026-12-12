#include "vr_settings_panel.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <windows.h>
#include "controller_feedback.h"

std::vector<std::uint8_t> pcvrReference(int tab,bool advanced,int part,int x,int y,int editState=0,int weatherPreview=-1);
int pcvrPageParts();
int main(int argc,char** argv){try{
    if(argc!=2&&argc!=3)throw std::runtime_error("Expected PCVR GDI glyph atlas and optional comparison directory");
    std::ifstream in(argv[1],std::ios::binary);
    std::vector<std::uint8_t> fonts((std::istreambuf_iterator<char>(in)),{});
    const auto profile=std::filesystem::temp_directory_path()/("bf2-vr-panel-"+std::to_string(GetCurrentProcessId())+".txt");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove(p,e);std::filesystem::remove(p.string()+".tmp",e);}} cleanup{profile};
    unsigned checks=0,frames=0;
    auto check=[&](bool a,const char* why){++checks;if(!a)throw std::runtime_error(why);};
    VrSettingsPanel panel;panel.initialize(profile,fonts);panel.open();std::uint64_t now=100;
    std::vector<std::uint8_t> rgba;
    auto input=[&](int x,int y,float trigger,bool tracked=true){
        MenuHit hit{x>=0,(x+.25f)/1023,(y+.25f)/799};panel.input(hit,trigger,tracked,now+=40);
    };
    auto click=[&](int x,int y){input(x,y,0);input(x,y,1);input(x,y,0);};
    double worst=0;
    auto match=[&](int page,bool advanced=false,int part=0,int x=-1,int y=-1,int editState=0,int weatherPreview=-1){
        input(x,y,0);check(panel.render(now,rgba),"Menu frame missing");
        auto pc=pcvrReference(page,advanced,part,x,y,editState,weatherPreview);check(pc.size()==rgba.size(),"Canvas size differs");
        if(argc==3&&!advanced&&part==0&&x<0&&!editState){
            auto prefix=std::filesystem::path(argv[2])/("tab-"+std::to_string(page));
            for(auto& [name,image]:{std::pair{"-pc.rgba",&pc},std::pair{"-quest.rgba",&rgba}}){
                std::ofstream out(prefix.string()+name,std::ios::binary);
                out.write(reinterpret_cast<const char*>(image->data()),image->size());
                if(!out)throw std::runtime_error("Writing PCVR panel comparison");
            }
        }
        unsigned mismatch=0;double square=0;
        for(size_t i=0;i<pc.size();i+=4){
            int maxError=0;for(int k=0;k<4;++k){int d=int(pc[i+k])-int(rgba[i+k]);square+=d*d;maxError=std::max(maxError,std::abs(d));}
            mismatch+=maxError>8;
        }
        double pct=100.*mismatch/(1024*800);worst=std::max(worst,pct);
        std::cout<<"PC GDI tab "<<page<<" advanced "<<advanced<<" part "<<part<<" pixels >8/255 difference "<<pct<<"% RMS "<<std::sqrt(square/pc.size())<<"\n";
        check(square==0,"Original PCVR menu raster differs");++frames;
    };
    input(850,315,1);check(!panel.preferences().snapTurn,"Held trigger on open caused a click");
    click(48+97*7,104);click(967,215);
    check(panel.weatherVisibility()==1&&panel.preferences().weatherVisibility==0,"Mist should preview before Apply");
    match(7,false,0,967,215,0,1);
    click(967,215);check(panel.weatherVisibility()==2,"Sand haze preview");
    match(7,false,0,967,215,0,2);
    click(967,215);check(panel.weatherVisibility()==0,"Forward weather wrap");
    match(7,false,0,967,215,0,0);
    click(509,215);check(panel.weatherVisibility()==2,"Backward weather wrap");
    panel.close();check(panel.weatherVisibility()==0,"Closing should restore the last saved weather");
    panel.open();click(48+97*7,104);click(509,215);click(98,674);
    check(panel.preferences().weatherVisibility==2,"Apply should save sand haze");
    VrSettingsPanel weatherRestart;weatherRestart.initialize(profile,fonts);
    check(weatherRestart.weatherVisibility()==2,"Saved weather should survive a restart");
    click(967,215);click(98,674);panel.close();panel.open();
    for(int i=0;i<10;++i){
        click(48+97*i,104);match(i);
        if(i!=9)match(i,false,0,80,160);
        for(int part=1;part<pcvrPageParts();++part){click(901,633);match(i,false,part);}
        if(i==7){click(896,44);match(7,true);}
    }
    using namespace CleanVR;
    SlotFrame frame;frame.valid=frame.focused=true;frame.head=Yaw(.45f);SetPosition(frame.head,{1,1.66f,3});
    auto sample=[&](){frame.tick=now+=12;return panel.updateSlots(frame);};
    auto putHand=[&](int hand,Mat pose,float squeeze){frame.hands[hand]={true,pose,squeeze};};
    sample();check(panel.preview()!=nullptr,"On-foot slot preview missing");match(9,false,0,-1,-1,1);
    putHand(0,panel.preview()->anchors[0],.75f);check(sample().hand==0,"Left grip did not grab");
    match(9,false,0,-1,-1,2);frame.hands[0].squeeze=0;sample();panel.close();panel.open();
    click(50,104);click(860,312);check(!panel.preferences().snapTurn,"Unapplied choice leaked into gameplay");
    click(98,674);check(panel.preferences().snapTurn&&!panel.preferences().smoothTurn,"Apply didn't select snap exclusively");
    click(967,361);click(98,674);check(panel.preferences().snapAngle==60,"Snap step or save incorrect");
    bool armed=true;float angle=panel.preferences().turn(1,0,.01f,false,armed);
    check(std::abs(angle+1.04719755f)<.00001f&&!armed,"Native snap angle");
    check(panel.preferences().turn(1,0,.01f,false,armed)==0,"Held stick caused repeated snap");
    panel.preferences().turn(0,0,.01f,false,armed);check(armed,"Center stick rearms snap");
    click(860,164);panel.close();panel.open();
    check(panel.preferences().pistolChest,"Close must discard unapplied holster change");
    click(149,102); // HUD rows 6 and 7 control scale and depth.
    click(966,415);click(966,465);click(100,677);
    check(std::abs(panel.preferences().hudScale-.90f)<.0001f&&panel.preferences().hudDepth==12.5f,"HUD dimensions");
    click(148,102);click(365,674);click(100,674);
    check(panel.preferences().hudDepth==12&&std::abs(panel.preferences().hudScale-.85f)<.0001f,"Reset this tab");
    click(650,103);click(850,165);click(850,365);click(100,674);
    check(!panel.preferences().virtualStock&&!panel.preferences().aimSmoothing,"Weapon stock and smoothing toggles");
    check(!panel.preferences().firingCameraShake&&panel.preferences().firingCameraStrength==25,"Native firing view defaults");
    click(520,314);click(967,314);check(!panel.preferences().firingCameraShake,"Unapplied firing shake affected game");
    click(100,674);check(panel.preferences().firingCameraShake&&panel.preferences().firingCameraStrength==30,"Handheld shake toggle and strength Apply");
    click(520,214);click(100,674);check(!panel.preferences().fireHaptics&&panel.preferences().firingCameraShake,"Firing vibration and camera settings coupled");
    check(panel.preferences().manualReload&&panel.preferences().magazineGuide,"Native reload defaults");
    click(850,465);check(panel.preferences().magazineGuide,"Unapplied magazine guide changed gameplay");
    click(100,674);check(panel.preferences().manualReload&&!panel.preferences().magazineGuide,"Guide tied to manual reload");
    click(850,415);click(100,674);check(!panel.preferences().manualReload&&!panel.preferences().magazineGuide,"Manual reload toggle");
    click(450,103);click(520,264);click(967,264);click(100,674);
    check(panel.preferences().sniperStabilization&&panel.preferences().sniperStability==65,"Sniper steadiness paired controls");
    click(533,103);
    check(panel.preferences().roomscale && std::abs(panel.preferences().roomscaleRadius-.18f)<1e-5f,"Room-scale defaults");
    click(850,214);click(967,264);
    check(panel.preferences().roomscale && std::abs(panel.preferences().roomscaleRadius-.18f)<1e-5f,"Room-scale edits leaked before Apply");
    click(100,674);
    check(!panel.preferences().roomscale && std::abs(panel.preferences().roomscaleRadius-.20f)<1e-5f,"Room-scale toggle and radius Apply");
    input(450,55,0);input(450,55,.56f);input(748,55,.48f);input(750,55,1);input(750,55,0);
    check(panel.render(now,rgba)&&rgba[3]==255,"Opacity drag and hysteresis");
    click(345,100);
    check(!panel.preferences().immersiveDriving&&panel.preferences().drivingPedalMode==0,"Original wheel and pedal defaults");
    click(515,165);click(967,165);
    check(!panel.preferences().immersiveDriving&&panel.preferences().drivingPedalMode==0,"Wheel or pedal selection leaked before Apply");
    click(98,674);
    check(panel.preferences().immersiveDriving&&panel.preferences().drivingPedalMode==1,"Wheel and stick pedals did not Apply");
    check(panel.preferences().gunnerPositionLock,"Original gunner position lock default");
    click(850,265);
    check(panel.preferences().gunnerPositionLock,"Gunner lock changed before Apply");
    click(98,674);
    check(!panel.preferences().gunnerPositionLock,"Gunner position lock toggle did not Apply");
    click(901,633);click(967,215);
    check(panel.preferences().vehicleLookSpeed==75,"Seat camera sensitivity changed before Apply");
    click(98,674);
    check(panel.preferences().vehicleLookSpeed==80,"Seat camera sensitivity did not advance by its original step");
    std::ifstream savedFile(profile);std::string contents((std::istreambuf_iterator<char>(savedFile)),{});savedFile.close();
    check(contents.find("immersive_driving 1")!=std::string::npos&&contents.find("driving_throttle 1")!=std::string::npos,"Wheel and pedal settings missing from profile");
    check(contents.find("opacity_percent 100")!=std::string::npos,"Release did not save opacity");
    click(884,674);check(!panel.active(),"Close button");
    VrSettingsPanel reopened;reopened.initialize(profile,fonts);reopened.open();
    check(reopened.preferences().immersiveDriving&&reopened.preferences().drivingPedalMode==1,"Wheel or pedal preference lost across restart");
    check(reopened.preferences().vehicleLookSpeed==80,"Seat camera sensitivity lost across restart");
    check(!reopened.preferences().gunnerPositionLock,"Gunner position lock lost across restart");
    check(!reopened.preferences().manualReload&&!reopened.preferences().magazineGuide,"Reload settings lost across restart");
    check(reopened.preferences().snapAngle==60&&reopened.preferences().snapTurn,"Restart lost changes");
    check(!reopened.preferences().roomscale && std::abs(reopened.preferences().roomscaleRadius-.20f)<1e-5f,"Restart lost room-scale settings");
    check(reopened.preferences().firingCameraShake&&reopened.preferences().firingCameraStrength==30&&!reopened.preferences().fireHaptics,"Restart lost camera or vibration choice");
    auto geometry=VrSettingsPanel::geometry();check(std::abs(geometry.width()-1.65f)<1e-5f&&geometry.distance==1.7f&&geometry.pointerLift==0,"Physical overlay placement");
    panel.close();panel.open();click(915,104);sample();
    const auto torso=panel.preview()->torso;
    frame.head=Yaw(-1.4f);SetPosition(frame.head,Position(torso));sample();
    check(Near(torso,panel.preview()->torso),"Looking around moved edit heading");
    auto edit=[&](int slot,bool chest,int hand,int variant){
        frame.hands[0].squeeze=frame.hands[1].squeeze=0;sample();
        check(panel.preview()->selected==slot&&panel.preview()->chest==chest,"Selected slot/holster mismatch");
        const auto original=panel.preview()->anchors[slot];
        auto grip=original;SetPosition(grip,Add(Position(original),{.12f,0,0}));
        putHand(hand,grip,.9f);check(sample().hand<0,"Distant grab accepted");
        putHand(hand,grip,0);sample();
        SetPosition(grip,Add(Position(original),{.032f,.011f,-.009f}));
        putHand(hand,grip,.8f);const auto grab=sample();
        check(grab.hand==hand&&grab.strength==.35f&&grab.milliseconds==45,"Native grab pulse");
        check(Near(original,panel.preview()->anchors[slot]),"Off-centre grip snapped item");
        const float angles[]={14.f+variant,-32.f+variant,27.f-variant};
        const auto targetLocal=SlotManipulation::Rotation(angles);auto target=Mul(targetLocal,torso);
        const auto base=InventoryGameplay::SlotBase(slot,.72f,chest);
        SetPosition(target,Point(Add(base,{.05f+variant*.01f,.08f,-.16f}),torso));
        const Mat gripTarget=Mul(Mul(grip,Inverse(original)),target);
        putHand(hand,gripTarget,.5f);sample();check(Near(target,panel.preview()->anchors[slot]),"Wrist and translation did not reach native target");
        putHand(hand,gripTarget,0);const auto release=sample();
        check(release.hand==hand&&release.strength==.2f&&release.milliseconds==30,"Native release pulse");
        click(100,675);
        check(Near(panel.preferences().slots.anchor(slot,chest,.72f,torso),target),"Applied item transform diverged from preview");
    };
    for(int slot=0;slot<7;++slot){
        edit(slot,true,slot%2,slot);
        if(slot==3){
            const auto chest=panel.preferences().slots.anchor(3,true,.72f,torso);
            click(640,595);edit(3,false,1,7);
            check(Near(panel.preferences().slots.anchor(3,true,.72f,torso),chest),"Left hip overwrote chest");
            click(830,595);sample();check(Near(chest,panel.preview()->anchors[3]),"Chest did not restore its pose");
            click(100,675);
        }
        click(910,163);sample();
    }
    const auto saved=panel.preferences().slots;
    click(350,676);sample();
    check(Near(VrSlotLayout{}.anchor(0,true,.72f,torso),panel.preview()->anchors[0]),"Reset selected slot to default");
    check(Near(saved.anchor(1,true,.72f,torso),panel.preview()->anchors[1]),"Reset changed neighbouring slot");
    panel.close();check(panel.preview()==nullptr,"Closing left a live preview");
    VrSettingsPanel restored;restored.initialize(profile,fonts);
    for(int i=0;i<8;++i){int slot=i==7?3:i;bool chest=i!=3;
        check(Near(saved.anchor(slot,chest,.72f,torso),restored.preferences().slots.anchor(slot,chest,.72f,torso)),"Profile reload lost placement");
    }
    panel.open();click(915,104);sample();putHand(1,panel.preview()->anchors[0],.8f);check(sample().hand==1,"Reopen grip");
    frame.focused=false;sample();check(!panel.preview(),"Focus loss left stale preview");
    frame.focused=true;++frame.origin;sample();check(Near(panel.preview()->torso,Level(frame.head)),"Origin change retained old edit heading");
    check(sample().hand<0,"Focus regain re-grabbed held controller");
    frame.valid=false;sample();check(!panel.preview(),"Dead/unspawned player could edit gear");
    click(825,105);click(967,510);click(98,675);
    check(std::abs(panel.preferences().slotRadius-.16f)<.0001f,"Gear plus and Apply did not change pickup radius");
    std::cout<<"BOUND "<<std::count(contents.begin(),contents.end(),'\n')<<" persisted native settings\n";
    VrPreferences defaults;armed=true;
    check(std::abs(defaults.turn(1,0,.1f,false,armed)+.06283185f)<.00001f,"Original PCVR smooth rate");
    check(defaults.turn(1,0,.1f,true,armed)==0,"Stick chord turned player");
    check(defaults.turn(.19f,0,.1f,false,armed)==0,"Turn deadzone");
    CombatFeedback::Shots cadence;
    auto pulses=handheldFeedback(cadence,1,1000,false,100);
    check(pulses[1].ms==38&&pulses[1].strength==.48f&&!pulses[0].ms,"Single-hand firing pulse differs");
    pulses=handheldFeedback(cadence,1,1005,true,100);
    check(!pulses[0].ms&&!pulses[1].ms,"Pellets vibrated twice");
    pulses=handheldFeedback(cadence,1,1100,true,150);
    check(pulses[1].ms==22&&std::abs(pulses[1].strength-.51f)<.0001f&&std::abs(pulses[0].strength-.2805f)<.0001f,"Supported rapid-fire strength");
    pulses=handheldFeedback(cadence,2,1100,true,0);check(!pulses[0].ms&&!pulses[1].ms,"Zero strength continued to rumble");
    CombatFeedback::Priority priority;
    check(priority.Accept(1,2,1200,85)&&!priority.Accept(1,0,1212,22)&&priority.Accept(0,0,1212,22)&&priority.Accept(1,0,1285,22),"Physical grab pulse priority or hand isolation");
    std::cout<<"PASS "<<checks<<" checks, "<<frames<<" PC GDI frames, worst differing pixels "<<worst<<"%\n";return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}}
