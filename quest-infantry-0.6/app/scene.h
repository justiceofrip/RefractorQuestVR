#pragma once
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include <stb_image.h>
#include <algorithm>
#include <vector>
#include <fstream>
#include <cstring>
#include <cmath>
#include <limits>
#include <stdexcept>
#include "quest_log.h"
#include "bf2_world.h"
#include "map_environment.h"
#include "map_visual.h"
#include "diffuse_texture.h"
#include <memory>
static GLuint sceneShader(GLenum type,const char* text){
 GLuint s=glCreateShader(type);glShaderSource(s,1,&text,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char msg[2048];glGetShaderInfoLog(s,sizeof(msg),nullptr,msg);__android_log_print(ANDROID_LOG_INFO,"BF2Quest","Shader: %s",msg);throw std::runtime_error("shader compile");}return s;
}
struct Vertex{float p[3],n[3],uv[2];};
struct Batch{uint32_t kind,texture,count;int material=-1;GLuint vao=0,vbo=0,ibo=0;float center[3]{},extent[3]{};};
// Conservative clip-space AABB test. Both eyes use their own projection;
// a box crossing a frustum plane stays visible, including near-plane crossings.
static bool sceneVisible(const Batch& b,const XrMatrix4x4f& vp){
 for(int axis=0;axis<3;axis++)for(float side:{-1.f,1.f}){
  float distance=vp.m[15]+side*vp.m[12+axis],radius=0;
  for(int j=0;j<3;j++){float plane=vp.m[j*4+3]+side*vp.m[j*4+axis];distance+=plane*b.center[j];radius+=std::abs(plane)*b.extent[j];}
  if(distance+radius<0)return false;
 }
 return true;
}
struct Scene{
 std::unique_ptr<MapVisual> map; float nativeViewDistance=0;
 MapEnvironment environment;GLint fogColorLoc=-1,fogRangeLoc=-1,alphaCutoffLoc=-1;
 MapEnvironment mapEnvironment;
 int weatherVisibility=0;
 bool selectWeather(int selection){
  if(selection==weatherVisibility)return false;
  const float cameraFar=environment.viewDistance;
  environment=mapEnvironment.withWeather(selection);
  environment.viewDistance=cameraFar;
  weatherVisibility=selection;
  return true;
 }
 uint32_t drawnBatches=0,culledBatches=0;uint64_t drawnTriangles=0;
 std::vector<int> mipLevels;std::vector<GLuint> textures;std::vector<Batch>batches;std::vector<float>heights;uint32_t size=0;float cell=2,spawn[3]{};GLuint program=0;GLint mvpLoc=-1,modelLoc=-1,unlitLoc=-1;
 template<class T> static T take(std::istream& in){T v{};in.read((char*)&v,sizeof(v));if(!in)throw std::runtime_error("short scene");return v;}
 void load(const std::string& path){
  std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Scene data missing: "+path);
  char magic[4];in.read(magic,4);auto version=take<uint32_t>(in);if(memcmp(magic,"BFQ1",4)||(version<1||version>17))throw std::runtime_error("scene version");
  uint32_t nt=take<uint32_t>(in),nb=take<uint32_t>(in);size=take<uint32_t>(in);cell=take<float>(in);for(float& v:spawn)v=take<float>(in);
  if(nt>512||nb>2048||size<2||size>2049||cell<=0)throw std::runtime_error("scene limits");
  if(version>=2){
   environment.viewDistance=take<float>(in);
   for(float& c:environment.color){c=take<float>(in);if(!std::isfinite(c)||c<0||c>1)throw std::runtime_error("scene fog color");c=MapEnvironment::linear(c);}
   for(float& n:environment.range){n=take<float>(in);if(!std::isfinite(n))throw std::runtime_error("scene fog values");}
   if(!std::isfinite(environment.viewDistance)||environment.viewDistance<10||environment.viewDistance>5000||environment.range[1]<=environment.range[0])throw std::runtime_error("scene view distance");
  }
  heights.resize(size*size);in.read((char*)heights.data(),heights.size()*4);
  if(version>=3){
   nativeViewDistance=environment.viewDistance;
   mapEnvironment=environment;weatherVisibility=0;
   map=std::make_unique<MapVisual>();map->load(in,nt,nb,{spawn[0],spawn[1],spawn[2]},version);return;
  }
  for(uint32_t t=0;t<nt;t++){
   uint32_t len=take<uint32_t>(in);if(len>32*1024*1024)throw std::runtime_error("texture limit");std::vector<unsigned char>bytes(len);in.read((char*)bytes.data(),len);
   if(!in)throw std::runtime_error("Short scene texture");
   GLuint id=0;glGenTextures(1,&id);textures.push_back(id);glBindTexture(GL_TEXTURE_2D,id);
   mipLevels.push_back(uploadDiffuseTexture(bytes));
  }
  uint64_t triangles=0;
  for(uint32_t b=0;b<nb;b++){
   Batch batch{};batch.kind=take<uint32_t>(in);batch.material=int(batch.kind>>24)-1;batch.kind&=0xffffff;batch.texture=take<uint32_t>(in);uint32_t nv=take<uint32_t>(in);batch.count=take<uint32_t>(in);
   if(batch.texture>=nt||nv>4000000||batch.count>12000000)throw std::runtime_error("geometry limit");
   std::vector<Vertex>v(nv);std::vector<uint32_t>idx(batch.count);in.read((char*)v.data(),nv*sizeof(Vertex));in.read((char*)idx.data(),idx.size()*4);if(!in)throw std::runtime_error("short geometry");
   for(auto i:idx)if(i>=nv)throw std::runtime_error("invalid index");
   for(int a=0;a<3;a++){
    float lo=std::numeric_limits<float>::max(),hi=-lo;
    for(const auto& vertex:v){if(!std::isfinite(vertex.p[a]))throw std::runtime_error("nonfinite scene geometry");lo=std::min(lo,vertex.p[a]);hi=std::max(hi,vertex.p[a]);}
    batch.center[a]=(lo+hi)*.5f;batch.extent[a]=(hi-lo)*.5f;
   }
   glGenVertexArrays(1,&batch.vao);glBindVertexArray(batch.vao);glGenBuffers(1,&batch.vbo);glBindBuffer(GL_ARRAY_BUFFER,batch.vbo);glBufferData(GL_ARRAY_BUFFER,v.size()*sizeof(Vertex),v.data(),GL_STATIC_DRAW);
   glGenBuffers(1,&batch.ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,batch.ibo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,idx.size()*4,idx.data(),GL_STATIC_DRAW);
   for(int a=0;a<3;a++){glEnableVertexAttribArray(a);glVertexAttribPointer(a,a==2?2:3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(intptr_t)(a==0?0:a==1?12:24));}
   triangles+=batch.count/3;batches.push_back(batch);
  }
  const char* vs=R"(#version 300 es
layout(location=0)in vec3 p;layout(location=1)in vec3 n;layout(location=2)in vec2 uv;
uniform mat4 mvp;uniform mat4 model;out vec2 tex;out vec3 normal;out float fogDepth;
void main(){gl_Position=mvp*vec4(p,1.0);fogDepth=gl_Position.w;tex=uv;normal=mat3(model)*n;})";
  const char* fs=R"(#version 300 es
precision highp float;in vec2 tex;in vec3 normal;uniform sampler2D image;uniform float unlit;uniform float alphaCutoff;out vec4 color;
)" BF2_FOG_GLSL R"(
void main(){vec4 c=texture(image,tex);if(c.a<alphaCutoff)discard;float light=mix(0.72+0.28*max(dot(normalize(normal),normalize(vec3(-0.4,0.8,0.25))),0.0),1.0,unlit);color=vec4(bf2Fog(c.rgb*light),alphaCutoff<0.?c.a:1.0);})";
  GLuint v=sceneShader(GL_VERTEX_SHADER,vs),f=sceneShader(GL_FRAGMENT_SHADER,fs);program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)throw std::runtime_error("program link");
  mvpLoc=glGetUniformLocation(program,"mvp");modelLoc=glGetUniformLocation(program,"model");unlitLoc=glGetUniformLocation(program,"unlit");glUseProgram(program);glUniform1i(glGetUniformLocation(program,"image"),0);
  fogColorLoc=glGetUniformLocation(program,"fogColor");fogRangeLoc=glGetUniformLocation(program,"fogRange");alphaCutoffLoc=glGetUniformLocation(program,"alphaCutoff");
  __android_log_print(ANDROID_LOG_INFO,"BF2Quest","SCENE loaded %s: textures=%u batches=%u triangles=%llu",path.c_str(),nt,nb,(unsigned long long)triangles);
 }
 float ground(float x,float z)const{
  float gx=std::clamp((x+spawn[0])/cell+(size-1)*.5f,0.f,(float)size-1.001f);
  float gz=std::clamp((-z+spawn[2])/cell+(size-1)*.5f,0.f,(float)size-1.001f);uint32_t ix=(uint32_t)gx,iz=(uint32_t)gz;float a=gx-ix,b=gz-iz;
  return (1-b)*((1-a)*heights[iz*size+ix]+a*heights[iz*size+ix+1])+b*((1-a)*heights[(iz+1)*size+ix]+a*heights[(iz+1)*size+ix+1])-spawn[1];
 }
 void equipmentOptions(const VideoOptions& v){
  setDiffuseOptions(textures,mipLevels,v);
 }
 void draw(const XrMatrix4x4f& vp,const XrPosef* gun,const XrPosef* left,bool worldReady,bool instructions=false,unsigned equipmentModel=0,bool glossInAlpha=false){
  drawnBatches=culledBatches=0;drawnTriangles=0;
  glUseProgram(program);glActiveTexture(GL_TEXTURE0);glBindSampler(0,0);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
  environment.apply(fogColorLoc,fogRangeLoc);
  // BF2's ColormapGloss materials use diffuse alpha for gloss, including zero on opaque fabric.
  glUniform1f(alphaCutoffLoc,glossInAlpha?0.f:.35f);
  for(const auto& b:batches){
   if(b.kind==0&&!sceneVisible(b,vp)){++culledBatches;continue;}
   if(b.kind>=10&&b.kind!=equipmentModel)continue;
   if((b.kind==2&&worldReady)||(b.kind==4&&(!worldReady||!instructions)))continue;
   const XrPosef* tracked=(b.kind==1||b.kind>=10)?gun:b.kind==3?left:nullptr;
   if((b.kind==1||b.kind==3||b.kind>=10)&&!tracked)continue;XrMatrix4x4f model,mvp;XrMatrix4x4f_CreateIdentity(&model);
   if(b.material>=0){
    glUniform1f(alphaCutoffLoc,b.material==1?-1.f:b.material==2?1.e-7f:0.f);
    if(b.material==1){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);}
    else{glDisable(GL_BLEND);glDepthMask(GL_TRUE);}
   }else{
    glUniform1f(alphaCutoffLoc,glossInAlpha?0.f:.35f);
    glDisable(GL_BLEND);glDepthMask(GL_TRUE);
   }
   if(tracked){XrVector3f one{1,1,1};XrMatrix4x4f_CreateTranslationRotationScale(&model,&tracked->position,&tracked->orientation,&one);}
   XrMatrix4x4f_Multiply(&mvp,&vp,&model);glUniformMatrix4fv(mvpLoc,1,GL_FALSE,mvp.m);glUniformMatrix4fv(modelLoc,1,GL_FALSE,model.m);glUniform1f(unlitLoc,(b.kind==2||b.kind==4)?1.f:0.f);glBindTexture(GL_TEXTURE_2D,textures[b.texture]);glBindVertexArray(b.vao);glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);++drawnBatches;drawnTriangles+=b.count/3;
  }glDepthMask(GL_TRUE);glDisable(GL_BLEND);glBindVertexArray(0);
 }
 void drawMap(const XrMatrix4x4f& vp,XrVector3f eye,bool cull=true,const JetSurfacePoses* jetPoses=nullptr){
  if(!map){draw(vp,nullptr,nullptr,true);return;}
  map->draw(vp,eye,environment,cull,jetPoses);drawnBatches=map->stats.draws;culledBatches=map->stats.culled;drawnTriangles=map->stats.triangles;
 }
 void drawFlags(const XrMatrix4x4f& vp,const Bf2World& world){
  // The level's GameLogic.setTeamFlag selects the cloth on each pole.
  for(const auto& cp:world.round().flags()){
   auto p=world.toRender(cp.definition().position);
   XrPosef pose{{0,0,0,1},{p.x,p.y,p.z}};
   draw(vp,&pose,nullptr,true,false,13,true);
   pose.position.y+=.55f+cp.progress()*5.f;
   const unsigned model=world.controlPointFlag(cp.flagOwner());
   draw(vp,&pose,nullptr,true,false,model,true);
  }
 }
 void drawSupplyBag(const XrMatrix4x4f& vp,XrVector3f at,float yaw,unsigned model,bool resting){
  if(resting){
   float lowest=0;
   for(const auto& batch:batches)if(batch.kind==model)lowest=std::min(lowest,batch.center[1]-batch.extent[1]);
   at.y+=std::max(0.f,-lowest-.025f);
  }
  XrPosef pose{{0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)},at};
  draw(vp,&pose,nullptr,true,false,model,true);
 }
 void destroy(){if(map){map->destroy();map.reset();}for(auto& b:batches){glDeleteVertexArrays(1,&b.vao);glDeleteBuffers(1,&b.vbo);glDeleteBuffers(1,&b.ibo);}batches.clear();for(auto t:textures)glDeleteTextures(1,&t);textures.clear();mipLevels.clear();if(program){glDeleteProgram(program);program=0;}}
};
