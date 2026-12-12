#pragma once
#include <GLES3/gl3.h>
#include "obf2/texture/dds.h"
#include <array>
#include <cmath>
#include <cstring>
#include <istream>
#include <stdexcept>

// Karkand supplies a six-face DXT environment map. The shared BF2 decoder
// accepts ordinary DDS images, so split each complete face before decoding.
class MapWater {
public:
 std::array<float,4> specular{};float specularPower=1;
 void load(std::istream& in){
  in.read(reinterpret_cast<char*>(&frameMilliseconds),4);in.read(reinterpret_cast<char*>(&specularPower),4);
  in.read(reinterpret_cast<char*>(specular.data()),16);
  if(!in || !(frameMilliseconds>0&&frameMilliseconds<=10000&&std::isfinite(specularPower)&&specularPower>=0))throw std::runtime_error("Invalid water settings");
  auto blob=[&]{
   uint32_t n=0;in.read(reinterpret_cast<char*>(&n),4);if(n<128||n>16*1024*1024)throw std::runtime_error("Invalid water DDS length");
   std::vector<std::byte> bytes(n);if(!in.read(reinterpret_cast<char*>(bytes.data()),n))throw std::runtime_error("Incomplete water asset");return bytes;
  };
  auto upload=[&](GLenum target,GLenum face,const std::vector<std::byte>& data,bool allocate){
   std::string error;auto image=obf2::texture::loadDds(data,&error);
   if(!image||image->mips.empty())throw std::runtime_error("Water DDS: "+error);
   if(allocate)glTexStorage2D(target,image->mips.size(),GL_RGBA8,image->width,image->height);
   for(size_t j=0;j<image->mips.size();++j){
    auto pixels=obf2::texture::decodeRgba8(*image,j);const auto& mip=image->mips[j];
    if(pixels.size()!=size_t(mip.width)*mip.height*4)throw std::runtime_error("Missing water mip");
    glTexSubImage2D(face,j,0,0,mip.width,mip.height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
   }
  };
  auto cube=blob();uint32_t caps;std::memcpy(&caps,cube.data()+112,4);
  if((caps&0xfe00)!=0xfe00||(cube.size()-128)%6)throw std::runtime_error("Expected six original water cube faces");
  const size_t stride=(cube.size()-128)/6;
  glGenTextures(1,&environment);glBindTexture(GL_TEXTURE_CUBE_MAP,environment);
  std::vector<std::byte> face(cube.begin(),cube.begin()+128);std::memset(face.data()+112,0,4);face.resize(128+stride);
  for(int i=0;i<6;i++){
   std::memcpy(face.data()+128,cube.data()+128+i*stride,stride);
   upload(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_CUBE_MAP_POSITIVE_X+i,face,i==0);
  }
  glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
  glGenTextures(normals.size(),normals.data());
  for(auto id:normals){glBindTexture(GL_TEXTURE_2D,id);upload(GL_TEXTURE_2D,GL_TEXTURE_2D,blob(),true);}
  if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Water texture upload failed");
 }
 bool ready()const{return environment!=0;}
 void bind(float seconds,GLint phase,GLuint repeatSampler,GLuint clampSampler)const{
  float time=std::fmod(std::max(0.f,seconds)*1000.f/frameMilliseconds,8.f);
  int frame=int(time);glUniform1f(phase,time-frame);
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,normals[frame]);glBindSampler(0,repeatSampler);
  glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,normals[(frame+1)%8]);glBindSampler(1,repeatSampler);
  glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_CUBE_MAP,environment);glBindSampler(6,clampSampler);
 }
 void options(int quality){
  if(!ready())return;
  glActiveTexture(GL_TEXTURE0);
  for(auto id:normals){glBindTexture(GL_TEXTURE_2D,id);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,3-quality);}
  glBindTexture(GL_TEXTURE_CUBE_MAP,environment);glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_BASE_LEVEL,3-quality);
 }
 void destroy(){glDeleteTextures(1,&environment);glDeleteTextures(normals.size(),normals.data());}
private:
 GLuint environment=0;std::array<GLuint,8> normals{};float frameMilliseconds=50;
};
