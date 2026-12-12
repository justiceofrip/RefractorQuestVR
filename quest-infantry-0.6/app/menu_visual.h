#pragma once
#include "menu_worker.h"
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
class MenuVisual {
public:
    void initialize();
    void prepare(const std::shared_ptr<const NativeMenuFrame>&);
    void draw(const XrMatrix4x4f& localViewProjection,const MenuPanel&,MenuHit cursor,bool cursorOnly=false);
    void destroy();
private:
    GLuint program=0,vao=0,texture=0,cursorTexture=0,backgroundTexture=0;
    GLint matrix=-1,rectangle=-1;
    unsigned width=0,height=0,cursorWidth=0,cursorHeight=0;
    std::uint64_t serial=0;
    std::shared_ptr<const MenuBitmap> background;
};
