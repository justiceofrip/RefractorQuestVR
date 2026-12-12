#pragma once
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include "obf2/core/math.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

// Render the current animated soldiers once from the map's sun. Both eyes
// sample the same depth image; snap the light origin to its texel grid.
class SoldierShadows {
public:
 XrMatrix4x4f begin(int quality,XrVector3f eye,obf2::Vec3f direction){
  using namespace obf2;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previous);glGetIntegerv(GL_VIEWPORT,viewport);
  int needed=quality==1?256:quality==2?512:1024;
  if(size!=needed){
   destroy();size=needed;glGenTextures(1,&depth);glBindTexture(GL_TEXTURE_2D,depth);
   glTexStorage2D(GL_TEXTURE_2D,1,GL_DEPTH_COMPONENT24,size,size);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
   glGenFramebuffers(1,&fb);glBindFramebuffer(GL_FRAMEBUFFER,fb);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth,0);
   GLenum none=GL_NONE;glDrawBuffers(1,&none);glReadBuffer(GL_NONE);
   if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Shadow map framebuffer");
  }
  glBindFramebuffer(GL_FRAMEBUFFER,fb);glViewport(0,0,size,size);glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);
  Vec3f forward=normalize({direction.x,direction.y,-direction.z});
  Vec3f across=normalize(cross(std::abs(forward.y)>.99f?Vec3f{0,0,1}:Vec3f{0,1,0},forward));
  Vec3f up=cross(forward,across),center{eye.x,eye.y,eye.z};
  constexpr float halfWidth=26.f,halfDepth=48.f;
  float texel=2*halfWidth/size;
  center=center+across*(std::round(dot(center,across)/texel)*texel-dot(center,across))
               +up*(std::round(dot(center,up)/texel)*texel-dot(center,up));
  Mat4 ortho=Mat4::identity();
  for(int i=0;i<3;i++){
   auto axis=i==0?across:i==1?up:forward;float scale=i==2?halfDepth:halfWidth;
   ortho.m[i]=axis.x/scale;ortho.m[4+i]=axis.y/scale;ortho.m[8+i]=axis.z/scale;ortho.m[12+i]=-dot(axis,center)/scale;
  }
  std::memcpy(matrix.m,ortho.m,sizeof(matrix.m));return matrix;
 }
 void end(){glBindFramebuffer(GL_FRAMEBUFFER,previous);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);}
 void destroy(){glDeleteFramebuffers(1,&fb);glDeleteTextures(1,&depth);fb=depth=0;size=0;}
 GLuint depth=0;XrMatrix4x4f matrix{};
private:
 GLuint fb=0;int size=0;GLint previous=0,viewport[4]{};
};
