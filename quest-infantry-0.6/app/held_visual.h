#pragma once
#include "scene.h"
#include "tracked_hands.h"
#include "vr_pose_xr.h"
#include "obf2/mesh/skeleton.h"
#include "obf2/vfs/filesystem.h"
#include <array>
#include <map>

// The original first-person arm rigs and each bundled item's joints share the
// same pose. Only the tracked item's world transform is specific to VR.
class HeldVisual {
    struct Binding {uint32_t joint; XrMatrix4x4f inverseBind;};
    struct Part {GLuint vao=0,vbo=0,ibo=0;unsigned material=0,indices=0;std::vector<Binding> rig;};
    struct Clip {unsigned frames=0;std::vector<XrMatrix4x4f> poses;};
    struct Item {TrackedHands tracking;std::vector<Part> parts;std::array<Clip,6> clips;};
    struct Material {unsigned texture,mode;};
    std::vector<Material> materials;
    std::array<std::vector<Part>,2> arms;
    std::map<int,Item> items;
    std::vector<XrMatrix4x4f> joints;
    std::vector<int> parents;
    GLuint program=0;
    GLint vpLoc=-1,modelLoc=-1,paletteLoc=-1,modeLoc=-1;
    unsigned rootJoint=0,cameraJoint=0;
    int current=-1,motion=0,previousAmmo=0;
    float time=0;bool trackedPose=false,wasArmed=false;
    static unsigned count(std::istream& in,unsigned max){
        unsigned n=Scene::take<uint32_t>(in);if(n>max)throw std::runtime_error("First-person data count");return n;
    }
    static void read(std::istream& in,void* target,size_t size){
        in.read(static_cast<char*>(target),size);if(!in)throw std::runtime_error("Short first-person data");
    }
    std::vector<Part> mesh(std::istream& in){
        std::vector<Part> parts(count(in,128));
        for(auto& part:parts){
            part.material=count(in,unsigned(materials.size()-1));part.rig.resize(count(in,26));
            if(part.rig.empty())throw std::runtime_error("Empty hand rig");
            for(auto& b:part.rig){b.joint=count(in,unsigned(joints.size()-1));read(in,&b.inverseBind,sizeof(b.inverseBind));}
            unsigned vertices=count(in,100000);part.indices=count(in,300000);
            std::vector<float> v(vertices*11);std::vector<uint32_t> idx(part.indices);
            read(in,v.data(),v.size()*4);read(in,idx.data(),idx.size()*4);
            if(v.empty()||idx.empty()||*std::max_element(idx.begin(),idx.end())>=vertices)throw std::runtime_error("Invalid hand mesh");
            glGenVertexArrays(1,&part.vao);glBindVertexArray(part.vao);
            glGenBuffers(1,&part.vbo);glBindBuffer(GL_ARRAY_BUFFER,part.vbo);glBufferData(GL_ARRAY_BUFFER,v.size()*4,v.data(),GL_STATIC_DRAW);
            glGenBuffers(1,&part.ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,part.ibo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,idx.size()*4,idx.data(),GL_STATIC_DRAW);
            for(int a=0;a<4;a++){glEnableVertexAttribArray(a);int offset[]={0,3,6,8};glVertexAttribPointer(a,a==2?2:3,GL_FLOAT,GL_FALSE,44,reinterpret_cast<void*>(intptr_t(4*offset[a])));}
        }
        glBindVertexArray(0);return parts;
    }
    void start(int action){motion=action;time=0;}
    const Clip& clip()const{return items.at(current).clips[motion];}
    void sample(){
        const auto& c=clip();float frame=time*24.f;
        unsigned first=std::min(unsigned(frame),c.frames-1);
        unsigned next=motion==0?(first+1)%c.frames:std::min(first+1,c.frames-1);
        float weight=std::clamp(frame-first,0.f,1.f);
        const auto* from=c.poses.data()+first*joints.size();
        const auto* to=c.poses.data()+next*joints.size();
        if(weight==0 || first==next){std::copy_n(from,joints.size(),joints.begin());return;}
        sampleBetween(parents,from,to,weight,joints.data());
    }
public:
    static void sampleBetween(const std::vector<int>& parent,const XrMatrix4x4f* from,const XrMatrix4x4f* to,
                              float weight,XrMatrix4x4f* out){
        using namespace CleanVR;
        // BF2 interpolates each local animation channel before composing the skeleton.
        for(size_t i=0;i<parent.size();i++){
            Mat a=TrackedHands::native(from[i]),b=TrackedHands::native(to[i]);
            if(!Rigid(a)||!Rigid(b)){out[i]=weight<.5f?from[i]:to[i];continue;}
            const int p=parent[i];
            if(p<0){out[i]=TrackedHands::render(BlendRigidPose(a,b,weight));continue;}
            a=Mul(a,Inverse(TrackedHands::native(from[p])));
            b=Mul(b,Inverse(TrackedHands::native(to[p])));
            out[i]=TrackedHands::render(Mul(BlendRigidPose(a,b,weight),TrackedHands::native(out[p])));
        }
    }
    void load(const std::string& file,const Scene& textures){
        std::ifstream in(file,std::ios::binary);char magic[4];read(in,magic,4);
        if(std::memcmp(magic,"BFH1",4)||Scene::take<uint32_t>(in)!=1)throw std::runtime_error("First-person format");
        materials.resize(count(in,512));for(auto& m:materials){m.texture=count(in,unsigned(textures.textures.size()-1));m.mode=count(in,2);}
        joints.resize(count(in,128));rootJoint=count(in,unsigned(joints.size()-1));cameraJoint=count(in,unsigned(joints.size()-1));unsigned total=count(in,128);
        if(materials.empty()||joints.empty()||!total)throw std::runtime_error("Missing hand assets");
        obf2::FileSystem source;std::string problem;
        if(!source.mountArchive(std::filesystem::path(file).parent_path()/"Objects_server.zip","Objects",&problem))
            throw std::runtime_error(problem);
        auto raw=source.read("Objects/soldiers/Common/Animations/1p_setup.ske");
        auto skeleton=raw?obf2::mesh::loadSkeleton(*raw,&problem):std::nullopt;
        if(!skeleton || skeleton->bones.size()!=joints.size() || skeleton->find("Camerabone")!=int(cameraJoint)
           || skeleton->find("mesh1")!=int(rootJoint))throw std::runtime_error("First-person skeleton does not match the held assets");
        parents.clear();
        for(const auto& bone:skeleton->bones){
            if(bone.parent < -1 || bone.parent>=int(parents.size()))throw std::runtime_error("Invalid first-person bone hierarchy");
            parents.push_back(bone.parent);
        }
        for(auto& arm:arms)arm=mesh(in);
        for(unsigned i=0;i<total;i++){
            unsigned id=count(in,1000);auto [it,added]=items.try_emplace(id);
            if(!added)throw std::runtime_error("Duplicate held item");
            auto& item=it->second;item.parts=mesh(in);
            for(auto& c:item.clips){c.frames=count(in,2048);c.poses.resize(c.frames*joints.size());read(in,c.poses.data(),c.poses.size()*sizeof(XrMatrix4x4f));}
            if(!item.clips[0].frames||joints.size()!=70)throw std::runtime_error("Missing BF2 hand rig or ready pose");
            unsigned lastUsedJoint=rootJoint;
            for(const auto& part:item.parts)
                for(const auto& bind:part.rig)lastUsedJoint=std::max(lastUsedJoint,bind.joint);
            item.tracking.bind(item.clips[0].poses.data(),lastUsedJoint);
        }
        if(in.peek()!=EOF)throw std::runtime_error("Unexpected trailing pose data");
        const char* vs=R"(#version 300 es
layout(location=0)in vec3 position;layout(location=1)in vec3 normalIn;layout(location=2)in vec2 texIn;layout(location=3)in vec3 binding;
uniform mat4 mvp,model,bones[26];out vec2 uv;out vec3 normal;
void main(){mat4 skin=bones[int(binding.x)]*binding.z+bones[int(binding.y)]*(1.-binding.z);
gl_Position=mvp*skin*vec4(position,1.);normal=mat3(model)*mat3(skin)*normalIn;uv=texIn;})";
        const char* fs=R"(#version 300 es
precision highp float;in vec2 uv;in vec3 normal;uniform sampler2D image;uniform int mode;out vec4 color;
void main(){vec4 c=texture(image,uv);if(mode==2&&c.a<=0.)discard;
float light=.72+.28*max(dot(normalize(normal),normalize(vec3(-.4,.8,.25))),0.);color=vec4(c.rgb*light,mode==1?c.a:1.);})";
        GLuint v=sceneShader(GL_VERTEX_SHADER,vs),f=sceneShader(GL_FRAGMENT_SHADER,fs);
        program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);
        GLint linked;glGetProgramiv(program,GL_LINK_STATUS,&linked);if(!linked)throw std::runtime_error("Held item shader link");
        vpLoc=glGetUniformLocation(program,"mvp");modelLoc=glGetUniformLocation(program,"model");paletteLoc=glGetUniformLocation(program,"bones[0]");modeLoc=glGetUniformLocation(program,"mode");
    }
    // Original cameras face +Z. Convert the view basis to GLES for reference renders.
    XrMatrix4x4f referenceView()const{
        XrMatrix4x4f camera=items.at(current).clips[0].poses.at(cameraJoint),view;
        for(int r=0;r<3;r++)camera.m[8+r]=-camera.m[8+r];
        XrMatrix4x4f_InvertRigidBody(&view,&camera);return view;
    }
    obf2::Mat4 itemWorld(const XrPosef& grip)const{
        XrMatrix4x4f hand,item;
        XrVector3f one{1,1,1};
        XrMatrix4x4f_CreateTranslationRotationScale(&hand,&grip.position,&grip.orientation,&one);
        XrMatrix4x4f_Multiply(&item,&hand,&joints.at(rootJoint));
        obf2::Mat4 world;std::copy_n(item.m,16,world.m);return world;
    }
    XrVector3f muzzleOffset(const WeaponDefinition& item)const{
        const auto& m=trackedPose&&current==item.model?joints.at(rootJoint):items.at(item.model).clips[0].poses.at(rootJoint);
        XrVector3f local{item.muzzle.x,item.muzzle.y,item.muzzle.z},out;
        XrMatrix4x4f_TransformVector3f(&out,&m,&local);return out;
    }
    bool hasReload(int id)const{return items.at(id).clips[3].frames!=0;}
    XrVector3f forward(const WeaponDefinition& item)const{
        if(!trackedPose||current!=item.model)return {0,0,-1};
        const auto& m=joints[rootJoint];return {m.m[8],m.m[9],m.m[10]};
    }
    XrPosef rigWorldAt(const XrPosef& referenceCamera)const{
        const auto camera=CleanVR::Level(TrackedHands::native(joints.at(cameraJoint)));
        return openXrPose(CleanVR::Mul(CleanVR::Inverse(camera),CleanVR::Level(bf2Pose(referenceCamera))));
    }
    bool track(const XrPosef& head,const XrPosef& right,const XrPosef& aim,const XrPosef* left,float squeeze,const WeaponState& weapon,bool armed,
               const VrPreferences& prefs={},std::int64_t displayTime=0,QuestManualReload* manual=nullptr,const XrPosef* leftAim=nullptr,
               const XrPosef* rigWorld=nullptr){
        if(current!=weapon.definition.model)return false;
        if(trackedPose)sample();
        auto& tracking=items.at(current).tracking;
        if(wasArmed!=armed){tracking.reset();wasArmed=armed;}
        trackedPose=tracking.apply(joints,head,right,aim,left,squeeze,weapon.definition,armed,weapon.reloadRemaining>0,prefs,displayTime,manual,leftAim,rigWorld);
        return trackedPose;
    }
    XrVector3f jointPosition(unsigned joint)const{
        const auto& m=joints.at(joint);return {m.m[12],m.m[13],m.m[14]};
    }
    bool supporting()const{return current>=0&&items.at(current).tracking.supporting;}
    void resetTracking(){if(current>=0)items.at(current).tracking.reset();}
    void reset(){resetTracking();current=-1;trackedPose=false;}
    void update(float dt,const WeaponState& weapon,WeaponFrame event){
        int id=weapon.definition.model;const auto& clips=items.at(id).clips;
        trackedPose=false;bool changed=current!=id;
        if(changed){reset();current=id;previousAmmo=weapon.ammo;start(clips[1].frames?1:0);}
        int next=-1;
        if(event.shot)next=2;
        else if(event.reloadStarted)next=3;
        else if(weapon.reloadRemaining>0&&weapon.ammo>previousAmmo)next=(weapon.ammo+weapon.definition.reloadAmount>=weapon.definition.capacity)?5:4;
        if(next>=0&&clips[next].frames)start(next);
        else if(!changed){
            time+=std::max(0.f,dt);
            if(time>=clip().frames/24.f){if(motion==0)time=std::fmod(time,clip().frames/24.f);else start(0);}
        }
        previousAmmo=weapon.ammo;sample();
    }
    void draw(const XrMatrix4x4f& vp,const XrPosef& tracked,unsigned kit,const Scene& textures,bool showArms=true,bool showItem=true)const{
        if(current<0)return;
        XrVector3f one{1,1,1};XrMatrix4x4f model,mvp;
        XrMatrix4x4f_CreateTranslationRotationScale(&model,&tracked.position,&tracked.orientation,&one);XrMatrix4x4f_Multiply(&mvp,&vp,&model);
        glUseProgram(program);glActiveTexture(GL_TEXTURE0);glBindSampler(0,0);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
        glUniformMatrix4fv(vpLoc,1,GL_FALSE,mvp.m);glUniformMatrix4fv(modelLoc,1,GL_FALSE,model.m);
        auto pass=[&](const std::vector<Part>& parts,bool transparent){
            for(const auto& p:parts){
                const auto& m=materials.at(p.material);if((m.mode==1)!=transparent)continue;
                std::array<XrMatrix4x4f,26> palette;
                for(size_t i=0;i<p.rig.size();i++)XrMatrix4x4f_Multiply(&palette[i],&joints[p.rig[i].joint],&p.rig[i].inverseBind);
                glUniformMatrix4fv(paletteLoc,GLsizei(p.rig.size()),GL_FALSE,palette[0].m);
                glUniform1i(modeLoc,m.mode);glBindTexture(GL_TEXTURE_2D,textures.textures.at(m.texture));
                glBindVertexArray(p.vao);glDrawElements(GL_TRIANGLES,p.indices,GL_UNSIGNED_INT,nullptr);
            }
        };
        const auto& body=arms[kit==2||kit==3||kit==6];const auto& item=items.at(current).parts;
        glDisable(GL_BLEND);glDepthMask(GL_TRUE);if(showArms)pass(body,false);if(showItem)pass(item,false);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
        if(showItem)pass(item,true);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glBindVertexArray(0);
    }
    void destroy(){
        auto release=[](std::vector<Part>& m){for(auto& p:m){glDeleteVertexArrays(1,&p.vao);glDeleteBuffers(1,&p.vbo);glDeleteBuffers(1,&p.ibo);}m.clear();};
        for(auto& m:arms)release(m);for(auto& [id,item]:items)release(item.parts);
        reset();items.clear();if(program)glDeleteProgram(program);program=0;
    }
};
