#include "menu_visual.h"
#include <cmath>
#include <stdexcept>
namespace {
void upload(GLuint& id,unsigned width,unsigned height,const std::vector<std::uint8_t>& rgba,bool allocate){
    if(rgba.size()!=size_t(width)*height*4||!width||!height)throw std::runtime_error("Incomplete menu image");
    if(!id){glGenTextures(1,&id);allocate=true;}glBindTexture(GL_TEXTURE_2D,id);
    if(allocate){glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }else glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
}
}
void MenuVisual::initialize(){
    const char* vs="#version 300 es\nuniform mat4 matrix;uniform vec4 rectangle;out vec2 tex;const vec2 p[6]=vec2[6](vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,0),vec2(1,1),vec2(0,1));void main(){tex=p[gl_VertexID];vec2 uv=rectangle.xy+tex*rectangle.zw;gl_Position=matrix*vec4(uv.x*2.0-1.0,1.0-uv.y*2.0,0,1);}";
    const char* fs="#version 300 es\nprecision highp float;in vec2 tex;uniform sampler2D image;out vec4 color;void main(){color=texture(image,tex);}";
    auto shader=[](GLenum type,const char* source){GLuint id=glCreateShader(type);glShaderSource(id,1,&source,nullptr);glCompileShader(id);GLint ok;glGetShaderiv(id,GL_COMPILE_STATUS,&ok);if(!ok)throw std::runtime_error("Menu shader compile failed");return id;};
    auto v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);
    GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)throw std::runtime_error("Menu shader link failed");
    matrix=glGetUniformLocation(program,"matrix");rectangle=glGetUniformLocation(program,"rectangle");glUseProgram(program);glUniform1i(glGetUniformLocation(program,"image"),0);glGenVertexArrays(1,&vao);
}
void MenuVisual::prepare(const std::shared_ptr<const NativeMenuFrame>& frame){
    if(!frame||frame->serial==serial)return;
    upload(texture,frame->width,frame->height,frame->rgba,width!=frame->width||height!=frame->height);
    width=frame->width;height=frame->height;serial=frame->serial;
    if(!cursorTexture&&frame->cursor){auto& c=*frame->cursor;upload(cursorTexture,c.width,c.height,c.rgba,true);cursorWidth=c.width;cursorHeight=c.height;}
    if(frame->background&&frame->background!=background){auto& b=*frame->background;upload(backgroundTexture,b.width,b.height,b.rgba,!background||background->width!=b.width||background->height!=b.height);}
    background=frame->background;
}
void MenuVisual::draw(const XrMatrix4x4f& vp,const MenuPanel& panel,MenuHit cursor,bool cursorOnly){
    if(!texture||!panel.ready())return;
    XrVector3f position{panel.center.x,panel.center.y,panel.center.z},scale{panel.width()*.5f,panel.width()*.5f/panel.aspect,1};
    XrQuaternionf rotation{0,std::sin(panel.yaw*.5f),0,std::cos(panel.yaw*.5f)};XrMatrix4x4f model,mvp;
    XrMatrix4x4f_CreateTranslationRotationScale(&model,&position,&rotation,&scale);XrMatrix4x4f_Multiply(&mvp,&vp,&model);
    glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,mvp.m);glActiveTexture(GL_TEXTURE0);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glBindVertexArray(vao);
    glUniform4f(rectangle,0,0,1,1);
    if(!cursorOnly){
        if(background&&backgroundTexture){glBindTexture(GL_TEXTURE_2D,backgroundTexture);glDrawArrays(GL_TRIANGLES,0,6);}
        glBindTexture(GL_TEXTURE_2D,texture);glDrawArrays(GL_TRIANGLES,0,6);
    }
    if(cursor.valid&&cursorTexture){glUniform4f(rectangle,cursor.u,cursor.v,float(cursorWidth)/width,float(cursorHeight)/height);glBindTexture(GL_TEXTURE_2D,cursorTexture);glDrawArrays(GL_TRIANGLES,0,6);}
    glBindVertexArray(0);glDisable(GL_BLEND);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
}
void MenuVisual::destroy(){glDeleteTextures(1,&texture);glDeleteTextures(1,&cursorTexture);glDeleteTextures(1,&backgroundTexture);glDeleteProgram(program);glDeleteVertexArrays(1,&vao);program=vao=texture=cursorTexture=backgroundTexture=0;serial=0;background.reset();}
