#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int Pixels=512;
constexpr float Step=3.14159265358979323846f*.25f;
struct {
    HDC dc{}; HBITMAP bitmap{}; HGDIOBJ oldBitmap{};
    HFONT title{},label{},smallFont{}; void* pixels{};
    int choice=-1,cursorX=-1,cursorY=-1;
} state;
#include "pcvr_wheel_gdi.inl"
}

void exportSeatWheel(const char* path){
    if(!Canvas())throw std::runtime_error("Cannot draw the original seat wheel");
    std::ofstream file(path,std::ios::binary);
    std::vector<std::uint32_t> rgba(Pixels*Pixels);
    for(int choice=-1;choice<8;++choice){
        state.choice=choice;
        Draw();
        const auto* source=static_cast<const std::uint32_t*>(state.pixels);
        for(size_t i=0;i<rgba.size();++i){
            const auto pixel=source[i];
            rgba[i]=(pixel&0xff00ff00u)|((pixel>>16)&255)|((pixel&255)<<16);
        }
        file.write(reinterpret_cast<const char*>(rgba.data()),rgba.size()*4);
    }
    // Capture the exact GDI pointer footprint used over any selected sector.
    state.cursorX=state.cursorY=256;
    Draw();
    const auto* source=static_cast<const std::uint32_t*>(state.pixels);
    for(int y=251;y<=261;++y)for(int x=251;x<=261;++x)
        file.put((source[y*Pixels+x]&0xffffffu)==0x6dffdeu?1:0);
    FreeCanvas();
    if(!file)throw std::runtime_error("Cannot export the original seat wheel");
}
