#pragma once
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

// The runtime owns the resolved image. Keep the transient depth and optional
// multisample surface per eye and reuse them across acquired swapchain images.
class EyeTarget {
public:
 GLenum colorFormat()const{return colourFormat;}
 void create(int w,int h,GLenum format){
  width=w;height=h;colourFormat=format;
  GLint count=0;glGetIntegerv(GL_NUM_EXTENSIONS,&count);
  for(int i=0;i<count;i++)if(!std::strcmp(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i)),"GL_EXT_multisampled_render_to_texture")){
   attach=reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC>(eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"));
   storage=reinterpret_cast<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC>(eglGetProcAddress("glRenderbufferStorageMultisampleEXT"));
  }
  glGenFramebuffers(1,&result);glGenRenderbuffers(1,&depth);
 }
 void begin(GLuint image,int requested){
  if(requested!=samples){
   samples=requested;
   glBindRenderbuffer(GL_RENDERBUFFER,depth);
   if(!samples)glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width,height);
   else if(attach&&storage)storage(GL_RENDERBUFFER,samples,GL_DEPTH_COMPONENT24,width,height);
   else{
    glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_DEPTH_COMPONENT24,width,height);
    if(!multi){glGenFramebuffers(1,&multi);glGenRenderbuffers(1,&colour);}
    glBindRenderbuffer(GL_RENDERBUFFER,colour);glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,colourFormat,width,height);
    glBindFramebuffer(GL_FRAMEBUFFER,multi);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,colour);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);check();
   }
  }
  glBindFramebuffer(GL_FRAMEBUFFER,result);
  if(samples&&attach&&storage)attach(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image,0,samples);
  else glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image,0);
  bool separate=samples&&!(attach&&storage);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,separate?0:depth);check();
  if(separate)glBindFramebuffer(GL_FRAMEBUFFER,multi);
 }
 void resolve(){
  if(samples&&!(attach&&storage)){
   glBindFramebuffer(GL_READ_FRAMEBUFFER,multi);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,result);
   glBlitFramebuffer(0,0,width,height,0,0,width,height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
   const GLenum discard[2]={GL_COLOR_ATTACHMENT0,GL_DEPTH_ATTACHMENT};
   glInvalidateFramebuffer(GL_READ_FRAMEBUFFER,2,discard);
  }else{
   const GLenum discard[1]={GL_DEPTH_ATTACHMENT};
   glInvalidateFramebuffer(GL_FRAMEBUFFER,1,discard);
  }
  glBindFramebuffer(GL_FRAMEBUFFER,0);
 }
 void destroy(){glDeleteFramebuffers(1,&result);glDeleteFramebuffers(1,&multi);glDeleteRenderbuffers(1,&depth);glDeleteRenderbuffers(1,&colour);result=multi=depth=colour=0;samples=-1;}
private:
 static void check(){if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Incomplete eye target");}
 int width=0,height=0,samples=-1;
 GLenum colourFormat=GL_SRGB8_ALPHA8;
 GLuint result=0,depth=0,multi=0,colour=0;
 PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC attach=nullptr;
 PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC storage=nullptr;
};
