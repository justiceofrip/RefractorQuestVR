#pragma once
#include <string>
#include <vector>
#include "equipment.h"
enum class MenuPage { Home, Maps, Kits, Controls, Pause, Playing };
enum class MenuCommand { None, Deploy, Resume, ReturnHome, Quit };
struct MenuRow {float x,y,w,h;std::string label;int action;bool enabled=true,selected=false;};
class FrontEnd {
public:
    MenuPage page=MenuPage::Home;
    unsigned kit=5;
    bool active()const{return page!=MenuPage::Playing;}
    void toggle();
    MenuCommand click(float x,float y,bool held);
    void cancelInput(){releaseRequired=true;pressed=true;}
    std::vector<MenuRow> rows()const;
    std::string title()const;
    std::string subtitle()const;
    const std::string& notice()const{return message;}
    void setNotice(std::string value){message=std::move(value);}
private:
    bool pressed=false,releaseRequired=true;
    std::string message;
};
std::string itemLabel(const std::string& name);
