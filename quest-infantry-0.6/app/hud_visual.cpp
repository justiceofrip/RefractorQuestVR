#include "hud_visual.h"
#include "quest_log.h"
#include <GLES2/gl2ext.h>
#include <cmath>
#include <cstring>
#include <stdexcept>
void HudVisual::initialize(GLenum colorTarget){
    legacyBlend=false;
    GLint count=0;
    glGetIntegerv(GL_NUM_EXTENSIONS,&count);
    for(GLint i=0;colorTarget==GL_SRGB8_ALPHA8 && i<count;++i){
        if(std::strcmp(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i)),"GL_EXT_sRGB_write_control")==0){
            legacyBlend=true;
            break;
        }
    }
    const char* vs=R"(#version 300 es
layout(location=0) in vec2 p;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 color;
uniform mat4 matrix;
uniform vec4 maskTransform;
out vec2 tex, maskUV;
out vec4 tint;
void main() {
    gl_Position = matrix * vec4(p,0,1);
    tex = uv;
    tint = color;
    maskUV = (p - maskTransform.xy) * maskTransform.zw;
})";
    const char* fs=R"(#version 300 es
precision highp float;
in vec2 tex, maskUV;
in vec4 tint;
uniform vec4 maskTransform;
uniform sampler2D image, mapMask;
uniform bool linearOutput;
uniform bool solid;
out vec4 color;
void main() {
    color = solid ? tint : texture(image, tex) * tint;
    if (linearOutput) {
        color.rgb = mix(pow((color.rgb + .055) / 1.055, vec3(2.4)), color.rgb / 12.92,
                        lessThanEqual(color.rgb, vec3(.04045)));
    }
    if (maskTransform.z > 0.0) color.a *= texture(mapMask, maskUV).a;
})";
    auto compile=[](GLenum type,const char* code){GLuint s=glCreateShader(type);glShaderSource(s,1,&code,nullptr);glCompileShader(s);GLint ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok)throw std::runtime_error("HUD shader compile");return s;};
    auto v=compile(GL_VERTEX_SHADER,vs),f=compile(GL_FRAGMENT_SHADER,fs);program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)throw std::runtime_error("HUD shader link");
    matrix=glGetUniformLocation(program,"matrix");glUseProgram(program);glUniform1i(glGetUniformLocation(program,"image"),0);
    maskTransform=glGetUniformLocation(program,"maskTransform");
    glUniform1i(glGetUniformLocation(program,"mapMask"),1);
    glUniform1i(glGetUniformLocation(program,"linearOutput"),!legacyBlend);
    solid=glGetUniformLocation(program,"solid");
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
    for(int i=0;i<3;i++){glEnableVertexAttribArray(i);glVertexAttribPointer(i,i==2?4:2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(intptr_t)(i*8));}glBindVertexArray(0);
    // PCVR draws a translucent 32-sided disk with two blue meridians.
    std::array<Vertex,100> mesh{};
    mesh[0]={0,0,0,0,64/255.f,144/255.f,1,80/255.f};
    for(int j=0;j<=32;++j){
        float x=std::cos(j*.19634954085f),y=std::sin(j*.19634954085f);
        mesh[1+j]={x,y,0,0,64/255.f,144/255.f,1,80/255.f};
        mesh[34+j]={x,y,0,0,64/255.f,159/255.f,1,1};mesh[67+j]=mesh[34+j];mesh[67+j].x*=.45f;
    }
    glGenVertexArrays(1,&markerVao);glBindVertexArray(markerVao);glGenBuffers(1,&markerBuffer);glBindBuffer(GL_ARRAY_BUFFER,markerBuffer);
    glBufferData(GL_ARRAY_BUFFER,sizeof(mesh),mesh.data(),GL_STATIC_DRAW);
    for(int i:{0,2}){glEnableVertexAttribArray(i);glVertexAttribPointer(i,i==2?4:2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(intptr_t)(i*8));}
    glBindVertexArray(0);
}
GLuint HudVisual::textureFor(OriginalHud& hud,const std::string& name){
    auto it=textures.find(name);
    if(it!=textures.end())return it->second;
    auto image=hud.texture(name);
    GLuint id=0;
    if(image){
        auto rgba=obf2::texture::decodeRgba8(*image);
        if(rgba.size()!=size_t(image->width)*image->height*4)throw std::runtime_error("HUD image decode");
        glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image->width,image->height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }else{
        ++missing;
        __android_log_print(ANDROID_LOG_WARN,"BF2Quest","HUD missing original texture: %s",name.c_str());
    }
    textures.emplace(name,id);
    return id;
}
void HudVisual::prepare(OriginalHud& hud){
    if(revision==hud.revision())return;revision=hud.revision();vertices.clear();batches.clear();
    glActiveTexture(GL_TEXTURE0);
    minimapMask=textureFor(hud,"Ingame/Minimap/map_Mask.tga");
    for(const auto* p:hud.pieces())for(const auto& range:p->geometry.ranges){
        if(range.indexStart>p->geometry.indices.size()||range.indexCount>p->geometry.indices.size()-range.indexStart)throw std::runtime_error("HUD draw indices");
        std::string name=range.maps.empty()?p->texture:range.maps.front();
        const auto texture=textureFor(hud,name);
        if(!texture)continue;
        batches.push_back({texture,unsigned(vertices.size()),range.indexCount,p->mapMaskTransform});
        for(unsigned j=0;j<range.indexCount;j++){
            auto index=p->geometry.indices[range.indexStart+j];if(index>=p->geometry.vertices.size())throw std::runtime_error("HUD vertex index");const auto& v=p->geometry.vertices[index];
            vertices.push_back({v.position.x,v.position.y,v.uv[0],v.uv[1],p->tint.r,p->tint.g,p->tint.b,p->tint.a});
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STREAM_DRAW);
}
void HudVisual::draw(const XrMatrix4x4f& vp,const XrPosef& head,float depth,float hudScale){
    if(vertices.empty())return;
    // Same default placement calculation as PCVR HudPlacement: 12 m distance,
    // 60 degree vertical field of view and .85 scale, on the tracked head.
    XrVector3f offset{0,0,-depth},rotated;XrQuaternionf_RotateVector3f(&rotated,&head.orientation,&offset);
    XrVector3f pos{head.position.x+rotated.x,head.position.y+rotated.y,head.position.z+rotated.z};
    float halfHeight=depth*std::tan(3.14159265f/6)*hudScale;XrVector3f scale{halfHeight*1280/720,halfHeight,1};XrMatrix4x4f model,mvp;
    XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&head.orientation,&scale);XrMatrix4x4f_Multiply(&mvp,&vp,&model);
    drawMatrix(mvp);
}
void HudVisual::drawPanel(const XrMatrix4x4f& vp,const MenuPanel& panel){
    if(!panel.ready())return;
    XrVector3f pos{panel.center.x,panel.center.y,panel.center.z},scale{panel.width()*.5f,panel.width()*.5f/panel.aspect,1};
    XrQuaternionf rotation{0,std::sin(panel.yaw*.5f),0,std::cos(panel.yaw*.5f)};XrMatrix4x4f model,mvp;
    XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&rotation,&scale);XrMatrix4x4f_Multiply(&mvp,&vp,&model);drawMatrix(mvp);
}
void HudVisual::drawMatrix(const XrMatrix4x4f& mvp){
    if(vertices.empty())return;
    // BF2 filters, tints and blends its HUD artwork in display space. An sRGB
    // attachment can keep those bytes directly when write control is available.
    const bool restoreSrgb=legacyBlend && glIsEnabled(GL_FRAMEBUFFER_SRGB_EXT);
    if(restoreSrgb)glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,mvp.m);glActiveTexture(GL_TEXTURE0);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glBindVertexArray(vao);
    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,minimapMask);glActiveTexture(GL_TEXTURE0);
    std::array<float,4> applied{};
    glUniform4fv(maskTransform,1,applied.data());
    for(const auto& batch:batches){
        if(batch.maskTransform!=applied){
            applied=batch.maskTransform;
            glUniform4fv(maskTransform,1,applied.data());
        }
        glBindTexture(GL_TEXTURE_2D,batch.texture);glDrawArrays(GL_TRIANGLES,batch.start,batch.count);
    }
    glBindVertexArray(0);glDisable(GL_BLEND);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
    if(restoreSrgb)glEnable(GL_FRAMEBUFFER_SRGB_EXT);
}
bool HudVisual::drawSlotMarker(const XrMatrix4x4f& vp,const XrMatrix4x4f& projection,XrVector3f at,int width,int height){
    XrVector4f point{at.x,at.y,at.z,1},clip;XrMatrix4x4f_TransformVector4f(&clip,&vp,&point);
    if(!(clip.w>=.07f&&std::abs(clip.x)<clip.w&&std::abs(clip.y)<clip.w)||width<=0||height<=0)return false;
    XrMatrix4x4f marker;XrMatrix4x4f_CreateIdentity(&marker);
    marker.m[0]=std::max(12.f/width,.055f*projection.m[0]/clip.w);
    marker.m[5]=std::max(12.f/height,.055f*projection.m[5]/clip.w);
    marker.m[12]=clip.x/clip.w;marker.m[13]=clip.y/clip.w;
    const bool restoreSrgb=legacyBlend&&glIsEnabled(GL_FRAMEBUFFER_SRGB_EXT);
    if(restoreSrgb)glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,marker.m);glUniform4f(maskTransform,0,0,0,0);glUniform1i(solid,1);
    glBindVertexArray(markerVao);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_FAN,0,34);glDisable(GL_BLEND);glLineWidth(1);
    glDrawArrays(GL_LINE_STRIP,34,33);glDrawArrays(GL_LINE_STRIP,67,33);
    glUniform1i(solid,0);glBindVertexArray(0);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
    if(restoreSrgb)glEnable(GL_FRAMEBUFFER_SRGB_EXT);
    return true;
}
void HudVisual::destroy(){for(auto [name,id]:textures)if(id)glDeleteTextures(1,&id);textures.clear();glDeleteBuffers(1,&markerBuffer);glDeleteVertexArrays(1,&markerVao);glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);vbo=vao=program=markerBuffer=markerVao=0;}
