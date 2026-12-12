#pragma once
#include "obf2/texture/dds.h"
#include "video_options.h"
#include <GLES3/gl3.h>
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>
#include <stdexcept>

// DDS carries BF2's authored mip chain. Pass GL_RGBA8 for shaders that
// perform texture filtering and lighting in the original stored color space.
inline int uploadDiffuseTexture(std::span<const unsigned char> bytes,GLenum internalFormat=GL_SRGB8_ALPHA8){
    GLint maxSize=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
    int levels=1;
    if(bytes.size()>=4 && !std::memcmp(bytes.data(),"DDS ",4)){
        auto image=obf2::texture::loadDds(std::as_bytes(bytes));
        if(!image || image->mips.empty() || image->width>unsigned(maxSize) || image->height>unsigned(maxSize))
            throw std::runtime_error("Unsupported diffuse DDS");
        levels=int(image->mips.size());
        for(int i=0;i<levels;++i){
            const auto& mip=image->mips[i];
            auto rgba=obf2::texture::decodeRgba8(*image,i);
            if(rgba.size()!=size_t(mip.width)*mip.height*4)throw std::runtime_error("Incomplete diffuse mip");
            glTexImage2D(GL_TEXTURE_2D,i,internalFormat,mip.width,mip.height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        }
    }else{
        int w=0,h=0,ch=0;
        auto* rgba=stbi_load_from_memory(bytes.data(),int(bytes.size()),&w,&h,&ch,4);
        if(!rgba||w>maxSize||h>maxSize){stbi_image_free(rgba);throw std::runtime_error("Invalid diffuse image");}
        glTexImage2D(GL_TEXTURE_2D,0,internalFormat,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
        stbi_image_free(rgba);glGenerateMipmap(GL_TEXTURE_2D);
        levels=1+int(std::log2(std::max(w,h)));
    }
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,levels-1);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    return levels;
}

inline void setDiffuseOptions(std::span<const GLuint> textures,std::span<const int> levels,const VideoOptions& options){
    glActiveTexture(GL_TEXTURE0);
    bool anisotropic=false;GLint n=0;glGetIntegerv(GL_NUM_EXTENSIONS,&n);
    for(int i=0;i<n;++i)if(!std::strcmp(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i)),
                                        "GL_EXT_texture_filter_anisotropic"))anisotropic=true;
    GLfloat maximum=1;
    if(anisotropic)glGetFloatv(0x84ff,&maximum);
    for(size_t i=0;i<textures.size();++i){
        glBindTexture(GL_TEXTURE_2D,textures[i]);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,std::min(levels[i]-1,3-options.texture));
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,options.filter==1?GL_LINEAR_MIPMAP_NEAREST:GL_LINEAR_MIPMAP_LINEAR);
        if(anisotropic)glTexParameterf(GL_TEXTURE_2D,0x84fe,options.filter==3?std::min(maximum,2.f):1.f);
    }
}
