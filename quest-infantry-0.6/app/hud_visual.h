#pragma once
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include <map>
#include "original_hud.h"
#include "menu_controls.h"
class HudVisual {
public:
    void initialize(GLenum colorTarget=GL_SRGB8_ALPHA8);
    void prepare(OriginalHud& hud);
    void draw(const XrMatrix4x4f& vp,const XrPosef& head,float depth=12,float hudScale=.85f);
    void drawPanel(const XrMatrix4x4f& localViewProjection,const MenuPanel& panel);
    bool drawSlotMarker(const XrMatrix4x4f& vp,const XrMatrix4x4f& projection,XrVector3f at,int width,int height);
    void destroy();
    unsigned missingTextures()const{return missing;}
private:
    struct Vertex {float x,y,u,v,r,g,b,a;};
    struct Batch {GLuint texture;unsigned start,count;std::array<float,4> maskTransform;};
    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
    std::map<std::string,GLuint> textures;
    GLuint program=0,vao=0,vbo=0;
    GLuint markerVao=0,markerBuffer=0;
    GLint solid=-1;
    GLint matrix=-1,maskTransform=-1;
    GLuint minimapMask=0;
    bool legacyBlend=false;
    unsigned revision=0,missing=0;
    void drawMatrix(const XrMatrix4x4f& mvp);
    GLuint textureFor(OriginalHud& hud,const std::string& name);
};
