#include "menu_movie.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include <stb_image.h>
#include <cmath>
#include <cstring>
#include <stdexcept>
void MenuMovie::open(const std::filesystem::path& path){
    file.close();file.clear();offsets.clear();last.reset();lastIndex=~0u;file.open(path,std::ios::binary);
    char magic[4];std::uint32_t fields[5]{};file.read(magic,4);file.read(reinterpret_cast<char*>(fields),sizeof(fields));
    if(!file||std::memcmp(magic,"QMV1",4)||!fields[0]||!fields[1]||fields[0]>1920||fields[1]>1080||!fields[2]||!fields[3]||!fields[4]||fields[4]>18000)throw std::runtime_error("Invalid native menu movie header");
    width=fields[0];height=fields[1];fps=double(fields[2])/fields[3];if(fps<1||fps>120)throw std::runtime_error("Invalid native menu movie timing");
    offsets.resize(fields[4]+1);file.read(reinterpret_cast<char*>(offsets.data()),offsets.size()*8);if(!file)throw std::runtime_error("Incomplete native menu movie index");
    file.seekg(0,std::ios::end);const auto bytes=file.tellg();
    if(offsets.front()!=24+offsets.size()*8||bytes<0||offsets.back()!=std::uint64_t(bytes))throw std::runtime_error("Invalid native menu movie bounds");
    for(size_t i=1;i<offsets.size();++i)if(offsets[i]<=offsets[i-1]||offsets[i]-offsets[i-1]>8*1024*1024)throw std::runtime_error("Invalid native menu frame length");
}
std::shared_ptr<const MenuBitmap> MenuMovie::frame(double seconds){
    if(offsets.empty()||!std::isfinite(seconds)||seconds<0)return {};
    const unsigned index=unsigned(std::floor(std::fmod(seconds,duration())*fps))%unsigned(offsets.size()-1);
    if(index==lastIndex)return last;
    std::vector<unsigned char> compressed(offsets[index+1]-offsets[index]);file.seekg(offsets[index]);file.read(reinterpret_cast<char*>(compressed.data()),compressed.size());if(!file)throw std::runtime_error("Native menu frame read failed");
    int w=0,h=0,components=0;auto* data=stbi_load_from_memory(compressed.data(),int(compressed.size()),&w,&h,&components,4);
    if(!data||w!=int(width)||h!=int(height)){std::string reason=stbi_failure_reason()?stbi_failure_reason():"dimension mismatch";stbi_image_free(data);throw std::runtime_error("Native menu frame decode failed: "+reason+" "+std::to_string(w)+"x"+std::to_string(h));}
    auto bitmap=std::make_shared<MenuBitmap>();bitmap->width=width;bitmap->height=height;bitmap->rgba.assign(data,data+size_t(w)*h*4);stbi_image_free(data);
    lastIndex=index;last=bitmap;return last;
}
