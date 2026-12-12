#include "soldier_shaders.h"

// Use the gameplay shader, upload, uniforms and sRGB render target. The PC
// reference reader compares pixels independently from the original Sky.con/DDS.
static void checkSoldierLighting(const Bf2World& world,const MapEnvironment& scene){
    SoldierLightmap map;
    map.load(world);
    GLuint program=soldierShaders::createProgram(),albedo,vao;
    map.configure(program,world);
    map.bind();
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&albedo);glBindTexture(GL_TEXTURE_2D,albedo);
    // Midpoint of contrasting texels exercises the soldier material's stored
    // color-space filtering as well as the final framebuffer conversion.
    const uint8_t pixels[]={57,121,197,255,221,245,249,255};
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glUniform1i(glGetUniformLocation(program,"image"),0);
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);
    glClearColor(1,0,1,1);glClear(GL_COLOR_BUFFER_BIT);
    XrMatrix4x4f centerPixel{};
    const auto mvpUniform=glGetUniformLocation(program,"mvp");
    const auto fogRange=glGetUniformLocation(program,"fogRange");
    const auto fogColor=glGetUniformLocation(program,"fogColor");
    const GLint modelUniform=glGetUniformLocation(program,"model");
    const XrVector3f normals[]={{0,1,0},{0,-1,0},{0,0,1},{1,0,0},{1,1,1},{-1,-1,-1}};
    struct Probe{float x,z;XrVector3f n;int turn,fog;};
    std::vector<Probe> input;
    auto origin=world.toGame({});
    glVertexAttrib3f(0,.5f,1.f,-.25f);
    glVertexAttrib2f(2,.5f,.5f);
    for(int fog:{0,1}){
      auto environment=scene.storedFog();
      if(!fog)environment.range[1]=environment.range[0];
      environment.apply(fogColor,fogRange);
      centerPixel.m[15]=fog?(scene.range[0]+scene.range[1])*.5f:1.f;
      glUniformMatrix4fv(mvpUniform,1,GL_FALSE,centerPixel.m);
      for(const float x:{-441.75f,-242.5f,-24.375f,151.125f,490.5f}){
        for(const float z:{-374.25f,-105.125f,36.75f,203.5f}){
            for(int turn:{0,1})for(auto n:normals){
                // Quarter-turn about render Y. Cancel local vertex offset in the
                // translation so all six normals are sampled at the named point.
                const float c=turn?0.f:1.f,s=turn?1.f:0.f;
                XrMatrix4x4f model{};
                model.m[0]=c;model.m[2]=-s;model.m[5]=1;model.m[8]=s;model.m[10]=c;model.m[15]=1;
                model.m[12]=x-origin.x-(.5f*c-.25f*s);
                model.m[14]=origin.z-z-(-.5f*s-.25f*c);
                glUniformMatrix4fv(modelUniform,1,GL_FALSE,model.m);
                glVertexAttrib3f(1,n.x,n.y,n.z);
                glViewport(static_cast<GLint>(input.size()),0,1,1);
                glDrawArrays(GL_POINTS,0,1);
                input.push_back({x,z,n,turn,fog});
            }
        }
      }
    }
    std::vector<uint8_t> rgb(input.size()*4);
    glReadPixels(0,0,GLsizei(input.size()),1,GL_RGBA,GL_UNSIGNED_BYTE,rgb.data());
    if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Soldier lighting GPU probe failed");
    for(size_t i=0;i<input.size();i++){
        const auto& p=input[i];
        std::cout<<"SOLDIER-LIGHT "<<p.x<<' '<<p.z<<' '<<p.n.x<<' '<<p.n.y<<' '<<p.n.z<<' '<<p.turn<<' '<<p.fog
                 <<' '<<int(rgb[i*4])<<' '<<int(rgb[i*4+1])<<' '<<int(rgb[i*4+2])<<'\n';
    }
    glEnable(GL_DEPTH_TEST);glBindVertexArray(0);glDeleteVertexArrays(1,&vao);
    glDeleteProgram(program);glUseProgram(0);glDeleteTextures(1,&albedo);map.destroy();
}
