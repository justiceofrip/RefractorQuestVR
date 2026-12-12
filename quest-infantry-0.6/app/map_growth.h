#pragma once
#include "map_environment.h"
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include "map_asset.h"
#include <istream>
#include <vector>

class MapGrowth {
public:
 void load(std::istream&,std::vector<GLuint> terrainColour,GLuint terrainLighting,GLuint pageSizes,const questmap::Environment&,XrVector3f origin);
 unsigned draw(const XrMatrix4x4f& vp,XrVector3f eye,float time,float viewScale,const MapEnvironment& fog);
 void options(int textureQuality);
 void destroy();
 bool ready()const{return program!=0;}
 XrVector3f samplePosition()const;
private:
 struct Model {GLuint vao=0,vbo=0,ibo=0;unsigned count=0;float terrainTint=1;};
 struct Group {int x,z;unsigned model,count,first;};
 std::vector<Model> models;
 std::vector<Group> groups;
 std::vector<GLuint> colours;
 GLuint program=0,atlas=0,instances=0,lighting=0,lightSizes=0;
 GLint matrix=-1,eyePosition=-1,timeLocation=-1,pageLocation=-1,tintLocation=-1,viewLocation=-1,fogColor=-1,fogRange=-1;
 XrVector3f origin{},probe{};
 float distance=0,fadeScale=0,sway=0,brightness=0,alphaRef=0,patch=256,edge=16;
 int grid=0,levels=1;
};

