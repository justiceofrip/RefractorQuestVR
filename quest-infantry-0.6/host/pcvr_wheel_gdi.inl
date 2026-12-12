void FreeCanvas(){
    auto& s=state;
    if(s.dc&&s.oldBitmap)SelectObject(s.dc,s.oldBitmap);
    if(s.bitmap)DeleteObject(s.bitmap);if(s.dc)DeleteDC(s.dc);
    if(s.title)DeleteObject(s.title);if(s.label)DeleteObject(s.label);if(s.smallFont)DeleteObject(s.smallFont);
    s.dc=nullptr;s.bitmap=nullptr;s.oldBitmap=nullptr;s.pixels=nullptr;s.title=s.label=s.smallFont=nullptr;
}
bool Canvas(){
    auto& s=state;s.dc=CreateCompatibleDC(nullptr);if(!s.dc)return false;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=Pixels;info.bmiHeader.biHeight=-Pixels;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    s.bitmap=CreateDIBSection(s.dc,&info,DIB_RGB_COLORS,&s.pixels,nullptr,0);
    if(!s.bitmap||!s.pixels){FreeCanvas();return false;}
    s.oldBitmap=SelectObject(s.dc,s.bitmap);SetBkMode(s.dc,TRANSPARENT);
    const auto font=[](int size,int weight){return CreateFontA(-size,0,0,0,weight,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI");};
    s.title=font(27,FW_SEMIBOLD);s.label=font(25,FW_SEMIBOLD);s.smallFont=font(16,FW_NORMAL);
    if(!s.title||!s.label||!s.smallFont){FreeCanvas();return false;}return true;
}
void Text(const char* text,int x,int y,int width,int height,HFONT font,COLORREF color){
    auto& s=state;const auto old=SelectObject(s.dc,font);SetTextColor(s.dc,color);
    RECT rect{x,y,x+width,y+height};DrawTextA(s.dc,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(s.dc,old);
}
void Draw(){
    auto& s=state;GdiFlush();std::memset(s.pixels,0,Pixels*Pixels*4);
    const auto oldPen=SelectObject(s.dc,GetStockObject(NULL_PEN));
    for(int i=0;i<8;++i){
        POINT points[34]{};
        for(int j=0;j<=16;++j){
            const float angle=i*Step-Step*.5f+.024f+(Step-.048f)*j/16.f;
            points[j]={(LONG)std::lround(256+200*std::sin(angle)),(LONG)std::lround(256-200*std::cos(angle))};
            points[33-j]={(LONG)std::lround(256+62*std::sin(angle)),(LONG)std::lround(256-62*std::cos(angle))};
        }
        HBRUSH brush=CreateSolidBrush(i==s.choice?RGB(15,121,153):RGB(23,38,53));
        const auto old=SelectObject(s.dc,brush);Polygon(s.dc,points,34);SelectObject(s.dc,old);DeleteObject(brush);
        const int x=(int)std::lround(256+139*std::sin(i*Step)),y=(int)std::lround(256-139*std::cos(i*Step));
        char label[24];sprintf_s(label,"Seat %d",i+1);
        Text(label,x-49,y-22,98,30,s.label,RGB(238,249,255));
        sprintf_s(label,"F%d",i+1);Text(label,x-26,y+8,52,22,s.smallFont,RGB(158,214,226));
    }
    HBRUSH center=CreateSolidBrush(RGB(13,24,34));const auto oldBrush=SelectObject(s.dc,center);
    Ellipse(s.dc,199,199,313,313);SelectObject(s.dc,oldBrush);DeleteObject(center);
    Text("CHANGE SEATS",72,6,368,37,s.title,RGB(235,249,255));
    Text("Release Y",205,231,102,23,s.smallFont,RGB(193,215,226));
    Text("to cancel",205,254,102,23,s.smallFont,RGB(193,215,226));
    Text("Move left hand  /  Release Y to select",40,474,432,28,s.smallFont,RGB(200,227,237));
    if(s.cursorX>=0){
        HBRUSH cursor=CreateSolidBrush(RGB(109,255,222));const auto old=SelectObject(s.dc,cursor);
        Ellipse(s.dc,s.cursorX-5,s.cursorY-5,s.cursorX+6,s.cursorY+6);SelectObject(s.dc,old);DeleteObject(cursor);
    }
    SelectObject(s.dc,oldPen);GdiFlush();
    // GDI writes BGRX. Only painted pixels are opaque; the quad's corners
    // stay transparent. No extra world render, shader or D3D9 target is used.
    auto* p=static_cast<std::uint32_t*>(s.pixels);
    for(unsigned i=0;i<Pixels*Pixels;++i)p[i]=(p[i]&0xffffffu)?p[i]|0xff000000u:0;
}