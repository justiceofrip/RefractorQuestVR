#pragma once
#include "map_environment.h"

namespace soldierShaders {
GLuint createProgram();
// Diffuse part of BF2 SkinnedMesh.fx, HemiAndSunAndColorPV.
inline constexpr const char* vertex=R"GLSL(#version 300 es
precision highp float;
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in vec2 uv;
uniform mat4 mvp,model;
uniform vec3 sunDirection,sunColor;
uniform vec2 gameOrigin;
uniform vec4 hemiInfo; // center XZ, width, interpolation bias
out vec2 tex;
out vec3 groundUVAndLerp,directSun;
out float fogDepth;
void main(){
    gl_Position=mvp*vec4(p,1.);
    gl_PointSize=1.;
    fogDepth=gl_Position.w;
    tex=uv;
    vec3 normal=normalize(n);
    vec3 nativeNormal=normal*vec3(1.,1.,-1.);
    vec3 worldNormal=mat3(model)*normal*vec3(1.,1.,-1.);
    vec2 gameXZ=gameOrigin+(model*vec4(p,1.)).xz*vec2(1.,-1.);
    vec2 groundUV=.5+(gameXZ+nativeNormal.xz-hemiInfo.xy)/hemiInfo.z;
    groundUVAndLerp=vec3(groundUV.x,1.-groundUV.y,(nativeNormal.y+1.)*.5-hemiInfo.w);
    directSun=max(dot(worldNormal,-sunDirection),0.)*sunColor;
}
)GLSL";

inline constexpr const char* fragment=R"GLSL(#version 300 es
precision highp float;
uniform highp sampler2D image,groundMap;
uniform vec3 skyColor,ambientColor;
in vec2 tex;
in vec3 groundUVAndLerp,directSun;
out vec4 color;
)GLSL" BF2_FOG_GLSL R"GLSL(
vec3 toLinear(vec3 v){
    return mix(v/12.92,pow((v+.055)/1.055,vec3(2.4)),greaterThan(v,vec3(.04045)));
}
void main(){
    vec4 albedo=texture(image,tex);
    if(albedo.a<.35)discard;
    vec4 ground=texture(groundMap,groundUVAndLerp.xy);
    vec3 hemi=mix(ground.rgb,skyColor,groundUVAndLerp.z);
    // BF2 passes direct sunlight through a D3D9 pixel shader COLOR input.
    vec3 light=clamp(clamp(directSun,0.,1.)*ground.a*ground.a+ambientColor*hemi,0.,1.);
    color=vec4(toLinear(bf2Fog(light*albedo.rgb)),1.);
}
)GLSL";
}
