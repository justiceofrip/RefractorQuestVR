#include "map_growth.h"
#include "ground_light_shader.h"
#include "obf2/texture/dds.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <limits>
#include <string>

namespace {
template<class T>T value(std::istream& in){T x{};if(!in.read(reinterpret_cast<char*>(&x),sizeof(x)))throw std::runtime_error("Short undergrowth record");return x;}
template<class T>std::vector<T> block(std::istream& in,size_t count,size_t limit){
 if(count>limit)throw std::runtime_error("Undergrowth record too large");
 std::vector<T> data(count);if(!in.read(reinterpret_cast<char*>(data.data()),data.size()*sizeof(T)))throw std::runtime_error("Incomplete undergrowth array");return data;
}
GLuint compile(GLenum stage,const char* source){
 GLuint s=glCreateShader(stage);glShaderSource(s,1,&source,nullptr);glCompileShader(s);
 GLint ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char error[1024];glGetShaderInfoLog(s,sizeof(error),nullptr,error);throw std::runtime_error(error);}return s;
}
const char* vertex=R"(#version 300 es
precision highp float;
layout(location=0)in vec3 p;layout(location=1)in vec3 texSway;
layout(location=2)in vec4 placement;layout(location=3)in vec2 rotation;
uniform mat4 vp;uniform vec3 origin,eye;uniform float time,sway,patchWidth,grid;
uniform vec2 viewFade;uniform vec4 fogRange;out vec2 uv,terrainUv;out float visibility;
)" BF2_FOG_VISIBILITY_GLSL R"(
void main(){
 vec3 root=(placement.xyz-origin)*vec3(1.,1.,-1.);
 float height=clamp((viewFade.x-length(root-eye))*viewFade.y,0.,1.);
 vec3 q=p*placement.w;q.xz=mat2(rotation.y,rotation.x,-rotation.x,rotation.y)*q.xz;
 q.xz+=vec2(sin(time+placement.x),cos(time*.7+placement.z))*sway*texSway.z;
 q.y*=height;vec3 world=placement.xyz+q;
 terrainUv=fract((placement.xz/patchWidth)+grid*.5);
 gl_Position=vp*vec4((world-origin)*vec3(1.,1.,-1.),1.);uv=texSway.xy;visibility=bf2Visibility(gl_Position.w,fogRange);
})";
const char* fragment=R"(#version 300 es
precision highp float;
in vec2 uv,terrainUv;in float visibility;uniform vec3 fogColor;out vec4 pixel;
uniform sampler2D grass,colour;uniform highp sampler2DArray ground;
uniform vec3 sun,sky;uniform float brightness,alphaRef,tint,page;
)" BF2_GROUND_LIGHT_GLSL R"(
void main(){
 vec4 base=texture(grass,uv);if(base.a<alphaRef)discard;
 vec3 baked=sampleGroundMap(ground,terrainUv,int(page));
 vec3 terrain=mix(vec3(1),texture(colour,terrainUv).rgb,tint);
 vec3 c=clamp(base.rgb*terrain*brightness*(2.*baked.g*sun+baked.b*sky),0.,1.);
 c=mix(fogColor,c,visibility);
 pixel=vec4(mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045))),1);
})";
}
void MapGrowth::load(std::istream& in,std::vector<GLuint> terrainColour,GLuint terrainLighting,GLuint pageSizes,const questmap::Environment& env,XrVector3f anchor){
 origin=anchor;colours=std::move(terrainColour);lighting=terrainLighting;lightSizes=pageSizes;
 grid=int(std::sqrt(colours.size()));patch=env.patchWidth;edge=patch/16;
 distance=value<float>(in);fadeScale=value<float>(in);sway=value<float>(in);brightness=value<float>(in);alphaRef=value<float>(in);
 if(!(distance>0&&distance<=200&&fadeScale>0&&alphaRef>=0&&alphaRef<=1)||grid<1)throw std::runtime_error("Invalid undergrowth settings");
 auto bytes=block<std::byte>(in,value<uint32_t>(in),16*1024*1024);
 std::string error;auto image=obf2::texture::loadDds(bytes,&error);if(!image)throw std::runtime_error("Undergrowth DDS: "+error);
 levels=int(image->mips.size());glGenTextures(1,&atlas);glBindTexture(GL_TEXTURE_2D,atlas);glTexStorage2D(GL_TEXTURE_2D,levels,GL_RGBA8,image->width,image->height);
 for(int j=0;j<levels;j++){auto rgba=obf2::texture::decodeRgba8(*image,j);auto& mip=image->mips[j];glTexSubImage2D(GL_TEXTURE_2D,j,0,0,mip.width,mip.height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());}
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 uint32_t count=value<uint32_t>(in);if(!count||count>256)throw std::runtime_error("Missing native grass meshes");
 for(uint32_t i=0;i<count;i++){
  Model m;m.terrainTint=value<float>(in);auto v=block<std::array<float,6>>(in,value<uint32_t>(in),65535);
  auto indices=block<uint16_t>(in,value<uint32_t>(in),65535);m.count=unsigned(indices.size());
  if(!m.count||v.empty()||*std::max_element(indices.begin(),indices.end())>=v.size())throw std::runtime_error("Grass mesh index");
  glGenVertexArrays(1,&m.vao);glBindVertexArray(m.vao);glGenBuffers(1,&m.vbo);glBindBuffer(GL_ARRAY_BUFFER,m.vbo);glBufferData(GL_ARRAY_BUFFER,v.size()*24,v.data(),GL_STATIC_DRAW);
  for(int k=0;k<2;k++){glEnableVertexAttribArray(k);glVertexAttribPointer(k,3,GL_FLOAT,GL_FALSE,24,reinterpret_cast<void*>(size_t(k)*12));}
  glGenBuffers(1,&m.ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,m.ibo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*2,indices.data(),GL_STATIC_DRAW);models.push_back(m);
 }
 count=value<uint32_t>(in);if(count>300000)throw std::runtime_error("Grass group limit");
 // Undergrowth ends the packed map. Validate its on-disk extent before allocating
 // the GPU buffer and stream the placements without a second map-sized CPU copy.
 using Placement=std::array<float,6>;
 using GroupHeader=std::array<uint32_t,4>;
 const auto start=in.tellg();
 in.seekg(0,std::ios::end);
 const std::streamoff remaining=in.tellg()-start;
 in.seekg(start);
 const auto headers=std::streamoff(count)*sizeof(GroupHeader);
 if(!in || remaining<0 || uint64_t(remaining)<headers)throw std::runtime_error("Short grass groups");
 const uint64_t placementBytes=uint64_t(remaining)-headers;
 const uint64_t total=placementBytes/sizeof(Placement);
 if(placementBytes%sizeof(Placement) || total>std::numeric_limits<unsigned>::max() ||
    placementBytes>uint64_t(std::numeric_limits<GLsizeiptr>::max()))throw std::runtime_error("Invalid grass instance buffer size");
 glGenBuffers(1,&instances);
 glBindBuffer(GL_ARRAY_BUFFER,instances);
 glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(placementBytes),nullptr,GL_STATIC_DRAW);
 if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Grass instance buffer allocation failed");
 constexpr size_t chunkSize=65536;
 std::vector<Placement> chunk;
 chunk.reserve(std::min<uint64_t>(total,chunkSize));
 uint64_t readCount=0,uploaded=0;
 float nearest=1e20f;
 auto flush=[&](){
  if(chunk.empty())return;
  glBufferSubData(GL_ARRAY_BUFFER,GLintptr(uploaded*sizeof(Placement)),GLsizeiptr(chunk.size()*sizeof(Placement)),chunk.data());
  uploaded+=chunk.size();
  chunk.clear();
 };
 for(uint32_t i=0;i<count;i++){
  const auto g=value<GroupHeader>(in);
  if(g[0]>=unsigned(grid)*16 || g[1]>=unsigned(grid)*16 || g[2]>=models.size() ||
     g[3]>80000 || g[3]>total-readCount)throw std::runtime_error("Grass group bounds");
  groups.push_back({int(g[0]),int(g[1]),g[2],g[3],unsigned(readCount)});
  readCount+=g[3];
  if(chunk.size()+g[3]>chunkSize)flush();
  const size_t first=chunk.size();
  chunk.resize(first+g[3]);
  if(g[3] && !in.read(reinterpret_cast<char*>(chunk.data()+first),g[3]*sizeof(Placement)))
   throw std::runtime_error("Short grass placements");
  for(size_t k=first;k<chunk.size();++k){
   const auto& p=chunk[k];
   const float dx=p[0]-origin.x,dz=p[2]-origin.z,d=dx*dx+dz*dz;
   if(d<nearest){nearest=d;probe={p[0],p[1],p[2]};}
  }
 }
 flush();
 if(uploaded!=total)throw std::runtime_error("Incomplete grass instance buffer");
 auto vs=compile(GL_VERTEX_SHADER,vertex),fs=compile(GL_FRAGMENT_SHADER,fragment);
 program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
 GLint linked;glGetProgramiv(program,GL_LINK_STATUS,&linked);if(!linked)throw std::runtime_error("Grass program linkage failed");
 glUseProgram(program);auto loc=[&](const char* n){return glGetUniformLocation(program,n);};
 matrix=loc("vp");eyePosition=loc("eye");timeLocation=loc("time");tintLocation=loc("tint");pageLocation=loc("page");viewLocation=loc("viewFade");fogRange=loc("fogRange");fogColor=loc("fogColor");
 glUniform3f(loc("origin"),origin.x,origin.y,origin.z);glUniform1f(loc("patchWidth"),patch);glUniform1f(loc("grid"),float(grid));
 glUniform1f(loc("sway"),sway);glUniform1f(loc("brightness"),brightness);glUniform1f(loc("alphaRef"),alphaRef);
 glUniform3f(loc("sun"),env.terrainSun.x,env.terrainSun.y,env.terrainSun.z);
 glUniform3f(loc("sky"),env.terrainSky.x,env.terrainSky.y,env.terrainSky.z);
 glUniform1i(loc("grass"),0);glUniform1i(loc("colour"),1);glUniform1i(loc("ground"),2);
 glBindVertexArray(0);if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Grass GPU upload");
}
XrVector3f MapGrowth::samplePosition()const{return probe;}
void MapGrowth::options(int quality){
 if(ready()){glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,atlas);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,std::min(levels-1,3-quality));}
}
unsigned MapGrowth::draw(const XrMatrix4x4f& vp,XrVector3f eye,float time,float viewScale,const MapEnvironment& fog){
 if(!ready())return 0;
 const float range=distance*viewScale;float x=origin.x+eye.x,z=origin.z-eye.z;
 const float half=patch*grid*.5f;
 glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,vp.m);glUniform3f(eyePosition,eye.x,eye.y,eye.z);glUniform1f(timeLocation,time);
 fog.storedFog().apply(fogColor,fogRange);
 glUniform2f(viewLocation,range,1.f/std::max(.01f,range*fadeScale));
 glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,atlas);glBindSampler(0,0);
 glBindBufferBase(GL_UNIFORM_BUFFER,0,lightSizes);
 glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D_ARRAY,lighting);glBindSampler(2,0);
 glActiveTexture(GL_TEXTURE1);glBindSampler(1,0);glBindBuffer(GL_ARRAY_BUFFER,instances);
 unsigned instancesDrawn=0;int oldPage=-1;
 for(auto g:groups){
  float left=g.x*edge-half,bottom=g.z*edge-half;
  float dx=x-std::clamp(x,left,left+edge),dz=z-std::clamp(z,bottom,bottom+edge);if(dx*dx+dz*dz>(range+1)*(range+1))continue;
  auto& m=models[g.model];int page=(g.z/16)*grid+g.x/16;
  if(oldPage!=page){glBindTexture(GL_TEXTURE_2D,colours[page]);glUniform1f(pageLocation,float(page));oldPage=page;}
  glBindVertexArray(m.vao);glUniform1f(tintLocation,m.terrainTint);
  for(int k=0;k<2;k++){glEnableVertexAttribArray(2+k);glVertexAttribPointer(2+k,k?2:4,GL_FLOAT,GL_FALSE,24,reinterpret_cast<void*>(size_t(g.first)*24+k*16));glVertexAttribDivisor(2+k,1);}
  glDrawElementsInstanced(GL_TRIANGLES,m.count,GL_UNSIGNED_SHORT,nullptr,g.count);instancesDrawn+=g.count;
 }
 glBindVertexArray(0);glActiveTexture(GL_TEXTURE0);return instancesDrawn;
}
void MapGrowth::destroy(){
 for(auto& m:models){glDeleteVertexArrays(1,&m.vao);glDeleteBuffers(1,&m.vbo);glDeleteBuffers(1,&m.ibo);}
 glDeleteBuffers(1,&instances);glDeleteTextures(1,&atlas);glDeleteProgram(program);
}

