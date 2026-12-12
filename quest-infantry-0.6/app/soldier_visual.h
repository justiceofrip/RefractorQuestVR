#pragma once
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include "bf2_world.h"
#include "map_environment.h"
#include "video_options.h"

class SoldierLightmap {
public:
    void load(const Bf2World& world);
    void configure(GLuint program,const Bf2World& world)const;
    void bind()const;
    void destroy();
private:
    GLuint texture=0;
};

class SoldierVisual {
public:
    void load(const std::string& directory,int side=1,std::string_view army={});
    void animate(float elapsed,const Encounter& encounter);
    void draw(const XrMatrix4x4f& vp,const Bf2World& world);
    void destroy();
    void options(const VideoOptions& settings);
    void setLighting(const Bf2World& world,const SoldierLightmap& map);
    void setEnvironment(const MapEnvironment& value);
private:
    int team=1;
    std::string assetPath;
    const SoldierLightmap* lightmap=nullptr;
    MapEnvironment environment;GLint fogColorLocation=-1,fogRangeLocation=-1;
    struct Vertex{float p[3],n[3],uv[2];};
    struct Point{float p[3],n[3];};
    struct Sequence{
        float cycle=0;
        unsigned changing=0,frames=48;
        std::vector<Point> base,motion;
        std::vector<int> columns;
        const Point& at(unsigned frame,unsigned vertex)const{
            int column=columns[vertex];
            return frame && column>=0?motion[(frame-1)*changing+column]:base[vertex];
        }
    };
    struct Range{uint32_t start,count,texture;};
    std::vector<GLuint> textures;
    std::vector<int> mipCounts;
    std::vector<Range> ranges;
    std::vector<Sequence> sequences;
    std::vector<Vertex> blended;
    struct ActorPose {GLuint vao=0,vbo=0;unsigned generation=0;bool dead=false;unsigned life=0;float lastPose=-1;};
    std::vector<ActorPose> poses;
    uint32_t vertexCount=0,frameCount=0;
    GLuint vao=0,vbo=0,ibo=0,program=0;
    GLint mvpLocation=-1,modelLocation=-1;
};
