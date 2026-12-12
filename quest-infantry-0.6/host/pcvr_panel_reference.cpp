#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <fstream>
#include <map>
#include "vr_text.h"
#include "pcvr/TurretControl.h"

namespace {
bool collecting=false;
std::map<VrTextKey,std::vector<VrTextRun>> textAtlas;
using namespace CleanVR;
struct LiveOption {unsigned page;bool toggle;const char *section,*key,*label,*help;float minimum,maximum,step,initial;};
#define VR_OPTION(p,member,b,s,k,l,h,lo,hi,step,init) {p,b,s,k,l,h,float(lo),float(hi),float(step),float(init)},
constexpr LiveOption catalog[]={
#include "pcvr/LiveSettingsCatalog.inl"
};
#undef VR_OPTION
constexpr unsigned N=std::size(catalog);
float values[N]{};bool changed[N]{};
int page=0,pagePart=0,px=-1,py=-1,drag=-1,repeat=-1,selectedSlot=0,opacityOption=-1;
bool opacityDrag=false,graphicsAdvanced=false,slotPreviewVisible=false;
constexpr int opacityLeft=440,opacityLength=310;
char status[180]="Choose settings, then Apply. Closing will recenter your view.";
struct {int hand=-1;} slotDrag;
bool chestSelection=true;
bool ChestHolster(){return chestSelection;}
namespace Atmosphere {const char* TimeName(int){return "Map default";}}
#include "pcvr_gdi_reference.inl"
}

std::vector<std::uint8_t> pcvrReference(int tab,bool advanced,int part,int x,int y,int editState,int weatherPreview){
    slotPreviewVisible=editState!=0;slotDrag.hand=editState==2?0:-1;
    options=catalog;count=N;page=tab;graphicsAdvanced=advanced;pagePart=part;px=x;py=y;
    strcpy_s(status,weatherPreview<0?"Choose settings, then Apply. Closing will recenter your view.":
                 "Lighting and weather preview live. Apply to keep your choices.");
    for(unsigned i=0;i<N;++i){
        values[i]=options[i].initial;changed[i]=false;
        if(!strcmp(options[i].key,"opacity_percent"))opacityOption=int(i);
        if(weatherPreview>=0&&!strcmp(options[i].key,"weather_visibility")){
            values[i]=float(weatherPreview);changed[i]=values[i]!=options[i].initial;
        }
    }
    if(!Canvas())throw std::runtime_error("Windows PCVR GDI canvas unavailable");
    Draw();
    const auto* bgra=static_cast<std::uint8_t*>(pixels);
    std::vector<std::uint8_t> rgba(bgra,bgra+width*height*4);
    for(size_t i=0;i<rgba.size();i+=4)std::swap(rgba[i],rgba[i+2]);
    FreeCanvas();return rgba;
}
int pcvrPageParts(){return PageParts();}

void exportPcvrText(const char* path){
    pcvrReference(0,false,0,-1,-1,0,-1);
    if(!Canvas())throw std::runtime_error("Windows text export unavailable");
    collecting=true;
    page=7;pagePart=0;graphicsAdvanced=false;
    for(unsigned i=0;i<N;++i)if(!strcmp(options[i].key,"weather_visibility")){
        strcpy_s(status,"Lighting and weather preview live. Apply to keep your choices.");
        for(int weather=0;weather<=2;++weather){
            values[i]=float(weather);changed[i]=values[i]!=options[i].initial;Draw();
        }
        values[i]=options[i].initial;changed[i]=false;
        strcpy_s(status,"Choose settings, then Apply. Closing will recenter your view.");
    }
    for(page=0;page<pageCount;++page)for(int advanced=0;advanced<=(page==7?1:0);++advanced){
        graphicsAdvanced=advanced!=0;
        for(pagePart=0;pagePart<PageParts();++pagePart){
            px=py=-1;Draw();
            for(int row=0;row<RowsPerPage();++row)for(int x:{80,510,608,967}){
                px=x;py=firstRow+row*rowHeight+20;Draw();
            }
            if(page==9){
                for(selectedSlot=0;selectedSlot<7;++selectedSlot){
                    Draw();if(selectedSlot==3){chestSelection=false;Draw();chestSelection=true;}
                }
                selectedSlot=0;slotPreviewVisible=true;Draw();slotDrag.hand=1;Draw();
                slotDrag.hand=-1;slotPreviewVisible=false;
            }
        }
    }
    page=pagePart=selectedSlot=0;graphicsAdvanced=false;
    for(int i=0;i<pageCount;++i){px=40+i*tabStep;py=101;Draw();}
    for(const char* message:{"Saved. Settings are now active.","No changes to save.","Changes selected. Click Apply to save and use them.",
        "Menu opacity saved. No Apply needed.","Menu opacity is live. Release the trigger to save automatically.",
        "This setting is awaiting standalone gameplay support.","Save failed. Retry Apply.",
        "Placement paused. Release grip, then grab the bubble again."}){
        strcpy_s(status,message);Draw();
    }
    for(int i=0;i<=100;++i){values[opacityOption]=float(i);Draw();}
    FreeCanvas();collecting=false;
    std::ofstream out(path,std::ios::binary|std::ios::app);out.write("GDI1",4);
    auto put=[&](std::uint32_t value){out.write(reinterpret_cast<const char*>(&value),4);};
    for(auto& [key,runs]:textAtlas)for(auto& run:runs){
        const auto& [text,font,clip,fg,bg]=key;put(unsigned(text.size()));out.write(text.data(),text.size());
        put(font);put(clip);put(fg);put(bg);put(run.baseAlpha);put(unsigned(run.spans.size()));
        for(auto& span:run.spans){put(span.x);put(span.y);put(unsigned(span.rgba.size()));out.write(reinterpret_cast<const char*>(span.rgba.data()),span.rgba.size()*4);}
    }
    put(0);out.close();if(!out)throw std::runtime_error("Cannot write PCVR text atlas");
}
