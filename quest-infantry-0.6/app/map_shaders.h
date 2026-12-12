#pragma once
#include "map_environment.h"
#include "ground_light_shader.h"
namespace questmap {
// BF2 shader arithmetic takes texture samples in their stored colour space.
// Convert the finished, fogged colour for the headset's sRGB swapchain once.
inline constexpr const char* mapVertex=R"GLSL(#version 300 es
precision highp float;
precision highp int;
layout(location=0) in vec3 p;layout(location=1) in vec3 n;
layout(location=2) in vec2 uv0;layout(location=3) in vec2 uv1;
layout(location=4) in vec2 dirtUV;layout(location=5) in vec2 crackUV;
layout(location=6) in vec2 bakedUV;layout(location=7) in float alpha;layout(location=8) in vec3 tangent;
layout(location=9) in float trackChannel;
uniform highp mat3x2 trackUv[8];
uniform mat4 vp,model;uniform vec3 origin,eye;
uniform int lightCount;uniform vec4 pointPosition[4],pointColour[4];
out vec3 flashLight;
out vec3 pos,N,T;out vec4 coord,damage;out vec2 lm;out float weight,depth;
void main(){
 pos=(model*vec4(p,1)).xyz;N=mat3(model)*n;T=mat3(model)*tangent;
 flashLight=vec3(0);
 for(int i=0;i<lightCount;i++){
  vec3 toLight=pointPosition[i].xyz-pos;float d=length(toLight);
  float range=max(.001,pointPosition[i].w-pointColour[i].w);
  float atten=clamp((pointPosition[i].w-d)/range,0.,1.);
  flashLight+=pointColour[i].rgb*max(dot(normalize(N),toLight/max(.001,d)),0.)*atten;
 }
 vec2 baseUV=uv0;
 if(mode==0 && trackChannel>0.0)baseUV+=trackUv[int(trackChannel)]*vec3(uv1,1.);
 coord=vec4(baseUV,uv1);damage=vec4(dirtUV,crackUV);lm=bakedUV;weight=alpha;
 vec3 relative=(pos-origin)*vec3(1.,1.,-1.);
 if(mode==4)relative=eye+pos*vec3(1.,1.,-1.);
 gl_Position=vp*vec4(relative,1);depth=gl_Position.w;
 if(mode==4)gl_Position.z=gl_Position.w*0.999999;
})GLSL";
inline constexpr const char* mapFragment=R"GLSL(#version 300 es
precision highp float;
precision highp int;
in vec3 flashLight;
in vec3 pos,N,T;in vec4 coord,damage;in vec2 lm;in float weight,depth;out vec4 outColor;
uniform sampler2D baseMap,detailMap,dirtMap,crackMap,normalMap,normalCrack,bakeMap,farMap;
uniform sampler2D layer0,layer1,layer2,layer3,layer4,layer5;
uniform highp sampler2DArray groundMap;
uniform highp samplerCube waterCube;
uniform float waterPhase,waterPower;uniform vec4 waterSpecular;
uniform vec3 origin,eye,sun,sky,specular,toSun,pointColor,treeSun,treeAmbient,terrainSun,terrainSky,water,fogColor;
uniform vec4 fogRange,farTiling,nearTiling[6],atlas;
uniform int cutout,normalUV,hasDetail,hasLight,transparent,lighting,terrain,groundGrid;
uniform float roadMix,patchWidth;
uniform int triplanar[6];
)GLSL" BF2_FOG_VISIBILITY_GLSL BF2_GROUND_LIGHT_GLSL R"GLSL(
vec3 outputLinear(vec3 c){
 c=clamp(c,0.,1.);return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));
}
uniform highp sampler2D actorShadow;
uniform mat4 shadowVP;uniform int shadowQuality;
float sunVisibility(){
 if(shadowQuality==0)return 1.;
 vec3 renderPos=(pos-origin)*vec3(1.,1.,-1.);vec3 q=(shadowVP*vec4(renderPos,1)).xyz*.5+.5;
 if(any(lessThanEqual(q,vec3(0)))||any(greaterThanEqual(q,vec3(1))))return 1.;
 float z=q.z-.0004;
 if(shadowQuality==1)return step(z,texture(actorShadow,q.xy).r);
 vec2 texel=1./vec2(textureSize(actorShadow,0));float sum=0.;
 for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++)sum+=step(z,texture(actorShadow,q.xy+vec2(x,y)*texel).r);
 return sum/9.;
}
vec3 groundLighting(vec3 m){return flashLight+4.*m.g*sunVisibility()*clamp(.25*terrainSun,0.,1.)+clamp(2.*m.b*clamp(.5*terrainSky,0.,1.),0.,1.);}
vec3 nearLayer(sampler2D s,int i,vec2 uv,float h,vec3 blend){
 vec4 tile=nearTiling[i];vec3 top=texture(s,uv*tile.z).rgb;
 if(triplanar[i]==0||terrain<3)return top;
 return blend.x*texture(s,vec2(uv.y,h)*tile.xy+vec2(0,tile.w)).rgb+blend.y*top+
        blend.z*texture(s,vec2(uv.x,h)*tile.xy+vec2(0,tile.w)).rgb;
}
vec2 chartUv(vec2 uv,sampler2D s){vec2 size=vec2(textureSize(s,0));return (uv*(size-1.)+.5)/size;}
void main(){
 vec4 base=texture(baseMap,coord.xy);vec3 color;float opacity=1.;
 vec3 norm=normalize(N);vec3 eyeBF=origin+eye*vec3(1.,1.,-1.);
 if(mode==4){outColor=vec4(outputLinear(base.rgb),1);return;}
 // StaticMesh.fx alpha_one uses the unlit texel and 80% source alpha.
 if(transparent==2){outColor=vec4(outputLinear(base.rgb),.8*base.a);return;}
 if(mode==1||mode==6){
  vec2 uv=coord.xy;float h=-pos.y/patchWidth;
  vec3 weights=max(abs(norm)-vec3(.2,.5,.2),vec3(0));weights/=max(.0001,dot(weights,vec3(1)));
  vec3 top=texture(farMap,uv*farTiling.z).rgb;
  vec3 low=texture(dirtMap,chartUv(uv,dirtMap)).rgb;
  float mountain=top.r;
  if(terrain>=2){
   float x=texture(farMap,vec2(uv.y,h)*farTiling.xy+vec2(0,farTiling.w)).g;
   float z=texture(farMap,vec2(uv.x,h)*farTiling.xy+vec2(0,farTiling.w)).g;
   mountain=dot(weights,vec3(x,top.r,z));
  }
  vec3 detail=vec3(4.*mix(.5,top.b,low.r)*mix(.5,mountain,low.b));
  if(mode==1 && terrain>=2){
   vec3 a=texture(crackMap,chartUv(uv,crackMap)).rgb,b=texture(normalMap,chartUv(uv,normalMap)).rgb;
   // BF2 material slots select blue, green, then red in each RGB chart.
   vec3 nearValue=a.b*nearLayer(layer0,0,uv,h,weights)+a.g*nearLayer(layer1,1,uv,h,weights)+
                  a.r*nearLayer(layer2,2,uv,h,weights)+b.b*nearLayer(layer3,3,uv,h,weights)+
                  b.g*nearLayer(layer4,4,uv,h,weights)+b.r*nearLayer(layer5,5,uv,h,weights);
   detail*=2.*nearValue;
  }
  color=base.rgb*detail*(mode==1?groundLighting(texture(detailMap,uv).rgb):vec3(1));
 }else if(mode==2){
  vec2 tile=pos.xz/patchWidth+float(groundGrid)*.5;
  ivec2 cell=clamp(ivec2(floor(tile)),ivec2(0),ivec2(groundGrid-1));
  vec2 local=clamp(tile-vec2(cell),0.,1.);int page=cell.y*groundGrid+cell.x;
  vec3 light=groundLighting(sampleGroundMap(groundMap,local,page));
  vec3 road=hasDetail==1?mix(texture(detailMap,coord.zw*.1).rgb,base.rgb,roadMix):base.rgb;
  color=road*light;opacity=base.a*weight;
 }else if(mode==3){
  vec2 waveUv=pos.xz/vec2(99.13,71.81);
  vec3 normal=mix(texture(baseMap,waveUv).xyz,texture(detailMap,waveUv).xyz,waterPhase)*2.-1.;
  vec3 ray=normalize(pos-eyeBF),reflection=reflect(ray,normal);
  vec2 tile=pos.xz/patchWidth+float(groundGrid)*.5;
  ivec2 cell=clamp(ivec2(floor(tile)),ivec2(0),ivec2(groundGrid-1));
  vec3 bake=texture(groundMap,vec3(clamp(tile-vec2(cell),0.,1.),float(cell.y*groundGrid+cell.x))).rgb;
  float direct=bake.g*sunVisibility();color=mix(water,texture(waterCube,reflection).rgb,.4+clamp(direct+.75,0.,1.)-1.);
  if(lighting>=2 && waterSpecular.a>0.)color+=waterSpecular.rgb*waterSpecular.a*direct*(waterPower==0.?1.:pow(max(dot(normalize(toSun),normalize(reflection)),0.),waterPower));
  opacity=clamp(bake.r*(1.5-pow(abs(ray.y),30.)),0.,1.);
 }
 else{
  vec4 d=hasDetail==1?texture(detailMap,coord.zw):vec4(1);vec4 surface=base*d;
  if(cutout==1 && surface.a<.5)discard;
  surface.rgb*=texture(dirtMap,damage.xy).rgb;
  vec4 crack=texture(crackMap,damage.zw);surface.rgb=mix(surface.rgb,crack.rgb,crack.a);
  vec3 baked=hasLight==1?texture(bakeMap,lm*atlas.xy+atlas.zw).rgb:vec3(1);
  baked.g*=sunVisibility();vec3 sunDir=normalize(toSun);vec3 shadow;
  if(mode==5){shadow=treeAmbient+treeSun*clamp((dot(norm,sunDir)+.6)/1.4,0.,1.);}
  else{
   vec3 bump=vec3(0,0,1);float nDot=dot(norm,sunDir);
   if(lighting>=2 && normalUV>0 && dot(T,T)>.001){
    bump=normalize(texture(normalMap,normalUV==1?coord.xy:coord.zw).xyz*2.-1.);
    vec3 tangent=normalize(T-norm*dot(norm,T));
    norm=normalize(tangent*bump.x+normalize(cross(tangent,norm))*bump.y+norm*bump.z);
    shadow=2.*(sun*max(dot(norm,sunDir),0.)*baked.g+sky*baked.b*dot(bump,vec3(.78,.52,.65)));
   }else shadow=2.*(sun*max(nDot,0.)*baked.g+.65*sky*(1.-clamp(nDot*.2,0.,1.))*baked.b);
   if(hasLight==1)shadow+=2.*pointColor*baked.r;
  }
  color=surface.rgb*(shadow+flashLight);
  if(lighting>=2 && mode==0){
   vec3 halfVec=normalize(sunDir+normalize(eyeBF-pos));
   color+=specular*pow(max(0.,dot(norm,halfVec)),32.)*baked.g*(hasDetail==1&&cutout==0?d.a:.2);
  }
  opacity=surface.a;
 }
 color=mix(fogColor,color,bf2Visibility(depth,fogRange));
 outColor=vec4(outputLinear(color),(mode==2||transparent==1)?clamp(opacity,0.,1.):1.);
})GLSL";
}
