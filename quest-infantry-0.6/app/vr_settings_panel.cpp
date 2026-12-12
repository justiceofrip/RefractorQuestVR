#include "vr_settings_panel.h"
#include "pcvr/TurretControl.h"
#include "vr_text.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <stdexcept>
#include <string>

namespace {
struct LiveOption {unsigned page;bool toggle;const char *section,*key,*label,*help;float minimum,maximum,step,initial;};
#define VR_OPTION(page,member,toggle,section,key,label,help,lo,hi,step,initial) \
    {page,toggle,section,key,label,help,float(lo),float(hi),float(step),float(initial)},
constexpr LiveOption options[]={
#include "pcvr/LiveSettingsCatalog.inl"
};
#undef VR_OPTION
constexpr unsigned count=std::size(options);
constexpr int width=1024,height=800,firstRow=140,rowHeight=50,tabStep=97,tabWidth=91;
constexpr int opacityLeft=440,opacityLength=310,smallFont=0,normalFont=1,titleFont=2;
constexpr const char* pages[]={"General","HUD","Body","Vehicles","Scopes","Move","Weapons","Graphics","Gear","Slots"};
constexpr int pageCount=std::size(pages);
constexpr const char* slotNames[]={"Gadget 1 - left shoulder","Gadget 2 - right shoulder","Primary weapon - right hip","Secondary weapon - left hip","Grenade - right chest","Knife - waistband","Gadget 3 - behind head"};
constexpr const char* slotKeys[]={"left_shoulder","right_shoulder","primary","secondary","grenade","knife","rear_head","secondary_chest"};
constexpr int RGB(int r,int g,int b){return r|(g<<8)|(b<<16);}
template<size_t N,class... Args> void printTo(char (&out)[N],const char* format,Args... args){std::snprintf(out,N,format,args...);}
int findOption(const char* section,const char* key){
    for(unsigned i=0;i<count;++i)if(!std::strcmp(section,options[i].section)&&!std::strcmp(key,options[i].key))return int(i);
    return -1;
}
struct Glyph {int advance;std::vector<std::uint8_t> mask;};
using CleanVR::TurretModeHelp;
}

struct VrSettingsPanel::State {
    std::array<float,count> loaded{},values{};
    std::array<bool,count> changed{},supported{};
    std::array<std::array<Glyph,95>,3> fonts;
    std::map<VrTextKey,std::vector<VrTextRun>> textAtlas;
    VrPreferences prefs;
    std::filesystem::path profile;
    std::vector<std::uint8_t>* canvas=nullptr;
    bool active=false,dirty=true,armed=false,pressed=false,graphicsAdvanced=false,opacityDrag=false;
    bool slotPreviewVisible=false,opacityPending=false;
    CleanVR::SlotManipulation::Drag slotDrag;
    SlotPreview preview;
    std::uint64_t previewOrigin=0;
    int slotIndices[8][6]{};
    int hipHeightOption=findOption("inventory","hip_below_head");
    int page=0,pagePart=0,px=-1,py=-1,drag=-1,repeat=-1,repeatDirection=0,selectedSlot=0;
    int opacityOption=findOption("menu","opacity_percent"),pistolChestOption=findOption("inventory","pistol_chest");
    int weatherOption=findOption("graphics","weather_visibility");
    std::uint64_t repeatAt=0,lastDraw=0;
    char status[180]{};
    int RowsPerPage()const{return 8;}
    bool ChestHolster()const{return values[pistolChestOption]>.5f;}
    int SlotOption(int slot,int axis)const{return slotIndices[VrSlotLayout::index(slot,ChestHolster())][axis];}
    int RotationOption(int slot,int axis)const{return SlotOption(slot,axis+3);}
    void settings(){
        auto bind=[&](const char* section,const char* key,auto& target){
            const int i=findOption(section,key);
            if(i<0)throw std::logic_error("PCVR settings catalog mismatch");
            supported[i]=true;target=loaded[i];
        };
        supported[opacityOption]=true;
        bind("graphics","weather_visibility",prefs.weatherVisibility);
        constexpr const char* suffix[]={"x","y","z","pitch","yaw","roll"};
        for(int slot=0;slot<8;++slot)for(int axis=0;axis<6;++axis){
            const auto key=std::string(slotKeys[slot])+"_"+suffix[axis];
            auto& placement=prefs.slots.placements[slot];
            bind("inventory_slots",key.c_str(),axis<3?placement.offset[axis]:placement.rotation[axis-3]);
            slotIndices[slot][axis]=findOption("inventory_slots",key.c_str());
        }
        bind("vehicle","flight_speed",prefs.flightStickSpeed);
        bind("vehicle","gunner_position_lock",prefs.gunnerPositionLock);
        bind("vehicle","turret_control",prefs.turretControl);
        bind("vehicle","aim_stick_speed",prefs.vehicleLookSpeed);
        bind("vehicle","immersive_driving",prefs.immersiveDriving);
        bind("vehicle","driving_throttle",prefs.drivingPedalMode);
        bind("input","smooth_turn",prefs.smoothTurn);bind("input","turn_speed",prefs.turnSpeed);
        bind("input","snap_turn",prefs.snapTurn);bind("input","snap_angle",prefs.snapAngle);
        bind("hud","scale",prefs.hudScale);bind("hud","depth",prefs.hudDepth);
        bind("inventory","pistol_chest",prefs.pistolChest);bind("inventory","hip_below_head",prefs.hipHeight);
        bind("inventory","body_slots",prefs.bodySlots);bind("input","hmd_movement",prefs.headMovement);
        bind("input","roomscale",prefs.roomscale);bind("input","roomscale_radius",prefs.roomscaleRadius);
        bind("inventory","slot_radius",prefs.slotRadius);
        bind("inventory","physical_defib",prefs.physicalDefib);
        bind("reload","manual",prefs.manualReload);
        bind("reload","magazine_guide",prefs.magazineGuide);
        bind("haptics","firing",prefs.fireHaptics);bind("haptics","handheld_strength",prefs.hapticPercent);
        bind("camera","firing_shake",prefs.firingCameraShake);bind("camera","firing_shake_strength",prefs.firingCameraStrength);
        bind("hands","virtual_stock",prefs.virtualStock);bind("hands","aim_smoothing",prefs.aimSmoothing);
        bind("scopes","sniper_stabilization",prefs.sniperStabilization);bind("scopes","sniper_stability",prefs.sniperStability);
    }
    void load(const std::filesystem::path& file,const std::vector<std::uint8_t>& data){
        if(data.size()<4||std::memcmp(data.data(),"BFG1",4))throw std::runtime_error("Missing PCVR menu glyphs");
        size_t pos=4;
        for(auto& face:fonts)for(auto& glyph:face){
            if(pos>=data.size())throw std::runtime_error("Truncated PCVR font");
            glyph.advance=data[pos++];const size_t length=(glyph.advance+2)*36;
            if(glyph.advance<1||glyph.advance>61||length>data.size()-pos)throw std::runtime_error("Invalid PCVR glyph");
            glyph.mask.assign(data.begin()+pos,data.begin()+pos+length);pos+=length;
        }
        if(data.size()-pos<4||std::memcmp(data.data()+pos,"GDI1",4))throw std::runtime_error("Missing PCVR text runs");
        pos+=4;textAtlas.clear();
        auto read=[&](){
            if(data.size()-pos<4)throw std::runtime_error("Truncated PCVR text");
            std::uint32_t value;std::memcpy(&value,data.data()+pos,4);pos+=4;return value;
        };
        while(unsigned length=read()){
            if(length>4096||length>data.size()-pos)throw std::runtime_error("Invalid PCVR text key");
            std::string text(reinterpret_cast<const char*>(data.data()+pos),length);pos+=length;
            unsigned font=read(),clip=read(),fg=read(),bg=read();VrTextRun run;run.baseAlpha=read();
            unsigned spans=read();if(font>=3||clip>width||spans>width*37)throw std::runtime_error("Invalid PCVR text run");
            run.spans.reserve(spans);
            for(unsigned k=0;k<spans;++k){
                VrTextSpan span;span.x=read();span.y=read();unsigned n=read();
                if(span.y>=37||span.x>clip||n>clip+1-span.x||n>(data.size()-pos)/4)throw std::runtime_error("Invalid PCVR text span");
                span.rgba.resize(n);std::memcpy(span.rgba.data(),data.data()+pos,n*4);pos+=n*4;
                run.spans.push_back(std::move(span));
            }
            textAtlas[{std::move(text),font,clip,fg,bg}].push_back(std::move(run));
        }
        if(pos!=data.size())throw std::runtime_error("Unexpected trailing PCVR text");
        profile=file;
        for(unsigned i=0;i<count;++i)loaded[i]=options[i].initial;
        std::ifstream in(file);std::string section,key;float value;
        while(in>>section>>key>>value){
            int i=findOption(section.c_str(),key.c_str());if(i<0)continue;
            const auto& o=options[i];if(std::isfinite(value)&&value>=o.minimum&&value<=o.maximum&&(!o.toggle||value==0||value==1)
                &&(i!=weatherOption||value==std::round(value)))loaded[i]=value;
        }
        settings();
    }
    void save(bool opacityOnly){
        const auto temp=profile.string()+".tmp";
        auto next=loaded;
        for(unsigned i=0;i<count;++i)if(changed[i]&&(!opacityOnly||int(i)==opacityOption))next[i]=values[i];
        std::ofstream out(temp,std::ios::trunc);
        out<<std::fixed<<std::setprecision(4);
        for(unsigned i=0;i<count;++i)if(supported[i])out<<options[i].section<<' '<<options[i].key<<' '<<next[i]<<'\n';
        out.close();std::error_code error;
        if(out)std::filesystem::rename(temp,profile,error);
        if(!out||error){std::strcpy(status,"Save failed. Retry Apply.");dirty=true;return;}
        loaded=next;for(unsigned i=0;i<count;++i)changed[i]=std::abs(values[i]-loaded[i])>.0001f;
        settings();std::strcpy(status,opacityOnly?"Menu opacity saved. No Apply needed.":"Saved. Settings are now active.");dirty=true;
    }
    void Apply(){if(HasChanges())save(false);else{std::strcpy(status,"No changes to save.");dirty=true;}}
    void Close(){if(changed[opacityOption])save(true);active=false;slotDrag.Cancel();slotPreviewVisible=false;}
    void Change(unsigned i,float v){
        if(!supported[i]){std::strcpy(status,"This setting is awaiting standalone gameplay support.");dirty=true;return;}
        v=std::clamp(v,options[i].minimum,options[i].maximum);if(values[i]==v)return;
        values[i]=v;changed[i]=std::abs(v-loaded[i])>.0001f;
        if(values[i]>.5f&&(!strcmp(options[i].key,"snap_turn")||!strcmp(options[i].key,"smooth_turn"))){
            int other=findOption("input",!strcmp(options[i].key,"snap_turn")?"smooth_turn":"snap_turn");
            values[other]=0;changed[other]=loaded[other]!=0;
        }
        if(int(i)==opacityOption)opacityPending=changed[i];
        dirty=true;
        if(int(i)==weatherOption)std::strcpy(status,"Lighting and weather preview live. Apply to keep your choices.");
        else std::strcpy(status,int(i)==opacityOption?"Menu opacity is live. Release the trigger to save automatically.":"Changes selected. Click Apply to save and use them.");
    }
    void Reset(unsigned i){if(supported[i])Change(i,options[i].initial);}
    const char* NamedChoice(const char* key,int v)const{
        if(!strcmp(key,"time_of_day"))return "Map default";
        static constexpr const char* weather[]={"Map default","Mist","Sand haze"};
        if(!strcmp(key,"weather_visibility")&&v>=0&&v<3)return weather[v];
        return !strcmp(key,"turret_control")?CleanVR::TurretModeName(float(v)):nullptr;
    }
    void Step(unsigned i,int direction){
        if(int(i)==weatherOption){Change(i,float((int(values[i])+direction+3)%3));return;}
        Change(i,options[i].toggle||IsSelector(options[i].key)?(values[i]>.5f?0.f:1.f):values[i]+options[i].step*direction);
    }
    unsigned alpha(unsigned a)const{return a+((255-a)*unsigned(std::round(values[opacityOption]))+50)/100;}
    void Box(int x,int y,int w,int h,int color,unsigned opacity=180){
        int x0=std::max(x,0),y0=std::max(y,0),x1=std::min(x+w,width),y1=std::min(y+h,height);
        if(x1<=x0||y1<=y0)return;
        const std::uint32_t pixel=unsigned(color)|(alpha(opacity)<<24);
        auto* row=canvas->data()+4*(width*y0+x0);
        for(int i=0;i<x1-x0;++i)std::memcpy(row+4*i,&pixel,4);
        for(int j=1;j<y1-y0;++j)std::memcpy(row+4*width*j,row,4*(x1-x0));
    }
    void Text(const char* input,int x,int y,int w,int font,int color){
        if(!input || x<0 || y<0 || x>=width || y>=height || w<=0)return;
        const auto* background=canvas->data()+4*(width*y+x);
        auto entry=textAtlas.find({input,unsigned(font),unsigned(w),unsigned(color),unsigned(RGB(background[0],background[1],background[2]))});
        if(entry!=textAtlas.end())for(const auto& run:entry->second)if(alpha(run.baseAlpha)==background[3]){
            const unsigned percent=unsigned(std::round(values[opacityOption]));
            for(const auto& span:run.spans){
                const int sy=y+span.y,sx=x+span.x;
                if(sy<0||sy>=height||sx<0||sx+int(span.rgba.size())>width)continue;
                auto* dst=canvas->data()+4*(sy*width+sx);
                for(auto pixel:span.rgba){
                    unsigned a=pixel>>24;pixel=(pixel&0xffffff)|((a+((255-a)*percent+50)/100)<<24);
                    std::memcpy(dst,&pixel,4);dst+=4;
                }
            }return;
        }
        std::string text=input;auto& face=fonts[font];
        auto glyph=[&](char c)->const Glyph&{return face[(c>=32&&c<=126?c:'?')-32];};
        int advance=0;for(char c:text)advance+=glyph(c).advance;
        if(advance>w){int dots=glyph('.').advance*3;while(!text.empty()&&advance+dots>w){advance-=glyph(text.back()).advance;text.pop_back();}text+="...";}
        for(int shadow=1;shadow>=0;--shadow){
            int pen=x+shadow;
            for(char c:text){const auto& g=glyph(c);const int stride=g.advance+2;
                for(int j=0;j<36;++j)for(int k=0;k<stride;++k){
                    unsigned m=g.mask[j*stride+k];int sx=pen+k-1,sy=y+j+shadow;
                    if(!m||sx<0||sx>=width||sy<0||sy>=height||sx>=x+w+shadow)continue;
                    auto* dst=canvas->data()+4*(sy*width+sx);
                    for(int channel=0;channel<4;++channel){
                        unsigned target=channel==3?255:shadow?0:(color>>(8*channel))&255;
                        dst[channel]=std::uint8_t((dst[channel]*(255-m)+target*m+127)/255);
                    }
                }
                pen+=g.advance;
            }
        }
    }
#include "pcvr/VrMenuWidgets.inl"
};

VrSettingsPanel::VrSettingsPanel():state(std::make_unique<State>()){}
VrSettingsPanel::~VrSettingsPanel()=default;
void VrSettingsPanel::initialize(const std::filesystem::path& file,const std::vector<std::uint8_t>& fonts){state->load(file,fonts);}
void VrSettingsPanel::open(){
    auto& s=*state;s.active=s.dirty=true;s.page=s.pagePart=0;s.graphicsAdvanced=s.opacityDrag=false;
    s.armed=s.pressed=s.opacityPending=false;s.drag=s.repeat=s.px=s.py=-1;s.values=s.loaded;s.changed.fill(false);s.lastDraw=0;
    std::strcpy(s.status,"Choose settings, then Apply. Closing will recenter your view.");
}
void VrSettingsPanel::close(){if(state->active)state->Close();}
bool VrSettingsPanel::active()const{return state->active;}
int VrSettingsPanel::weatherVisibility()const{
    return state->active?int(state->values[state->weatherOption]):state->prefs.weatherVisibility;
}
const SlotPreview* VrSettingsPanel::preview()const{
    const auto& s=*state;
    return s.active&&s.page==9&&s.slotPreviewVisible?&s.preview:nullptr;
}
SlotHaptic VrSettingsPanel::updateSlots(const CleanVR::SlotFrame& frame){
    using namespace CleanVR;
    auto& s=*state;
    if(!s.active||s.page!=9||!frame.valid||!frame.focused||!Rigid(frame.head)){
        s.slotDrag.Cancel();if(s.slotPreviewVisible)s.dirty=true;
        s.slotPreviewVisible=false;return {};
    }
    auto& preview=s.preview;
    if(!s.slotPreviewVisible||s.previewOrigin!=frame.origin){
        preview.torso=Level(frame.head);s.previewOrigin=frame.origin;s.slotDrag.Cancel();s.dirty=true;
    }
    SetPosition(preview.torso,Position(frame.head));
    s.slotPreviewVisible=true;preview.selected=s.selectedSlot;preview.chest=s.ChestHolster();
    const float height=s.values[s.hipHeightOption];
    SlotHaptic pulse;
    for(int i=0;i<7;++i){
        SlotPlacement p;
        for(int axis=0;axis<3;++axis){
            p.offset[axis]=s.values[s.SlotOption(i,axis)];p.rotation[axis]=s.values[s.RotationOption(i,axis)];
        }
        const Vec base=InventoryGameplay::SlotBase(i,height,preview.chest);
        auto& anchor=preview.anchors[i];
        anchor=SlotManipulation::Anchor(base,p.offset,p.rotation,preview.torso);
        if(i!=s.selectedSlot)continue;
        const int previousHand=s.slotDrag.hand;
        const auto event=s.slotDrag.Update(frame,i+(preview.chest?7:0),anchor,preview.torso,base,p.offset,p.rotation);
        using Event=SlotManipulation::Event;
        if(event==Event::Grabbed){pulse={s.slotDrag.hand,.35f,45};s.dirty=true;}
        if(event==Event::Moved||event==Event::Released){
            for(int axis=0;axis<3;++axis){
                s.Change(s.SlotOption(i,axis),p.offset[axis]);s.Change(s.RotationOption(i,axis),p.rotation[axis]);
            }
            anchor=SlotManipulation::Anchor(base,p.offset,p.rotation,preview.torso);
            if(event==Event::Released){pulse={previousHand,.2f,30};s.dirty=true;}
        }
        if(event==Event::Cancelled){std::strcpy(s.status,"Placement paused. Release grip, then grab the bubble again.");s.dirty=true;}
    }
    return pulse;
}
const VrPreferences& VrSettingsPanel::preferences()const{return state->prefs;}
void VrSettingsPanel::input(MenuHit hit,float trigger,bool tracked,std::uint64_t now){
    auto& s=*state;if(!s.active)return;
    bool valid=tracked&&hit.valid&&std::isfinite(hit.u+hit.v)&&hit.u>=0&&hit.u<=1&&hit.v>=0&&hit.v<=1;
    int x=valid?int(hit.u*(width-1)):-1,y=valid?int(hit.v*(height-1)):-1;
    if(x!=s.px||y!=s.py)s.dirty=true;s.px=x;s.py=y;
    if(!tracked||!std::isfinite(trigger)){s.pressed=s.armed=s.opacityDrag=false;s.drag=s.repeat=-1;return;}
    const bool pressed=trigger>(s.pressed?.4f:.55f);
    if(trigger<=.4f)s.armed=true;
    if(trigger<=.4f&&s.opacityPending){s.opacityPending=false;if(s.changed[s.opacityOption])s.save(true);}
    if(pressed&&!s.pressed&&s.armed&&valid&&s.slotDrag.hand<0){s.Click(now);if(!s.active)return;}
    if(!pressed||!valid){s.drag=s.repeat=-1;s.opacityDrag=false;}
    if(s.opacityDrag)s.SlideOpacity();
    if(s.drag>=0)s.Slide(unsigned(s.drag));
    if(s.repeat>=0){
        int row=s.OptionRow(unsigned(s.repeat))-s.pagePart*s.RowsPerPage();
        if(!s.Inside(s.repeatDirection<0?s.MinusLeft(s.repeat):946,firstRow+row*rowHeight+5,42,40))s.repeat=-1;
        else if(now>=s.repeatAt){s.Step(s.repeat,s.repeatDirection);s.repeatAt=now+90;}
    }
    s.pressed=pressed;
}
bool VrSettingsPanel::render(std::uint64_t now,std::vector<std::uint8_t>& rgba){
    auto& s=*state;if(!s.active||!s.dirty||(s.lastDraw&&now-s.lastDraw<33))return false;
    rgba.resize(width*height*4);s.canvas=&rgba;s.Draw();s.canvas=nullptr;s.dirty=false;s.lastDraw=now;return true;
}
MenuPanel VrSettingsPanel::geometry(){MenuPanel p;p.distance=1.7f;p.scale=(1.65f-1.15f)/1.55f;p.aspect=1024.f/800;p.pointerLift=0;return p;}
float VrPreferences::turn(float x,float y,float seconds,bool chord,bool& armed)const{
    constexpr float rad=.01745329252f,deadzone=.22f;
    if(!std::isfinite(x+y+seconds))return 0;
    if(std::abs(x)<deadzone)armed=true;
    if(chord||!armed||(std::abs(y)>.70f&&std::abs(y)>std::abs(x)))return 0;
    if(snapTurn&&std::abs(x)>.70f){armed=false;return -std::copysign(snapAngle*rad,x);}
    if(!smoothTurn||snapTurn||seconds<=0||seconds>.1f||std::abs(x)<=deadzone)return 0;
    float axis=(std::min(std::abs(x),1.f)-deadzone)/(1.f-deadzone);
    return -std::copysign(axis*turnSpeed*.15f*seconds*rad,x);
}
