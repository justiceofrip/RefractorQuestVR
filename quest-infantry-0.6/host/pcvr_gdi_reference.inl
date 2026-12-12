constexpr int width=1024,height=800,firstRow=140,rowHeight=50;
constexpr float panelWidth=1.65f,panelHeight=panelWidth*height/width,distance=1.7f;
const char* pages[]={"General","HUD","Body","Vehicles","Scopes","Move","Weapons","Graphics","Gear","Slots"};
constexpr int pageCount=sizeof(pages)/sizeof(pages[0]),tabStep=97,tabWidth=91;

int RowsPerPage(){return 8;}
unsigned count=0;const LiveOption* options=nullptr;
const char* NamedChoice(const char* key,int value){
    static const char* weather[]={"Map default","Mist","Sand haze"};
    if(!strcmp(key,"time_of_day"))return Atmosphere::TimeName(value);
    if(!strcmp(key,"weather_visibility")&&value>=0&&value<3)return weather[value];
    if(!strcmp(key,"turret_control"))return TurretModeName((float)value);
    return nullptr;
}
bool IsSelector(const char* key){return !strcmp(key,"turret_control")||!strcmp(key,"driving_throttle")||!strcmp(key,"tank_shell_style")||!strcmp(key,"sniper_camera_style");}
bool PairedSlider(unsigned i){
    const auto& o=options[i];return (o.page==7&&(!strcmp(o.key,"model_detail_distance")||!strcmp(o.key,"scenery_detail_distance")||!strcmp(o.key,"view_distance_scale")))||
        (!strcmp(o.section,"haptics")&&(!strcmp(o.key,"damage_strength")||!strcmp(o.key,"handheld_strength")||!strcmp(o.key,"vehicle_strength")))||!strcmp(o.key,"driving_throttle")||!strcmp(o.key,"tank_shell_style")||!strcmp(o.key,"sniper_camera_style")||!strcmp(o.key,"sniper_stability")||!strcmp(o.key,"firing_shake_strength")||!strcmp(o.key,"vehicle_shake_strength");
}
int DistanceOption(unsigned i){
    const auto& o=options[i];
    const char* key=!strcmp(o.key,"enhanced_model_detail")?"model_detail_distance":!strcmp(o.key,"enhanced_scenery_detail")?"scenery_detail_distance":!strcmp(o.key,"enhanced_view_distance")?"view_distance_scale":
        !strcmp(o.key,"firing")?"handheld_strength":!strcmp(o.key,"vehicle_firing")?"vehicle_strength":!strcmp(o.key,"vehicle_damage")?"damage_strength":!strcmp(o.key,"immersive_driving")?"driving_throttle":!strcmp(o.key,"tank_shell_camera")?"tank_shell_style":!strcmp(o.key,"sniper_bullet_camera")?"sniper_camera_style":!strcmp(o.key,"sniper_stabilization")?"sniper_stability":!strcmp(o.key,"firing_shake")?"firing_shake_strength":!strcmp(o.key,"vehicle_firing_shake")?"vehicle_shake_strength":nullptr;
    if(key)for(unsigned j=0;j<count;++j)if(options[j].page==o.page&&!strcmp(options[j].key,key))return (int)j;
    return -1;
}
bool VisibleOption(const LiveOption& o){
    if(o.page!=(unsigned)page)return false;
    if(page!=7)return true;
    const bool advanced=!strcmp(o.key,"compatibility")||!strcmp(o.key,"adaptive_readback")||!strcmp(o.key,"steam_launch");
    return advanced==graphicsAdvanced;
}
bool VisibleRow(unsigned i){return VisibleOption(options[i])&&!PairedSlider(i);}
int OptionRow(unsigned i){
    int row=0;for(unsigned j=0;j<count;++j)if(VisibleRow(j)){
        if(j==i||DistanceOption(j)==(int)i)return row;++row;
    }return -1;
}
int SliderLeft(unsigned i){return PairedSlider(i)?648:488;}
int SliderLength(unsigned i){return PairedSlider(i)?192:246;}
int MinusLeft(unsigned i){return PairedSlider(i)?586:760;}

const char* slotNames[]={"Gadget 1 - left shoulder","Gadget 2 - right shoulder","Primary weapon - right hip","Secondary weapon - left hip","Grenade - right chest","Knife - waistband","Gadget 3 - behind head"};
const char* slotKeys[]={"left_shoulder","right_shoulder","primary","secondary","grenade","knife","rear_head"};
HDC dc=nullptr,alphaDc=nullptr;HBITMAP bitmap=nullptr,alphaBitmap=nullptr;HGDIOBJ originalBitmap=nullptr,originalAlphaBitmap=nullptr;void* pixels=nullptr;void* alphaPixels=nullptr;
HFONT normalFont=nullptr,smallFont=nullptr,titleFont=nullptr;

void GdiText(const char* value,int x,int y,int w,HFONT font,COLORREF color){
    const auto old=SelectObject(dc,font);SetTextColor(dc,color);RECT r{x,y,x+w,y+36};
    RECT shadow{r.left+1,r.top+1,r.right+1,r.bottom+1};SetTextColor(dc,RGB(0,0,0));
    DrawTextA(dc,value,-1,&shadow,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SetTextColor(dc,color);
    DrawTextA(dc,value,-1,&r,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);
    const auto oldAlpha=SelectObject(alphaDc,font);SetTextColor(alphaDc,RGB(255,255,255));
    DrawTextA(alphaDc,value,-1,&shadow,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    DrawTextA(alphaDc,value,-1,&r,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(alphaDc,oldAlpha);
}
void Box(int x,int y,int w,int h,COLORREF color,unsigned opacity=180){
    RECT r{x,y,x+w,y+h};HBRUSH brush=CreateSolidBrush(color);FillRect(dc,&r,brush);DeleteObject(brush);
    brush=CreateSolidBrush(RGB(opacity,opacity,opacity));FillRect(alphaDc,&r,brush);DeleteObject(brush);
}
#include "pcvr_text_capture.inl"
bool Inside(int x,int y,int w,int h){return px>=x&&px<x+w&&py>=y&&py<y+h;}
void Button(const char* label,int x,int y,int w,int h,bool selected=false,bool tab=false){
    Box(x,y,w,h,selected?RGB(24,108,132):Inside(x,y,w,h)?RGB(55,91,110):RGB(38,53,70));
    Text(label,x+(tab?8:14),y+(h-(tab?22:28))/2,w-(tab?12:24),tab?smallFont:normalFont,RGB(235,245,255));
}
void FreeCanvas(){
    if(dc&&originalBitmap)SelectObject(dc,originalBitmap);
    if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);
    if(alphaDc&&originalAlphaBitmap)SelectObject(alphaDc,originalAlphaBitmap);
    if(alphaBitmap)DeleteObject(alphaBitmap);if(alphaDc)DeleteDC(alphaDc);
    alphaDc=nullptr;alphaBitmap=nullptr;originalAlphaBitmap=nullptr;alphaPixels=nullptr;
    if(normalFont)DeleteObject(normalFont);if(smallFont)DeleteObject(smallFont);if(titleFont)DeleteObject(titleFont);
    dc=nullptr;bitmap=nullptr;originalBitmap=nullptr;normalFont=smallFont=titleFont=nullptr;pixels=nullptr;
}
bool Canvas(){
    if(dc)return true;
    dc=CreateCompatibleDC(nullptr);alphaDc=CreateCompatibleDC(nullptr);if(!dc||!alphaDc){FreeCanvas();return false;}
    BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=width;bi.bmiHeader.biHeight=-height;
    bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
    bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
    alphaBitmap=CreateDIBSection(alphaDc,&bi,DIB_RGB_COLORS,&alphaPixels,nullptr,0);
    if(!bitmap||!pixels||!alphaBitmap||!alphaPixels){FreeCanvas();return false;}
    originalBitmap=SelectObject(dc,bitmap);originalAlphaBitmap=SelectObject(alphaDc,alphaBitmap);
    SetBkMode(dc,TRANSPARENT);SetBkMode(alphaDc,TRANSPARENT);
    normalFont=CreateFontA(-22,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI");
    smallFont=CreateFontA(-18,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI");
    titleFont=CreateFontA(-32,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI");
    if(!normalFont||!smallFont||!titleFont){FreeCanvas();return false;}return true;
}

bool HasChanges(){for(unsigned i=0;i<count;++i)if(changed[i])return true;return false;}

int PageParts(){
    if(page==9)return 1;
    int rows=0;for(unsigned i=0;i<count;++i)if(VisibleRow(i))++rows;
    return std::max(1,(rows+RowsPerPage()-1)/RowsPerPage());
}

void DrawSlots(){
    Button("Previous",24,142,165,50);Button("Next",835,142,165,50);
    char label[128];sprintf_s(label,"%d / 7   %s",selectedSlot+1,selectedSlot==3?(ChestHolster()?"Pistol - chest":"Pistol - left hip"):slotNames[selectedSlot]);
    Text(label,214,153,615,normalFont,RGB(110,191,255));
    Box(24,220,976,338,RGB(22,34,47));
    Text("GRAB AND PLACE",44,243,930,titleFont,RGB(110,191,255));
    Text("1. Touch the blue bubble with either controller.",44,304,920,normalFont,RGB(236,243,250));
    Text("2. Hold that controller's grip to move the slot.",44,354,920,normalFont,RGB(236,243,250));
    Text("3. Turn your wrist to rotate the item, then release grip.",44,404,920,normalFont,RGB(236,243,250));
    Text("4. Click Apply to save your placement and rotation.",44,454,920,normalFont,RGB(236,243,250));
    Text(slotDrag.hand>=0?"Holding the slot. Move and rotate your hand.":slotPreviewVisible?"Blue bubble ready. Preview heading stays fixed while you look around.":"Spawn on foot to move your kit slots.",44,514,920,smallFont,RGB(115,223,211));
    if(selectedSlot==3){
        Text("Pistol holster",36,586,490,normalFont,RGB(236,243,250));
        Button("Left hip",560,576,195,48,!ChestHolster());Button("Chest",765,576,225,48,ChestHolster());
    }else Text("Choose another item with Previous / Next. Reset restores this slot only.",24,586,976,smallFont,RGB(171,192,207));
    Text("Each pistol placement keeps its own position and rotation. B discards unapplied edits.",24,625,976,smallFont,RGB(110,191,255));
}

void Draw(){
    Box(0,0,width,height,RGB(15,24,35),52);
    Text("BF2 VR SETTINGS",24,20,310,titleFont,RGB(237,247,255));
    Text("r194-T2",344,30,85,smallFont,RGB(135,174,196));
    const unsigned opacity=opacityOption>=0?(unsigned)std::round(values[opacityOption]):50;
    char opacityLabel[64];sprintf_s(opacityLabel,"Menu opacity: %u%%",opacity);
    Text(opacityLabel,opacityLeft,16,opacityLength,smallFont,RGB(213,247,255));
    const int opacityEnd=opacityLeft+(int)(opacityLength*opacity/100);
    Box(opacityLeft,54,opacityLength,6,RGB(49,65,83),210);
    Box(opacityLeft,54,opacityEnd-opacityLeft,6,RGB(46,179,199),255);
    Box(opacityEnd-3,47,7,20,RGB(213,247,255),255);
    for(int i=0;i<pageCount;++i)Button(pages[i],24+i*tabStep,82,tabWidth,44,page==i,true);
    int row=0,hovered=-1;char value[80];
    if(page==9)DrawSlots();
    else for(unsigned i=0;i<count;++i)if(VisibleRow(i)){
        const int visible=row++-pagePart*RowsPerPage();
        if(visible<0||visible>=RowsPerPage())continue;
        const auto& o=options[i];const int y=firstRow+visible*rowHeight,paired=DistanceOption(i);
        const bool hover=Inside(24,y,976,46);if(hover)hovered=paired>=0&&px>=586?paired:(int)i;
        Box(24,y,976,46,hover?RGB(29,61,73):RGB(22,34,47),hover?155:105);
        Text(o.label,36,y+10,o.toggle&&paired<0?710:435,normalFont,RGB(236,243,250));
        if(const char* choice=NamedChoice(o.key,(int)values[i])){
            Button("<",488,y+5,42,40);Button(">",946,y+5,42,40);
            sprintf_s(value,"%s%s",choice,changed[i]?" *":"");
            Button(value,536,y+5,404,40,true);continue;
        }
        if(o.toggle){const bool on=values[i]>.5f;const char* label=!strcmp(o.key,"body_slots")?(on?"Physical gear":"Button cycling"):!strcmp(o.key,"pistol_chest")?(on?"Chest":"Hip"):!strcmp(o.key,"hold_grip")?(on?"Hold grip":"Toggle grip"):(on?"On":"Off");Button(label,paired>=0?488:780,y+5,paired>=0?84:208,40,on);}
        if(paired>=0&&IsSelector(options[paired].key)){
            Button("<",586,y+5,42,40);Button(">",946,y+5,42,40);
            sprintf_s(value,"%s%s",!strcmp(options[paired].key,"tank_shell_style")?(values[paired]<.5f?"Launch Follow":"Long Shots Only"):!strcmp(options[paired].key,"sniper_camera_style")?(values[paired]<.5f?"Bullet follow":"Full cinematic"):(values[paired]<.5f?"Triggers":"Left stick"),changed[paired]?" *":"");
            Button(value,634,y+5,306,40,true);continue;
        }
        if(!o.toggle||paired>=0){
            const unsigned scalar=paired>=0?(unsigned)paired:i;const auto& number=options[scalar];
            Button("-",MinusLeft(scalar),y+5,42,40);Button("+",946,y+5,42,40);
            if(!strcmp(number.key,"resolution_mode"))sprintf_s(value,"%s%s",values[scalar]<.5f?"Auto":values[scalar]<1.5f?"Custom":"Game",changed[scalar]?" *":"");
            else if(!strcmp(number.section,"haptics")||!strcmp(number.key,"sniper_stability")||!strcmp(number.key,"firing_shake_strength")||!strcmp(number.key,"vehicle_shake_strength"))sprintf_s(value,"%.0f%%%s",values[scalar],changed[scalar]?" *":"");
            else if(PairedSlider(scalar))sprintf_s(value,"%.2fx%s",values[scalar],changed[scalar]?" *":"");
            else sprintf_s(value,"%.2f%s",values[scalar],changed[scalar]?" *":"");
            Text(value,paired>=0?854:814,y+(paired>=0?14:12),paired>=0?85:127,paired>=0?smallFont:normalFont,RGB(95,218,227));
            const int left=SliderLeft(scalar),length=SliderLength(scalar),end=left+(int)(length*(values[scalar]-number.minimum)/(number.maximum-number.minimum));
            Box(left,y+23,length,6,RGB(49,65,83),210);Box(left,y+23,end-left,6,RGB(46,179,199),255);Box(end-3,y+16,7,20,RGB(213,247,255),255);
        }
    }
    if(page==7)Button(graphicsAdvanced?"Main graphics":"Advanced...",800,24,200,40);
    if(page!=9){
        const int help=opacityDrag||Inside(opacityLeft-8,16,opacityLength+16,58)?opacityOption:drag>=0?drag:repeat>=0?repeat:hovered;
        if(help>=0){Text(options[help].label,32,550,960,normalFont,RGB(110,191,255));Text(!strcmp(options[help].key,"turret_control")?TurretModeHelp(values[help]):options[help].help,32,580,960,smallFont,RGB(236,243,250));}
        else {Text(page==7&&!graphicsAdvanced?"Detail / view distance: live preview; saves on release. Off = native.":"Point at an option to see what it does.",32,550,960,normalFont,RGB(110,191,255));}
    }
    if(PageParts()>1){
        sprintf_s(value,"Page %d / %d",pagePart+1,PageParts());Text(value,440,620,200,smallFont,RGB(171,192,207));
        if(pagePart>0)Button("Previous",680,616,145,30);
        if(pagePart+1<PageParts())Button("Next",842,616,145,30);
    }
    Button("Apply",24,650,200,48,HasChanges());Button(page==9?"Reset selected slot":page==7?"Reset this page":"Reset this tab",240,650,250,48);Button("Close + recenter",780,650,220,48);
    Text(status,24,714,974,smallFont,RGB(115,223,211));
    Text("Point + right trigger. Apply saves pending choices. B closes the menu.",24,752,976,smallFont,RGB(170,187,202));
    if(px>=0){Box(px-7,py-2,15,5,RGB(83,247,228),255);Box(px-2,py-7,5,15,RGB(83,247,228),255);}
    GdiFlush();
    auto* rgba=static_cast<unsigned char*>(pixels);const auto* alpha=static_cast<const unsigned char*>(alphaPixels);
    // Lift the existing alpha toward 255, preserving r156 exactly at zero.
    // Text and pointer stay opaque. Runs only when the open menu redraws.
    for(unsigned i=0;i<width*height;++i){const unsigned a=alpha[4*i];rgba[4*i+3]=(unsigned char)(a+((255-a)*opacity+50)/100);}

}