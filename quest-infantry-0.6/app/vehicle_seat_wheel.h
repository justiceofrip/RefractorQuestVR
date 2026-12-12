#pragma once
#include "pcvr/VrPoseMath.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

class VehicleSeatWheel {
    static constexpr float pi=3.14159265358979323846f,step=pi/4;
    static constexpr int pixels=512,frameBytes=pixels*pixels*4;
    std::vector<std::uint8_t> atlas;
    bool armed=false,dirty=false,visible=false;
    int choice=-1,shown=-1,cursorX=256,cursorY=256;
    std::uint64_t lastSample=0,lastDraw=0,identity=0,origin=0,until=0;
public:
    bool active=false;
    CleanVR::Mat panel{};
    struct Result { int seat=-1; float haptic=0; unsigned ms=0; bool consumed=false; };
    void load(const std::uint8_t* data,size_t size){
        if(!data || size!=9*frameBytes+121)throw std::runtime_error("Invalid seat wheel atlas");
        atlas.assign(data,data+size);
    }
    void close(){active=armed=dirty=visible=false;choice=shown=-1;cursorX=cursorY=256;lastDraw=until=0;}
    Result update(bool eligible,bool y,std::uint64_t vehicleSeat,std::uint64_t space,std::uint64_t now,
                  const CleanVR::Mat& head,const CleanVR::Mat& hand){
        using namespace CleanVR;
        if(!eligible || !Rigid(head) || !Rigid(hand) ||
           ((active||until)&&(identity!=vehicleSeat||origin!=space||now<lastSample||now-lastSample>250))){
            bool owned=active||until;close();return {-1,0,0,owned};
        }
        lastSample=now;
        if(until){if(now>=until)close();return {-1,0,0,true};}
        if(!active){
            if(!y){armed=true;return {};}
            if(!armed)return {};
            armed=false;
            const Vec position=Position(hand),delta=Sub(position,Position(head));
            const Vec away=std::hypot(delta.x,delta.z)<.08f?Row(Level(head),2):Unit({delta.x,0,delta.z});
            const float tilt=50*pi/180;
            const Vec x=Unit(Cross({0,1,0},away));
            const Vec z=Add(Scale(away,std::sin(tilt)),{0,-std::cos(tilt),0});
            const Vec rows[]={x,Cross(z,x),z};panel=Identity();
            for(int i=0;i<3;++i){panel.m[i][0]=rows[i].x;panel.m[i][1]=rows[i].y;panel.m[i][2]=rows[i].z;}
            SetPosition(panel,position);
            if(!Rigid(panel)){close();return {};}
            active=dirty=true;identity=vehicleSeat;origin=space;return {-1,.18f,25,true};
        }
        const Vec p=Point(Position(hand),Inverse(panel));
        if(!std::isfinite(p.x+p.y+p.z)||Length(p)>.7f){close();return {-1,0,0,true};}
        const float radius=std::hypot(p.x,p.y);
        int next=-1;
        if(std::abs(p.z)<=.14f && radius>=(choice>=0?.035f:.045f) && radius<=.15f){
            float angle=std::atan2(p.x,p.y);if(angle<0)angle+=2*pi;
            next=int(std::floor((angle+step*.5f)/step))%8;
            if(choice>=0&&std::abs(std::remainder(angle-choice*step,2*pi))<step*.5f+.045f)next=choice;
        }
        Result event{-1,0,0,true};
        if(next!=choice){choice=next;dirty=true;if(next>=0){event.haptic=.12f;event.ms=18;}}
        int cx=int(std::lround(256+p.x*pixels/.32f)),cy=int(std::lround(256-p.y*pixels/.32f));
        if(std::abs(p.z)>.14f||cx<4||cy<4||cx>=pixels-4||cy>=pixels-4)cx=cy=-1;
        if(std::abs(cx-cursorX)>=2||std::abs(cy-cursorY)>=2){cursorX=cx;cursorY=cy;dirty=true;}
        if(!y){
            const int selected=visible&&choice==shown?choice:-1;close();
            if(selected>=0){until=now+120;event={selected,.28f,35,true};}
        }
        return event;
    }
    bool draw(std::uint64_t now,std::vector<std::uint8_t>& rgba)const{
        if(!active||!dirty||(lastDraw&&now-lastDraw<33))return false;
        const auto start=atlas.begin()+(choice+1)*frameBytes;
        rgba.assign(start,start+frameBytes);
        if(cursorX>=0)for(int y=0;y<11;++y)for(int x=0;x<11;++x){
            const int row=cursorY+y-5,column=cursorX+x-5;
            if(row<0||row>=pixels||column<0||column>=pixels||!atlas[9*frameBytes+y*11+x])continue;
            const std::uint8_t color[]{109,255,222,255};
            std::memcpy(rgba.data()+(row*pixels+column)*4,color,4);
        }
        return true;
    }
    void presented(std::uint64_t now){visible=true;dirty=false;shown=choice;lastDraw=now;}
};
