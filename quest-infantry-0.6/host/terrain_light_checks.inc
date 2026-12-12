#include "ground_light_shader.h"

// The normal map draw has already bound the page array and the std140 width
// table. Sample both sides of the two original 512/128 borders into a linear
// target, independently of the colour, fog and geometry of the visible scene.
static void checkDragonLightmapBorders(){
    struct Sample {float x,z;std::array<int,3> rgb;};
    static constexpr Sample samples[]={
#include "dragon_light_samples.inc"
    };
    constexpr auto vertex=R"(#version 300 es
    void main(){gl_Position=vec4(vec2((gl_VertexID<<1)&2,gl_VertexID&2)*2.-1.,0,1);})";
    constexpr auto fragment=R"(#version 300 es
    precision highp float;
    precision highp int;
    uniform vec2 tile;
    uniform highp sampler2DArray ground;
    out vec4 pixel;
    )" BF2_GROUND_LIGHT_GLSL R"(
    void main(){ivec2 cell=ivec2(floor(tile));
        pixel=vec4(sampleGroundMap(ground,tile-vec2(cell),cell.y*8+cell.x),1);})";
    auto compile=[](GLenum kind,const char* source){
        GLuint id=glCreateShader(kind);glShaderSource(id,1,&source,nullptr);glCompileShader(id);
        GLint ok;glGetShaderiv(id,GL_COMPILE_STATUS,&ok);if(!ok)throw std::runtime_error("Terrain light probe shader");return id;
    };
    const auto vs=compile(GL_VERTEX_SHADER,vertex),fs=compile(GL_FRAGMENT_SHADER,fragment);
    const auto program=glCreateProgram();glAttachShader(program,vs);glAttachShader(program,fs);
    glLinkProgram(program);glDeleteShader(vs);glDeleteShader(fs);
    GLint linked=0;glGetProgramiv(program,GL_LINK_STATUS,&linked);if(!linked)throw std::runtime_error("Terrain light probe linkage");
    GLint saved=0,viewport[4]{};glGetIntegerv(GL_FRAMEBUFFER_BINDING,&saved);glGetIntegerv(GL_VIEWPORT,viewport);
    GLuint fbo=0,colour=0;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenRenderbuffers(1,&colour);glBindRenderbuffer(GL_RENDERBUFFER,colour);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,1,1);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,colour);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Terrain light probe target");
    const auto depth=glIsEnabled(GL_DEPTH_TEST),blend=glIsEnabled(GL_BLEND),cull=glIsEnabled(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glViewport(0,0,1,1);glUseProgram(program);
    glUniform1i(glGetUniformLocation(program,"ground"),14);auto loc=glGetUniformLocation(program,"tile");
    GLuint vao=0;glGenVertexArrays(1,&vao);glBindVertexArray(vao);
    int maximum=0;
    for(const auto& sample:samples){
        glUniform2f(loc,sample.x,sample.z);glDrawArrays(GL_TRIANGLES,0,3);
        std::array<GLubyte,4> rgb{};glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgb.data());
        for(int c=0;c<3;c++)maximum=std::max(maximum,std::abs(int(rgb[c])-sample.rgb[c]));
    }
    glBindVertexArray(0);glDeleteVertexArrays(1,&vao);glBindFramebuffer(GL_FRAMEBUFFER,saved);
    glDeleteRenderbuffers(1,&colour);glDeleteFramebuffers(1,&fbo);glUseProgram(0);glDeleteProgram(program);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    if(depth)glEnable(GL_DEPTH_TEST);if(blend)glEnable(GL_BLEND);if(cull)glEnable(GL_CULL_FACE);
    std::cout<<"DRAGON LIGHTMAP BORDERS samples "<<std::size(samples)<<" max byte difference "<<maximum<<'\n';
    if(glGetError()!=GL_NO_ERROR || maximum>2)throw std::runtime_error("Terrain lightmap differs from original DDS at tile borders");
}
