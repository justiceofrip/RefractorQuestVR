#include "frontend.h"
#include <cmath>
#include <map>
std::string itemLabel(const std::string& name){
    static const std::map<std::string,std::string> labels={{"ammokit","Ammunition bag"},{"at_mine","Anti-tank mine"},{"c4_explosives","C4 explosives"},{"defibrillator","Defibrillator"},{"hgr_smoke","Smoke grenade"},{"kni_knife","Knife"},{"medikit","Medic bag"},{"usatp_predator","SRAW launcher"},{"ushgr_m67","M67 grenade"},{"uslmg_m249saw","M249 SAW"},{"usmin_claymore","Claymore"},{"uspis_92fs","92FS pistol"},{"uspis_92fs_silencer","Silenced 92FS"},{"usrgl_m203","M203 launcher"},{"usrif_m16a2","M16A2"},{"usrif_m203","M16A2 / M203"},{"usrif_m24","M24"},{"usrif_m4","M4"},{"usrif_mp5_a3","MP5A3"},{"usrif_remington11-87","Remington 11-87"},{"wrench","Repair wrench"}};
    auto found=labels.find(name);return found==labels.end()?name:found->second;
}
std::string FrontEnd::title()const{switch(page){case MenuPage::Home:return "BATTLEFIELD 2 VR";case MenuPage::Maps:return "SINGLE PLAYER";case MenuPage::Kits:return "SELECT KIT";case MenuPage::Controls:return "CONTROLS";case MenuPage::Pause:return "PAUSED";default:return "";}}
std::string FrontEnd::subtitle()const{switch(page){case MenuPage::Home:return "Quest standalone | Infantry development build 0.5";case MenuPage::Maps:return "Select a prepared battlefield";case MenuPage::Kits:return "USMC | Original default loadouts";case MenuPage::Pause:return "The encounter is paused. Choose Resume to continue.";case MenuPage::Controls:return "Point with the right controller and press the trigger to select.";default:return "";}}
std::vector<MenuRow> FrontEnd::rows()const{
    std::vector<MenuRow> result;
    auto row=[&](float y,const char* label,int action){result.push_back({150,y,400,54,label,action});};
    switch(page){
        case MenuPage::Home:row(240,"SINGLE PLAYER",1);row(310,"CONTROLS",3);row(380,"QUIT",9);break;
        case MenuPage::Maps:row(240,"STRIKE AT KARKAND",2);row(540,"BACK",0);break;
        case MenuPage::Kits:{const char* labels[]={"SPECIAL FORCES","SNIPER","ASSAULT","SUPPORT","ENGINEER","MEDIC","ANTI-TANK"};for(unsigned i=0;i<7;i++)result.push_back({150,206.f+i*45,350,39,labels[i],100+int(i),true,kit==i});result.push_back({810,540,320,54,"DEPLOY",4});row(540,"BACK TO MAPS",1);break;}
        case MenuPage::Pause:row(240,"RESUME",5);row(310,"LOADOUT / NEW ROUND",2);row(380,"CONTROLS",3);row(450,"MAIN MENU",6);break;
        case MenuPage::Controls:row(568,"BACK",7);break;
        default:break;
    }
    return result;
}
void FrontEnd::toggle(){if(page==MenuPage::Playing)page=MenuPage::Pause;else if(page==MenuPage::Pause)page=MenuPage::Playing;else page=MenuPage::Home;cancelInput();}
MenuCommand FrontEnd::click(float x,float y,bool held){
    if(!held){pressed=false;releaseRequired=false;return MenuCommand::None;}
    if(pressed||releaseRequired)return MenuCommand::None;pressed=true;
    if(!std::isfinite(x)||!std::isfinite(y))return MenuCommand::None;
    for(const auto& row:rows())if(row.enabled&&x>=row.x&&x<row.x+row.w&&y>=row.y&&y<row.y+row.h){
        int a=row.action;message.clear();
        if(a>=100&&a<107){kit=a-100;return MenuCommand::None;}
        switch(a){case 0:page=MenuPage::Home;break;case 1:page=MenuPage::Maps;break;case 2:page=MenuPage::Kits;break;case 3:page=MenuPage::Controls;break;
            case 4:page=MenuPage::Playing;cancelInput();return MenuCommand::Deploy;
            case 5:page=MenuPage::Playing;cancelInput();return MenuCommand::Resume;
            case 6:page=MenuPage::Home;return MenuCommand::ReturnHome;
            case 7:page=MenuPage::Home;break;case 9:return MenuCommand::Quit;}
        return MenuCommand::None;
    }
    return MenuCommand::None;
}
