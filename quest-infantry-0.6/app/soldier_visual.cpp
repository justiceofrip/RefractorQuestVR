#include "soldier_visual.h"
#include "quest_log.h"
#include "diffuse_texture.h"
#include "soldier_shaders.h"
#include <fstream>
#include <stdexcept>
#include <cstring>
#include <algorithm>
#include <cmath>
namespace {
template<class T>T read(std::istream& in){T v{};in.read((char*)&v,sizeof(v));if(!in)throw std::runtime_error("Short soldier asset");return v;}
GLuint shader(GLenum type,const char* text){
    GLuint id=glCreateShader(type);glShaderSource(id,1,&text,nullptr);glCompileShader(id);
    GLint ok;glGetShaderiv(id,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char error[2048]{};glGetShaderInfoLog(id,sizeof(error),nullptr,error);glDeleteShader(id);
        throw std::runtime_error(std::string("Soldier shader: ")+error);
    }
    return id;
}
}
GLuint soldierShaders::createProgram(){
    auto v=shader(GL_VERTEX_SHADER,vertex),f=shader(GL_FRAGMENT_SHADER,fragment);
    GLuint program=glCreateProgram();
    glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);
    glDeleteShader(v);glDeleteShader(f);
    GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok){
        char error[2048]{};glGetProgramInfoLog(program,sizeof(error),nullptr,error);glDeleteProgram(program);
        throw std::runtime_error(std::string("Soldier shader link: ")+error);
    }
    return program;
}
void SoldierVisual::load(const std::string& directory,int side,std::string_view army){
    if(army.empty())army=side==2?"us":"mec";
    const auto path=directory+"/"+std::string(army)+"-medic.bqa";
    if(assetPath==path && team==side)return;
    destroy();
    team=side;
    std::ifstream in(path,std::ios::binary);char magic[4]{};in.read(magic,4);
    auto version=read<uint32_t>(in);
    const bool directional=version==7 && !std::memcmp(magic,"BQA7",4);
    const bool proneTransition=directional || (version==6 && !std::memcmp(magic,"BQA6",4));
    const bool fullStances=proneTransition || (version==5 && !std::memcmp(magic,"BQA5",4));
    const bool nativeCycles=fullStances || (version==4 && !std::memcmp(magic,"BQA4",4));
    const bool dds=nativeCycles || (version==3 && !std::memcmp(magic,"BQA3",4));
    if(!dds && !(version==2 && !std::memcmp(magic,"BQA2",4)))throw std::runtime_error("Unrecognized soldier asset");
    vertexCount=read<uint32_t>(in);uint32_t count=read<uint32_t>(in),rangeCount=read<uint32_t>(in);frameCount=read<uint32_t>(in);float fps=read<float>(in);uint32_t nt=read<uint32_t>(in);
    if(!vertexCount||vertexCount>50000||!count||count>300000||count%3||!rangeCount||rangeCount>32||nt>32||!nt||!std::isfinite(fps)||fps<1||fps>60)throw std::runtime_error("Soldier asset limits");
    sequences.resize(fullStances?6:2);
    for(unsigned i=0;i<sequences.size();++i){
        auto& cycle=sequences[i].cycle;
        cycle=nativeCycles?read<float>(in):(48/fps)*(i%2?1.5f:1.f);
        if(!(std::isfinite(cycle) && cycle>0))throw std::runtime_error("Invalid soldier visual cycle");
    }
    unsigned extra=0;
    for(unsigned i=0;i<(directional?5u:unsigned(proneTransition));++i){
        const unsigned frames=read<uint32_t>(in);
        const float fade=read<float>(in);
        if(frames<2 || frames>120 || !(fade>=0 && fade<=frames/fps))throw std::runtime_error("Invalid soldier visual transition");
        sequences.emplace_back().frames=frames;extra+=frames;
    }
    if(frameCount!=(fullStances?288:96)+extra)throw std::runtime_error("Incorrect soldier total frames");
    for(unsigned i=0;i<nt;i++){
        auto size=read<uint32_t>(in);if(size>128*1024*1024)throw std::runtime_error("Invalid soldier texture length");
        std::vector<unsigned char> bytes(size);in.read((char*)bytes.data(),size);if(!in)throw std::runtime_error("Short soldier texture");
        GLuint id;glGenTextures(1,&id);textures.push_back(id);glBindTexture(GL_TEXTURE_2D,id);
        if(dds && (bytes.size()<4||std::memcmp(bytes.data(),"DDS ",4)))throw std::runtime_error("Missing soldier DDS");
        mipCounts.push_back(uploadDiffuseTexture(bytes,GL_RGBA8));
    }
    for(unsigned i=0;i<rangeCount;i++){auto r=read<Range>(in);if(r.start>count||r.count>count-r.start||r.texture>=nt||r.count%3)throw std::runtime_error("Soldier draw range");ranges.push_back(r);}
    std::vector<uint32_t> indices(count);in.read((char*)indices.data(),count*4);for(auto i:indices)if(i>=vertexCount)throw std::runtime_error("Soldier index");
    blended.resize(vertexCount);
    if(fullStances)for(auto& v:blended)in.read(reinterpret_cast<char*>(v.uv),sizeof(v.uv));
    for(auto& seq:sequences){
        seq.base.resize(vertexCount);
        seq.columns.assign(vertexCount,-1);
        if(fullStances){
            seq.changing=read<uint32_t>(in);
            if(seq.changing>vertexCount)throw std::runtime_error("Invalid soldier motion count");
            for(unsigned i=0;i<seq.changing;++i){
                auto vertex=read<uint32_t>(in);
                if(vertex>=vertexCount || seq.columns[vertex]>=0)throw std::runtime_error("Invalid soldier motion index");
                seq.columns[vertex]=int(i);
            }
            seq.motion.resize(size_t(seq.changing)*(seq.frames-1));
            in.read(reinterpret_cast<char*>(seq.base.data()),seq.base.size()*sizeof(Point));
            if(!seq.motion.empty())in.read(reinterpret_cast<char*>(seq.motion.data()),seq.motion.size()*sizeof(Point));
        }else{
            seq.changing=vertexCount;
            seq.motion.resize(size_t(vertexCount)*47);
            std::vector<Vertex> frame(vertexCount);
            for(unsigned f=0;f<48;++f){
                in.read(reinterpret_cast<char*>(frame.data()),frame.size()*sizeof(Vertex));
                for(unsigned i=0;i<vertexCount;++i){
                    auto& dst=f?seq.motion[(f-1)*vertexCount+i]:seq.base[i];
                    std::copy_n(frame[i].p,3,dst.p);std::copy_n(frame[i].n,3,dst.n);
                    if(!f){seq.columns[i]=int(i);std::copy_n(frame[i].uv,2,blended[i].uv);}
                }
            }
        }
        if(!in)throw std::runtime_error("Short soldier animation");
        for(auto* points:{&seq.base,&seq.motion})for(const auto& v:*points){
            for(float f:v.p)if(!std::isfinite(f)||std::abs(f)>5)throw std::runtime_error("Soldier pose invalid");
            for(float f:v.n)if(!std::isfinite(f))throw std::runtime_error("Soldier normal invalid");
        }
    }
    for(unsigned i=0;i<vertexCount;++i){
        const auto& p=sequences.front().base[i];
        std::copy_n(p.p,3,blended[i].p);std::copy_n(p.n,3,blended[i].n);
    }
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,blended.size()*sizeof(Vertex),blended.data(),GL_DYNAMIC_DRAW);
    glGenBuffers(1,&ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ibo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*4,indices.data(),GL_STATIC_DRAW);
    for(int a=0;a<3;a++){glEnableVertexAttribArray(a);glVertexAttribPointer(a,a==2?2:3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(intptr_t)(a==0?0:a==1?12:24));}
    program=soldierShaders::createProgram();
    mvpLocation=glGetUniformLocation(program,"mvp");modelLocation=glGetUniformLocation(program,"model");glUseProgram(program);glUniform1i(glGetUniformLocation(program,"image"),0);glBindVertexArray(0);
    fogColorLocation=glGetUniformLocation(program,"fogColor");fogRangeLocation=glGetUniformLocation(program,"fogRange");
    __android_log_print(ANDROID_LOG_INFO,"BF2Quest","SOLDIER original %s Medic loaded vertices=%u triangles=%u frames=%u textures=%u",std::string(army).c_str(),vertexCount,count/3,frameCount,nt);
    assetPath=path;
}
void SoldierVisual::options(const VideoOptions& settings){
    setDiffuseOptions(textures,mipCounts,settings);
}
void SoldierVisual::setEnvironment(const MapEnvironment& value){
    // The gameplay shader applies PC fog before decoding the final display color.
    environment=value.storedFog();
}
void SoldierLightmap::load(const Bf2World& world){
    const auto& light=world.soldierLighting();
    std::string error;
    auto dds=obf2::texture::loadDds(light.groundMap,&error);
    if(!dds || dds->mips.empty())throw std::runtime_error("Soldier hemisphere DDS: "+error);
    GLint maxSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxSize);
    if(dds->width>unsigned(maxSize) || dds->height>unsigned(maxSize))
        throw std::runtime_error("Soldier hemisphere texture exceeds device limit");
    destroy();
    glGenTextures(1,&texture);
    bind();
    const auto levels=GLsizei(dds->mips.size());
    glTexStorage2D(GL_TEXTURE_2D,levels,GL_RGBA8,dds->width,dds->height);
    for(int i=0;i<levels;i++){
        const auto& mip=dds->mips[i];
        auto rgba=obf2::texture::decodeRgba8(*dds,i);
        if(rgba.size()!=size_t(mip.width)*mip.height*4)throw std::runtime_error("Invalid soldier hemisphere mip");
        glTexSubImage2D(GL_TEXTURE_2D,i,0,0,mip.width,mip.height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    }
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glActiveTexture(GL_TEXTURE0);
}
void SoldierLightmap::bind()const{
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,texture);
}
void SoldierLightmap::destroy(){
    glDeleteTextures(1,&texture);
    texture=0;
}
void SoldierLightmap::configure(GLuint program,const Bf2World& world)const{
    glUseProgram(program);
    const auto& light=world.soldierLighting();
    auto color=[&](const char* name,obf2::Vec3f v){glUniform3f(glGetUniformLocation(program,name),v.x,v.y,v.z);};
    color("sunColor",light.sun);
    color("sunDirection",light.direction);
    color("skyColor",light.sky);
    color("ambientColor",light.ambient);
    auto origin=world.toGame({});
    glUniform2f(glGetUniformLocation(program,"gameOrigin"),origin.x,origin.z);
    glUniform4f(glGetUniformLocation(program,"hemiInfo"),light.center.x,light.center.z,light.size,light.bias);
    glUniform1i(glGetUniformLocation(program,"groundMap"),1);
}
void SoldierVisual::setLighting(const Bf2World& world,const SoldierLightmap& map){
    map.configure(program,world);
    lightmap=&map;
}
void SoldierVisual::animate(float,const Encounter& encounter){
    if(!vertexCount)return;
    while(poses.size()<encounter.enemies().size()){
        ActorPose p;glGenVertexArrays(1,&p.vao);glBindVertexArray(p.vao);glGenBuffers(1,&p.vbo);glBindBuffer(GL_ARRAY_BUFFER,p.vbo);glBufferData(GL_ARRAY_BUFFER,blended.size()*sizeof(Vertex),blended.data(),GL_DYNAMIC_DRAW);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ibo);
        for(int a=0;a<3;a++){glEnableVertexAttribArray(a);glVertexAttribPointer(a,a==2?2:3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)(intptr_t)(a==0?0:a==1?12:24));}poses.push_back(p);
    }
    const unsigned loop=48;
    for(size_t actor=0;actor<encounter.enemies().size();actor++){
        const auto& e=encounter.enemies()[actor];auto& cache=poses[actor];if(e.team!=team)continue;
        if(cache.generation!=encounter.generation()||cache.life!=e.lifeId){cache.generation=encounter.generation();cache.dead=false;cache.life=e.lifeId;cache.lastPose=-1;}
        if(cache.dead && e.health<=0)continue;
        if(cache.dead)cache.lastPose=-1;
        cache.dead=e.health<=0;
        if(!cache.dead && e.age==cache.lastPose)continue;
        cache.lastPose=e.age;
        const unsigned stance=sequences.size()>=6?e.animationStance():0;
        const auto& still=sequences.at(stance*2);
        const auto& moving=sequences.at(stance*2+1);
        auto idleFrame=soldierCycleFrame(e.age+float(actor)*.23f,loop,still.cycle);
        auto walkFrame=soldierCycleFrame(e.strideDistance,loop,moving.cycle);
        const auto specialSequence=6+unsigned(e.postureChange.direction);
        const auto transition=e.postureChange.active && specialSequence<sequences.size();
        const auto oneShot=transition?soldierOneShotFrame(e.postureChange.frame,sequences[specialSequence].frames):SoldierAnimationFrame{};
        auto pose=[&](const Sequence& sequence,SoldierAnimationFrame f,unsigned i){
            Point v=sequence.at(f.first,i);
            const auto& next=sequence.at(f.second,i);
            for(int k=0;k<3;k++){v.p[k]+=f.weight*(next.p[k]-v.p[k]);v.n[k]+=f.weight*(next.n[k]-v.n[k]);}
            return v;
        };
        for(unsigned i=0;i<vertexCount;i++){
            auto idle=pose(still,idleFrame,i),walk=pose(moving,walkFrame,i);
            auto& v=blended[i];
            for(int k=0;k<3;k++){v.p[k]=idle.p[k]+e.walkBlend*(walk.p[k]-idle.p[k]);v.n[k]=idle.n[k]+e.walkBlend*(walk.n[k]-idle.n[k]);}
            if(transition){
                const auto special=pose(sequences[specialSequence],oneShot,i);
                for(int k=0;k<3;++k){
                    v.p[k]+=e.postureChange.weight*(special.p[k]-v.p[k]);
                    v.n[k]+=e.postureChange.weight*(special.n[k]-v.n[k]);
                }
            }
        }
        glBindBuffer(GL_ARRAY_BUFFER,cache.vbo);glBufferSubData(GL_ARRAY_BUFFER,0,blended.size()*sizeof(Vertex),blended.data());
    }
    glBindVertexArray(0);
}
void SoldierVisual::draw(const XrMatrix4x4f& vp,const Bf2World& world){
    lightmap->bind();
    glUseProgram(program);glActiveTexture(GL_TEXTURE0);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);glBindVertexArray(vao);
    environment.apply(fogColorLocation,fogRangeLocation);
    for(size_t i=0;i<world.encounter().enemies().size();i++){
        const auto& e=world.encounter().enemies()[i];if(e.team!=team)continue;glBindVertexArray(i<poses.size()?poses[i].vao:vao);
        if(e.health<=0 && (world.round().running()?e.deathCharged:e.deadTime>6))continue;
        auto feet=world.toRender(e.feet);XrVector3f pos{feet.x,feet.y,feet.z},scale{1,1,1};
        XrQuaternionf yaw{0,std::sin(-e.yaw*.5f),0,std::cos(-e.yaw*.5f)},q=yaw;
        // Temporary fall presentation, explicitly not BF2 ragdoll physics.
        if(e.health<=0){float t=std::clamp(e.deadTime/.65f,0.f,1.f);t=t*t*(3-2*t);float angle=t*1.5707963f;XrQuaternionf fall{std::sin(angle*.5f),0,0,std::cos(angle*.5f)};XrQuaternionf_Multiply(&q,&yaw,&fall);pos.y+=.18f*t;}
        XrMatrix4x4f model,mvp;XrMatrix4x4f_CreateTranslationRotationScale(&model,&pos,&q,&scale);XrMatrix4x4f_Multiply(&mvp,&vp,&model);
        glUniformMatrix4fv(mvpLocation,1,GL_FALSE,mvp.m);glUniformMatrix4fv(modelLocation,1,GL_FALSE,model.m);
        for(auto& r:ranges){glBindTexture(GL_TEXTURE_2D,textures[r.texture]);glDrawElements(GL_TRIANGLES,r.count,GL_UNSIGNED_INT,(void*)(intptr_t)(r.start*4));}
    }glBindVertexArray(0);
}
void SoldierVisual::destroy(){
    assetPath.clear();
    for(auto& pose:poses){glDeleteBuffers(1,&pose.vbo);glDeleteVertexArrays(1,&pose.vao);}
    poses.clear();
    for(auto texture:textures)glDeleteTextures(1,&texture);
    textures.clear();mipCounts.clear();ranges.clear();sequences.clear();blended.clear();
    glDeleteBuffers(1,&vbo);glDeleteBuffers(1,&ibo);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);
    vertexCount=frameCount=vbo=ibo=vao=program=0;
}
