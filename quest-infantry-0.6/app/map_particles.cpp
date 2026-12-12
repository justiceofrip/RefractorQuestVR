#include "map_particles.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
using namespace obf2;
namespace {
float curve(const std::array<float,4>& c,float t){return ((c[0]*t+c[1])*t+c[2])*t+c[3];}
float sample(unsigned seed){
 seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;
 return float(seed>>8)*(1.f/16777216.f);
}
GLuint compileStage(GLenum type,const char* text){
 GLuint id=glCreateShader(type);glShaderSource(id,1,&text,nullptr);glCompileShader(id);GLint ok;
 glGetShaderiv(id,GL_COMPILE_STATUS,&ok);if(!ok){char message[1024];glGetShaderInfoLog(id,sizeof(message),nullptr,message);throw std::runtime_error(message);}return id;
}
struct Vertex {float p[3],corner[3],uv[2],rgba[4],nextUvAndBlend[3],light[2];};
}
void MapParticles::initialize(std::vector<questmap::Emitter> input,const std::vector<GLuint>& textures,XrVector3f anchor){
 boxes.clear();
 standards.clear();standardForces.clear();standardDirections.clear();standardTracks.clear();globalWind={};
 source=std::move(input);origin=anchor;
 for(auto& e:source){
  if(e.texture<0||size_t(e.texture)>=textures.size()||e.frequency<=0||e.life<=0||e.frames<1||e.columns<1||e.columns>e.frames)throw std::runtime_error("Invalid original particle system");
  e.texture=textures[e.texture];
 }
 const char* vert=R"(#version 300 es
 precision highp float;layout(location=0) in vec3 p;layout(location=1) in vec3 corner;
 layout(location=2) in vec2 uv;layout(location=3) in vec4 rgba;
 layout(location=4) in vec3 nextUvAndBlend;layout(location=5) in vec2 layerLight;
 uniform vec3 sourceOrigin;uniform vec4 hemiInfo;out vec4 lightLookup;
 uniform mat4 vp;out vec2 coord;out vec4 tint;out float depth;out vec3 atlasFrame;
 void main(){gl_Position=vp*vec4(p+corner,1);depth=gl_Position.w;coord=uv;tint=rgba;atlasFrame=nextUvAndBlend;
 vec3 world=sourceOrigin+p*vec3(1,1,-1);
 lightLookup.xy=(world.xz-hemiInfo.xy)/hemiInfo.z+.5;lightLookup.y=1.-lightLookup.y;
 lightLookup.z=clamp(clamp((world.y-hemiInfo.w)/10.,0.,1.)+layerLight.x,0.,1.);
 lightLookup.w=clamp(layerLight.y,0.,1.);})";
 const char* frag=R"(#version 300 es
 precision highp float;in vec2 coord;in vec4 tint;in float depth;out vec4 outputColor;
 in vec4 lightLookup;uniform vec3 effectSun,effectShadow;uniform sampler2D groundHemi;uniform int lightQuality;
 in vec3 atlasFrame;uniform sampler2D atlas;uniform vec4 fog;uniform vec3 fogColour;uniform float cutoff;uniform int rawAlpha,additivePass;
 )" BF2_FOG_VISIBILITY_GLSL R"(
 void main(){vec4 texel=texture(atlas,coord);
 if(atlasFrame.z>0.)texel=mix(texel,texture(atlas,atlasFrame.xy),atlasFrame.z);
 // Particles.fx lights only sorted Medium and High. Low and both additive techniques use the atlas tint directly.
 if(additivePass==0&&lightQuality>=2){
  float ground=lightQuality==3?texture(groundHemi,lightLookup.xy).a:1.;
  vec3 diffuse=mix(effectShadow,effectSun,clamp(ground+lightLookup.z,0.,1.));
  texel.rgb*=mix(vec3(1),diffuse,lightLookup.w);
 }
 vec4 a=texel*tint;if((rawAlpha!=0||additivePass!=0?texel.a:a.a)<cutoff)discard;
 // BF2's additive pixel shader masks stored RGB before ONE/ONE blending.
 // Fixed-function fog in the sorted pass changes RGB only.
 vec3 c=additivePass!=0?a.rgb*a.a:mix(fogColour,a.rgb,bf2Visibility(depth,fog));
 c=clamp(c,0.,1.);c=mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));
 outputColor=vec4(c,additivePass!=0?texel.a:a.a);})";
 GLuint vs=compileStage(GL_VERTEX_SHADER,vert),fs=compileStage(GL_FRAGMENT_SHADER,frag);
 program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
 GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)throw std::runtime_error("BF2 particle program link");
 matrix=glGetUniformLocation(program,"vp");fogColour=glGetUniformLocation(program,"fogColour");fogRange=glGetUniformLocation(program,"fog");
 glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(1,&buffer);glBindBuffer(GL_ARRAY_BUFFER,buffer);
 cutoff=glGetUniformLocation(program,"cutoff");rawAlpha=glGetUniformLocation(program,"rawAlpha");additivePass=glGetUniformLocation(program,"additivePass");
 lightMode=glGetUniformLocation(program,"lightQuality");lightSun=glGetUniformLocation(program,"effectSun");
 lightShadow=glGetUniformLocation(program,"effectShadow");hemiInfo=glGetUniformLocation(program,"hemiInfo");
 renderOrigin=glGetUniformLocation(program,"sourceOrigin");glUseProgram(program);
 glUniform1i(glGetUniformLocation(program,"groundHemi"),1);
 const unsigned offsets[]={0,3,6,8,12,15},sizes[]={3,3,2,4,3,2};
 for(int i=0;i<6;i++){glEnableVertexAttribArray(i);glVertexAttribPointer(i,sizes[i],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsets[i]*sizeof(float)));}
 glBindVertexArray(0);
}
void MapParticles::setLighting(const questmap::ParticleSceneLighting& scene,std::vector<questmap::ParticleLayerLighting> layers,GLuint texture){
 if(layers.size()!=source.size()||!texture||!std::isfinite(scene.width)||scene.width<=0||!std::isfinite(scene.altitude))
  throw std::runtime_error("Invalid original particle lighting");
 for(const auto& layer:layers)if(!std::isfinite(layer.affection)||!std::isfinite(layer.intensityOffset))
  throw std::runtime_error("Invalid original emitter lighting");
 sceneLight=scene;layerLight=std::move(layers);hemisphere=texture;
 if(!hemiSampler)glGenSamplers(1,&hemiSampler);
 glSamplerParameteri(hemiSampler,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glSamplerParameteri(hemiSampler,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glSamplerParameteri(hemiSampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glSamplerParameteri(hemiSampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
}
void MapParticles::setPlanes(std::vector<questmap::StationaryPlane> placed,const std::vector<GLuint>& textures){
 for(auto& plane:placed){
  auto& e=plane.particle;
  if(e.texture<0 || size_t(e.texture)>=textures.size() || !std::isfinite(e.frequency) || e.frequency<=0 ||
     !std::isfinite(e.life) || e.life<=0 || (plane.radial.mode!=questmap::RadialEmitter::Mode::RadialDirection &&
      plane.radial.mode!=questmap::RadialEmitter::Mode::Radial))
   throw std::runtime_error("Invalid placed radial plane");
  for(const Vec3f axis:plane.basis)
   if(!std::isfinite(dot(axis,axis)))throw std::runtime_error("Invalid placed plane basis");
  e.texture=textures[e.texture];
 }
 planes=std::move(placed);
}
void MapParticles::setBoxes(std::vector<questmap::PlacedBoxEmitter> placed){
 int previous=-1;
 for(const auto& box:placed){
  if(box.emitter<=previous || size_t(box.emitter)>=source.size())
   throw std::runtime_error("Invalid Box emitter reference");
  previous=box.emitter;
 }
 boxes=std::move(placed);
}
void MapParticles::setStandards(std::vector<questmap::PlacedStandardEmitter> placed){
 int previous=-1;
 for(const auto& standard:placed){
  if(standard.emitter<=previous || size_t(standard.emitter)>=source.size())
   throw std::runtime_error("Invalid Standard emitter reference");
  previous=standard.emitter;
 }
 standards=std::move(placed);
}
void MapParticles::setStandardForces(Vec3f wind,std::vector<questmap::StandardSpriteForces> forces){
 if(forces.size()!=standards.size() || !std::isfinite(wind.x) || !std::isfinite(wind.y) || !std::isfinite(wind.z))
  throw std::runtime_error("Invalid Standard particle motion");
 standardTracks.clear();
 for(size_t i=0;i<forces.size();++i){
  const auto& force=forces[i];
  const auto finite=[](float v){return std::isfinite(v);};
  if(!std::all_of(force.gravityCurve.begin(),force.gravityCurve.end(),finite) ||
     !std::all_of(force.resistanceCurve.begin(),force.resistanceCurve.end(),finite) || !finite(force.windAffection))
   throw std::runtime_error("Invalid Standard particle force curve");
  const auto& e=source[standards[i].emitter];
  const float births=(e.life+e.randomLife)*e.frequency;
  if(!finite(births) || births<0 || !finite(e.gravity) || !finite(e.drag))throw std::runtime_error("Invalid Standard particle lifetime");
  standardTracks.emplace_back(size_t(std::ceil(std::min(births,511.f)))+1);
 }
 globalWind=wind;standardForces=std::move(forces);
}
void MapParticles::setStandardDirections(std::vector<questmap::StandardSpriteDirection> directions){
 if(directions.size()!=standards.size())throw std::runtime_error("Invalid Standard particle direction count");
 const auto finite=[](Vec3f v){return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);};
 for(const auto& direction:directions)
  if(!finite(direction.base)||!finite(direction.spreadDegrees))throw std::runtime_error("Invalid Standard particle direction");
 standardDirections=std::move(directions);
}
void MapParticles::setMeshes(std::vector<questmap::ParticleMeshSurface> geometry,std::vector<questmap::MeshLayer> layers,const std::vector<GLuint>& textures){
 for(const auto& m:geometry){
  if(m.indices.empty()||m.indices.size()%3!=0||m.vertices.empty())throw std::runtime_error("Empty imported particle surface");
  for(auto index:m.indices)if(index>=m.vertices.size())throw std::runtime_error("Bad particle mesh vertex index");
 }
 for(auto& layer:layers){
  auto& e=layer.particle;
  if(e.texture<0||size_t(e.texture)>=textures.size()||layer.geometry<0||size_t(layer.geometry)>=geometry.size()||
     !std::isfinite(e.frequency)||e.frequency<=0||!std::isfinite(e.life)||e.life<=0||
     !std::isfinite(e.frequency*(e.life+e.randomLife))||e.frequency*(e.life+e.randomLife)>4096)
   throw std::runtime_error("Invalid imported mesh particle source");
  e.texture=textures[e.texture];
 }
 meshGeometry=std::move(geometry);meshLayers=std::move(layers);meshTracks.clear();
 for(const auto& layer:meshLayers)meshTracks.emplace_back(size_t(std::ceil(layer.particle.frequency*(layer.particle.life+layer.particle.randomLife)))+2);
}
void MapParticles::collectMeshes(float seconds,int quality,Vec3f eye,Vec3f forward,const MapEnvironment& env){
 // Stock MeshParticleSystem simulates in 10 ms increments; both eyes consume the
 // same saved trajectory. Rewinding a capture restarts only the affected records.
 const auto now=std::floor(double(seconds)*100.)/100.;
 const auto range=questmap::MeshVisibilityRange::highDistanceAt(quality,env.viewDistance);
 for(size_t i=0;i<meshLayers.size();++i){
  const auto& layer=meshLayers[i];const auto& e=layer.particle;
  if(e.quality>quality)continue;
  const Vec3f start{e.position.x-origin.x,e.position.y-origin.y,origin.z-e.position.z};
  auto& tracks=meshTracks[i];
  const int latest=int(std::floor(now*e.frequency));
  for(int sequence=std::max(0,latest-int(tracks.size())+1);sequence<=latest;++sequence){
   const unsigned seed=unsigned(sequence)*1013904223u+unsigned(source.size()+planes.size()+i+1)*1664525u;
   const double birth=double(sequence)/e.frequency;
   const float age=float(now-birth),life=e.life+e.randomLife*sample(seed);
   if(age<0||age>=life)continue;
   auto& track=tracks[size_t(sequence)%tracks.size()];
   const int firstTick=int(std::ceil(birth*100.-1e-7));
   const int steps=std::max(0,int(std::llround(now*100.))-firstTick);
   if(track.sequence!=sequence||track.steps>steps){
    track.sequence=sequence;track.steps=0;
    const float speed=(e.speed+e.randomSpeed*(2*sample(seed+2)-1))*std::clamp(e.speedCurve[3],0.f,1.f);
    track.state={{},e.direction*speed};
    const float remainder=float(firstTick*.01-birth);
    if(remainder>0)track.state.advance(remainder,e.gravity,e.drag);
   }
   while(track.steps<steps){track.state.advance(.01f,e.gravity,e.drag);++track.steps;}
   const float t=age/life;
   const auto [size,alpha]=questmap::MeshParticleAppearance::sample(e,t,e.randomSize*(2*sample(seed+1)-1));
   if(alpha<=0||size<=0)continue;
   const float mix=std::min(1.f,curve(e.colorCurve,t));
   const auto c=e.color1*(1-mix)+e.color2*mix;
   const auto& offset=track.state.position;
   const Vec3f p=start+Vec3f{offset.x,offset.y,-offset.z};
   const float opacity=range.opacity(dot(p-eye,forward),layer.alphaCull);
   if(opacity<=0)continue;
   Sprite s{p,c,size,0,alpha*opacity,dot(p-eye,p-eye),0,&e};
   s.alphaTest=0;s.light=layer.light;s.mesh=&meshGeometry[size_t(layer.geometry)];
   s.meshAxes=track.state.basis(layer.directionalScale);
   visible.push_back(s);
  }
 }
}

unsigned MapParticles::draw(const XrMatrix4x4f& vp,const XrPosef& camera,float seconds,int quality,const MapEnvironment& env){
 visible.clear();Vec3f eye{camera.position.x,camera.position.y,camera.position.z};
 size_t nextBox=0,nextStandard=0;
 for(size_t i=0;i<source.size();i++){
  const auto* standard=nextStandard<standards.size() && size_t(standards[nextStandard].emitter)==i ? &standards[nextStandard++] : nullptr;
  const auto* box=nextBox<boxes.size() && size_t(boxes[nextBox].emitter)==i ? &boxes[nextBox++] : nullptr;
  const auto& e=source[i];if(e.quality>quality)continue;
  Vec3f start{e.position.x-origin.x,e.position.y-origin.y,origin.z-e.position.z};
  if(length(start-eye)>env.viewDistance+e.size)continue;
  const int latest=int(std::floor(seconds*e.frequency)),limit=std::min(512,int(std::ceil((e.life+e.randomLife)*e.frequency))+1);
  const auto light=layerLight.empty()?questmap::ParticleLayerLighting{}:layerLight[i];
  for(int k=0;k<limit;k++){
   int sequence=latest-k;unsigned seed=unsigned(sequence)*1013904223u+unsigned(i+1)*1664525u;
   float age=seconds-float(sequence)/e.frequency,life=std::max(.01f,e.life+e.randomLife*sample(seed));
   const bool simulated=standard && !standardForces.empty();
   if(age<0 || (!simulated && age>=life))continue;
   float t=age/life;
   Vec3f motionOffset{};
   if(simulated){
    auto& tracks=standardTracks[nextStandard-1];
    const auto n=int(tracks.size());
    auto& track=tracks[size_t((sequence%n+n)%n)];
    const int tick=int(std::floor(double(seconds)*100));
    const int first=int(std::ceil(double(sequence)*100/e.frequency-1e-7));
    auto birthVelocity=[&]{
     const float speed=e.speed+e.randomSpeed*(2*sample(seed+2)-1);
     const auto direction=standardDirections.empty()?e.direction:
       standardDirections[nextStandard-1].world(standard->basis,seed&0x7fffffffu);
     return direction*speed;
    };
    track.seek(sequence,std::max(0,tick-first),birthVelocity,e,standardForces[nextStandard-1],globalWind,life);
    if(!track.alive)continue;
    t=track.ageFraction;age=track.elapsed;motionOffset=track.motion.position;
   }
   float alpha=std::clamp(curve(e.alphaCurve,t),0.f,1.f);if(alpha<.01f)continue;
   // vsParticle adds the random birth offset after clamping the authored size graph.
   const float sizeOffset=e.randomSize*(2*sample(seed+1)-1);
   const float size=std::min(1.f,curve(e.sizeCurve,t))*e.size+sizeOffset;
   if(size<=0.f)continue;
   Vec3f p=start;
   if(simulated)p=p+Vec3f{motionOffset.x,motionOffset.y,-motionOffset.z};
   else{
    float age2=t*t,travel=(e.speed+e.randomSpeed*(2*sample(seed+2)-1))*age*
     (e.speedCurve[0]*age2*t*.25f+e.speedCurve[1]*age2/3.f+e.speedCurve[2]*t*.5f+e.speedCurve[3])/(1+age*std::max(0.f,e.drag)*.5f);
    p=p+Vec3f{e.direction.x,e.direction.y,-e.direction.z}*travel;
   }
   if(box || standard){
    const auto offset=standard
      ?standard->offset(e.radius,{sample(seed+3),sample(seed+4),sample(seed+5),sample(seed+13),sample(seed+14)})
      :box->offset({sample(seed+3),sample(seed+4),sample(seed+5)},
                   {sample(seed+10)<.5f,sample(seed+11)<.5f,sample(seed+12)<.5f});
    p=p+Vec3f{offset.x,offset.y+(simulated?0.f:.5f*e.gravity*age*age),-offset.z};
   }else{
    p=p+Vec3f{e.radius.x*(2*sample(seed+3)-1),e.radius.y*(2*sample(seed+4)-1)+.5f*e.gravity*age*age,e.radius.z*(2*sample(seed+5)-1)};
   }
   float blend=std::clamp(curve(e.colorCurve,t),0.f,1.f);
   const float animation=age*e.animationSpeed;
   const int whole=int(animation),startFrame=e.randomFrame?int(sample(seed+6)*e.frames):0;
   auto atlasIndex=[&](int step){return e.playOnce?std::min(step,e.frames-1):step%e.frames;};
   const int frame=atlasIndex(startFrame+whole),next=atlasIndex(startFrame+whole+1);
   // BF2 selects AdditiveHigh at both Medium and High. The sorted
   // ParticleMedium and ParticleHigh shaders also interpolate two cells.
   const bool interpolate=quality>=2&&frame!=next;
   float angle=(e.rotation+e.randomRotation*sample(seed+7))*.01745329252f+e.spin*age;
   visible.push_back({p,e.color1*(1-blend)+e.color2*blend,size,angle,alpha,dot(p-eye,p-eye),frame,&e,
                      .0039f,next,interpolate?animation-whole:0.f,false,{},light});
  }
 }
 for(size_t i=0;i<planes.size();++i){
  const auto& plane=planes[i];
  const auto& e=plane.particle;
  if(e.quality>quality)continue;
  const Vec3f start{e.position.x-origin.x,e.position.y-origin.y,origin.z-e.position.z};
  if(length(start-eye)>env.viewDistance+e.size)continue;
  const float clock=seconds+plane.prewarm;
  const int latest=int(std::floor(clock*e.frequency));
  const int first=std::max(0,latest-int(std::ceil((e.life+e.randomLife)*e.frequency)));
  for(int sequence=first;sequence<=latest;++sequence){
   const unsigned seed=unsigned(sequence)*1013904223u+unsigned(source.size()+i+1)*1664525u;
   const float age=clock-float(sequence)/e.frequency,life=e.life+e.randomLife*sample(seed);
   if(age<0 || age>=life)continue;
   const float t=age/life;
   const float alpha=std::clamp(curve(e.alphaCurve,t),0.f,1.f);
   const float size=std::min(1.f,curve(e.sizeCurve,t))*e.size+e.randomSize*(2*sample(seed+1)-1.f);
   if(alpha<=0 || size<=0)continue;
   std::array<float,3> ranges;
   for(unsigned axis=0;axis<3;++axis)
    ranges[axis]=plane.radial.ranges[axis].sample(sample(seed+2+axis),sample(seed+9+axis)<.5f);
   const auto birth=plane.radial.sample(e.radius,e.direction,sample(seed+5),ranges);
   const auto offset=plane.basis[0]*birth.offset.x+plane.basis[1]*birth.offset.y+plane.basis[2]*birth.offset.z;
   const Vec3f p=start+Vec3f{offset.x,offset.y,-offset.z};
   const auto& spin=plane.rotationCurve;
   const float meanSpin=((.25f*spin[0]*t+spin[1]/3.f)*t+.5f*spin[2])*t+spin[3];
   const float angle=(e.rotation+e.randomRotation*sample(seed+6))*.01745329252f+
                     (e.spin+plane.randomSpin*sample(seed+7))*age*meanSpin;
   const float blend=std::clamp(curve(e.colorCurve,t),0.f,1.f);
   visible.push_back({p,e.color1*(1-blend)+e.color2*blend,size,angle,alpha,dot(p-eye,p-eye),0,&e,
                      .0039f,0,0,false,{},plane.light,&plane});
  }
 }
 if(!meshLayers.empty()){
  const XrVector3f localForward{0,0,-1};
  XrVector3f forward;
  XrQuaternionf_RotateVector3f(&forward,&camera.orientation,&localForward);
  collectMeshes(seconds,quality,eye,{forward.x,forward.y,forward.z},env);
 }
 return renderSprites(visible,vp,camera,env,quality);
}
unsigned MapParticles::renderSprites(std::vector<Sprite>& sprites,const XrMatrix4x4f& vp,const XrPosef& camera,const MapEnvironment& env,int lightQuality){
 if(sprites.empty())return 0;
 std::stable_sort(sprites.begin(),sprites.end(),[](const Sprite& a,const Sprite& b){return a.distance>b.distance;});
 glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,vp.m);
 XrVector3f xx{1,0,0},yy{0,1,0},r,u;XrQuaternionf_RotateVector3f(&r,&camera.orientation,&xx);XrQuaternionf_RotateVector3f(&u,&camera.orientation,&yy);
 env.storedFog().apply(fogColour,fogRange);
 glUniform1i(lightMode,hemisphere?lightQuality:0);
 glUniform3f(lightSun,sceneLight.sun.x,sceneLight.sun.y,sceneLight.sun.z);glUniform3f(lightShadow,sceneLight.shadow.x,sceneLight.shadow.y,sceneLight.shadow.z);
 glUniform3f(renderOrigin,origin.x,origin.y,origin.z);
 glUniform4f(hemiInfo,sceneLight.center.x,sceneLight.center.z,hemisphere?sceneLight.width:1.f,sceneLight.altitude);
 const bool useGround=hemisphere&&(lightQuality>=3||std::any_of(sprites.begin(),sprites.end(),[](const Sprite& s){return s.mesh!=nullptr;}));
 GLint oldGroundTexture=0,oldGroundSampler=0;
 if(useGround){
  glActiveTexture(GL_TEXTURE1);
  glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldGroundTexture);glGetIntegerv(GL_SAMPLER_BINDING,&oldGroundSampler);
  glBindTexture(GL_TEXTURE_2D,hemisphere);glBindSampler(1,hemiSampler);
 }
 GLint previousDepth;glGetIntegerv(GL_DEPTH_FUNC,&previousDepth);
 glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);glEnable(GL_BLEND);glActiveTexture(GL_TEXTURE0);glBindSampler(0,0);
 glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,buffer);
 std::vector<Vertex> vertices;vertices.reserve(sprites.size()*6);
 struct Batch{int texture,additive,first,count;float cutoff;bool raw,mesh;};std::vector<Batch> batches;
 const Vec3f eyeRight{r.x,r.y,r.z},eyeUp{u.x,u.y,u.z},eyeForward=cross(eyeUp,eyeRight);
 const Vec3f eyePosition{camera.position.x,camera.position.y,camera.position.z};
 for(const auto& s:sprites){
  const auto& e=*s.emitter;
  float angle=s.angle;
  if(dot(s.velocity,s.velocity)>0){
   // BF2 aligns the texture's vertical axis with the velocity in the view.
   // Different eye positions also change the direction of a receding point.
   const Vec3f offset=s.p-eyePosition;
   const float depth=dot(eyeForward,offset),vz=dot(eyeForward,s.velocity);
   const float dx=depth*dot(eyeRight,s.velocity)-dot(eyeRight,offset)*vz;
   const float dy=depth*dot(eyeUp,s.velocity)-dot(eyeUp,offset)*vz;
   if(dx!=0||dy!=0)angle=std::atan2(dx,dy);
  }
  // Particles.fx rotates the signed texture coordinates inside a fixed quad.
  // The D3D vertex writer supplies displacements -1 and +1. The shader
  // multiplies these by particleMaxSize, measured from the particle centre.
  constexpr float uvScale=.7071067811865475f;
  const float cs=std::cos(angle)*uvScale,sn=std::sin(angle)*uvScale;
  const int rows=(e.frames+e.columns-1)/e.columns;
  if(batches.empty()||batches.back().texture!=e.texture||batches.back().additive!=e.additive||
     batches.back().cutoff!=s.alphaTest||batches.back().raw!=s.testTextureAlpha||batches.back().mesh!=bool(s.mesh))
   batches.push_back({e.texture,e.additive,int(vertices.size()),0,s.alphaTest,s.testTextureAlpha,bool(s.mesh)});
  if(s.mesh){
   for(const auto index:s.mesh->indices){
    const auto& vertex=s.mesh->vertices[index];
    const auto& v=vertex.position;
    const Vec3f local=(s.meshAxes[0]*v.x+s.meshAxes[1]*v.y+s.meshAxes[2]*v.z)*s.size;
    const Vec3f p=s.p+Vec3f{local.x,local.y,-local.z};
    vertices.push_back({{p.x,p.y,p.z},{0,0,0},{vertex.u,vertex.v},
                        {std::clamp(s.colour.x,0.f,1.f),std::clamp(s.colour.y,0.f,1.f),std::clamp(s.colour.z,0.f,1.f),s.alpha},
                        {0,0,0},{s.light.intensityOffset,s.light.affection}});
   }
   batches.back().count+=int(s.mesh->indices.size());
   continue;
  }
  Vec3f axisX=eyeRight,axisY=eyeUp;
  if(s.plane){
   // Stock four-corner table lies in local X/Z; UV top is local +Z.
   axisX=s.plane->basis[0];axisX.z=-axisX.z;
   axisY=s.plane->basis[2];axisY.z=-axisY.z;
  }
  for(int corner:{0,1,2,2,1,3}){
   const int x=(corner&1)?1:-1,y=(corner&2)?1:-1;
   // Original SHORT2 input uses -32768 / 32767 at the negative limit.
   const float u=x<0?-32768.f/32767.f:1.f,v=y<0?-32768.f/32767.f:1.f;
   const float texX=.5f*(1+u*cs-v*sn),texY=.5f*(1-u*sn-v*cs);
   const Vec3f displace=(axisX*float(x)+axisY*float(y))*s.size;
   vertices.push_back({{s.p.x,s.p.y,s.p.z},{displace.x,displace.y,displace.z},
                       {(s.frame%e.columns+texX)/e.columns,(s.frame/e.columns+texY)/rows},
                       {s.colour.x,s.colour.y,s.colour.z,s.alpha},
                       {(s.nextFrame%e.columns+texX)/e.columns,(s.nextFrame/e.columns+texY)/rows,s.frameBlend},
                       {s.light.intensityOffset,s.light.affection}});
  }batches.back().count+=6;
 }
 glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STREAM_DRAW);
 for(const auto& b:batches){
  glUniform1i(lightMode,hemisphere?(b.mesh?3:lightQuality):0);
  if(b.mesh){glEnable(GL_CULL_FACE);glCullFace(GL_BACK);}else glDisable(GL_CULL_FACE);
  glUniform1f(cutoff,b.cutoff);glUniform1i(rawAlpha,b.raw);glBindTexture(GL_TEXTURE_2D,b.texture);
  glUniform1i(additivePass,b.additive);
   glBlendFuncSeparate(b.additive?GL_ONE:GL_SRC_ALPHA,b.additive?GL_ONE:GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);glDrawArrays(GL_TRIANGLES,b.first,b.count);}
 if(useGround){glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,GLuint(oldGroundTexture));glBindSampler(1,GLuint(oldGroundSampler));glActiveTexture(GL_TEXTURE0);}
 glDisable(GL_CULL_FACE);glDepthMask(GL_TRUE);glDepthFunc(previousDepth);glDisable(GL_BLEND);glBindVertexArray(0);return unsigned(sprites.size());
}
void MapParticles::destroy(){if(hemiSampler)glDeleteSamplers(1,&hemiSampler);glDeleteVertexArrays(1,&vao);glDeleteBuffers(1,&buffer);glDeleteProgram(program);}
