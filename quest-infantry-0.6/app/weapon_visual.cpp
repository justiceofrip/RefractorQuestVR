#include "weapon_visual.h"
#include "map_visual.h"
#include "particle_template_read.h"
#include "obf2/session/remote_world.h"
#include <algorithm>
#include <stdexcept>
#include <cstdio>
#include <filesystem>
#include "obf2/core/path.h"
#include "obf2/game/object_mesh.h"
#include "obf2/texture/dds.h"

namespace {
GLuint makeProgram(const char* vs,const char* fs){
    auto compile=[](GLenum type,const char* source){
        auto shader=glCreateShader(type);
        glShaderSource(shader,1,&source,nullptr);glCompileShader(shader);
        GLint ok;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok){char info[1024]{};glGetShaderInfoLog(shader,sizeof(info),nullptr,info);glDeleteShader(shader);throw std::runtime_error(info);}
        return shader;
    };
    GLuint v=compile(GL_VERTEX_SHADER,vs),f=compile(GL_FRAGMENT_SHADER,fs),program=glCreateProgram();
    glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);
    GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok){glDeleteProgram(program);throw std::runtime_error("Weapon visual link");}
    return program;
}
}
void WeaponVisual::initialize(const std::string& dataDirectory){
    const char* vs="#version 300 es\nlayout(location=0)in vec3 p;layout(location=1)in vec3 c;uniform mat4 matrix;out vec3 color;void main(){gl_Position=matrix*vec4(p,1);color=c;}";
    const char* fs="#version 300 es\nprecision highp float;in vec3 color;out vec4 o;void main(){o=vec4(color,1);}";
    program=makeProgram(vs,fs);matrix=glGetUniformLocation(program,"matrix");
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)12);glBindVertexArray(0);
    vertices.reserve(2048);
    loadEffectMeshes(dataDirectory);
}
GLuint WeaponVisual::loadEffectTexture(obf2::FileSystem& files,const std::string& key,bool sprite){
    using namespace obf2;
    GLuint& texture=effectTextures[key];
    if(!texture){
        auto bytes=files.read(key);
        if(!bytes)throw std::runtime_error("Missing combat effect texture: "+key);
        std::string error;auto image=texture::loadDds(*bytes,&error);
        if(!image)throw std::runtime_error(error);
        glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
        for(size_t level=0;level<image->mips.size();++level){
            auto pixels=texture::decodeRgba8(*image,level);auto& mip=image->mips[level];
            if(pixels.size()!=size_t(mip.width)*mip.height*4)throw std::runtime_error("Invalid combat effect mip: "+key);
            glTexImage2D(GL_TEXTURE_2D,int(level),sprite?GL_RGBA8:GL_SRGB8_ALPHA8,mip.width,mip.height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        }
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,int(image->mips.size()-1));
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        if(sprite){
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
    }
    return texture;
}
void WeaponVisual::loadEffectMeshes(const std::string& directory){
    using namespace obf2;
    FileSystem files;
    std::string error;
    if(!files.mountArchive(std::filesystem::path(directory)/"CombatGraphics.zip","objects",&error))
        throw std::runtime_error(error);
    const auto paths=files.list("objects/effects/weapons/");
    for(const auto& path:paths){
        if(!path.ends_with(".bundledmesh"))continue;
        auto source=game::loadMesh(files,path,0,0,false);
        if(!source || source->indices.empty())throw std::runtime_error("Empty combat effect geometry: "+path);
        auto& mesh=effectMeshes[std::filesystem::path(path).stem().string()];
        glGenVertexArrays(1,&mesh.vao);glBindVertexArray(mesh.vao);
        glGenBuffers(1,&mesh.vbo);glBindBuffer(GL_ARRAY_BUFFER,mesh.vbo);
        glBufferData(GL_ARRAY_BUFFER,source->vertices.size()*sizeof(mesh::Vertex),source->vertices.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(mesh::Vertex),(void*)offsetof(mesh::Vertex,position));
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(mesh::Vertex),(void*)offsetof(mesh::Vertex,uv));
        glGenBuffers(1,&mesh.ibo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,mesh.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,source->indices.size()*sizeof(uint32_t),source->indices.data(),GL_STATIC_DRAW);
        for(const auto& range:source->ranges){
            if(!range.indexCount)continue;
            if(range.maps.empty())throw std::runtime_error("Missing combat effect material: "+path);
            const auto key=normalizeAssetPath(range.maps.front());
            auto texture=loadEffectTexture(files,key,false);
            mesh.ranges.push_back({texture,range.indexStart,range.indexCount});
        }
    }
    for(const auto& path:files.list("objects/effects/textures/"))
        if(path.ends_with(".dds"))loadEffectTexture(files,path,true);
    const auto registry=session::buildRegistry(files);
    for(const auto* bundle:registry.all()){
        if(bundle->className!="EffectBundle")continue;
        auto& layers=counterTemplates[normalizeAssetPath(bundle->name)];
        for(const auto& child:bundle->children){
            const auto* emitter=registry.find(child.name);
            if(!emitter)continue;
            const auto r=child.rotation,p=child.position;
            const auto mount=translation({p.x,p.y,p.z})*rotationYawPitchRoll(r.x,r.y,r.z);
            auto layer=questmap::readSpriteLayer(*emitter,mount);
            if(!layer||(!layer->visibleFirst&&!layer->visibleThird))continue;
            auto texture=effectTextures.find(layer->texture);
            if(texture==effectTextures.end())throw std::runtime_error("Missing countermeasure sprite "+layer->texture);
            layer->particle.texture=int(texture->second);
            layers.push_back(std::move(*layer));
        }
    }
    spriteRenderer.initialize({}, {}, {});
    if(effectMeshes.empty())throw std::runtime_error("Combat graphics archive contains no tracer models");
    glBindVertexArray(0);
    tracerProgram=makeProgram(R"(#version 300 es
layout(location=0) in vec3 p;layout(location=1) in vec2 uv;
uniform mat4 matrix;uniform vec3 origin,forward;out vec2 tex;
void main(){
 vec3 right=normalize(cross(forward,abs(forward.y)<.99?vec3(0,1,0):vec3(1,0,0)));
 vec3 up=cross(right,forward);
 gl_Position=matrix*vec4(origin+right*p.x+up*p.y+forward*p.z,1);tex=uv;
})",R"(#version 300 es
precision highp float;in vec2 tex;uniform sampler2D atlas;out vec4 colour;
void main(){colour=texture(atlas,tex);}
)");
    tracerMatrix=glGetUniformLocation(tracerProgram,"matrix");
    tracerOrigin=glGetUniformLocation(tracerProgram,"origin");tracerForward=glGetUniformLocation(tracerProgram,"forward");
    flashProgram=makeProgram(R"(#version 300 es
layout(location=0) in vec3 p;layout(location=1) in vec2 uv;
uniform mat4 matrix;out vec2 tex;
void main(){gl_Position=matrix*vec4(p,1);tex=uv;}
)",R"(#version 300 es
precision highp float;in vec2 tex;uniform sampler2D atlas;out vec4 colour;
void main(){colour=texture(atlas,tex);}
)");
    flashMatrix=glGetUniformLocation(flashProgram,"matrix");
}
void WeaponVisual::clearHeldFlash(){
    heldFlashes.clear();
    for(auto& burst:bursts)burst.attached=false;
    std::erase_if(bursts,[](const SpriteBurst& burst){return burst.layer.local;});
}
void WeaponVisual::startHeldSprites(const WeaponDefinition& item,const obf2::Mat4& itemWorld,std::int64_t time,int quality){
    for(const auto& layer:item.firstPersonSprites){
        if(layer.particle.quality>quality)continue;
        auto texture=effectTextures.find(layer.texture);
        if(texture==effectTextures.end())throw std::runtime_error("Missing original sprite texture "+layer.texture);
        auto& burst=bursts.emplace_back();
        burst.layer=layer;burst.layer.particle.texture=int(texture->second);
        burst.frame=itemWorld*layer.attachment;burst.start=time;
    }
}
void WeaponVisual::updateBurst(SpriteBurst& burst,const obf2::Mat4* itemWorld,std::int64_t time,std::minstd_rand& randomState,bool projectileEffect){
    auto random=[&](float a,float b){return std::uniform_real_distribution<float>(std::min(a,b),std::max(a,b))(randomState);};
    const auto& layer=burst.layer;const auto& e=layer.particle;
    // A world-space smoke particle retains the emitter transform observed
    // at its birth. A local glow follows the equipped mesh every frame.
    const auto previousFrame=burst.frame;
    if(!itemWorld)burst.attached=false;
    if(burst.attached)burst.frame=*itemWorld*layer.attachment;
    float elapsed=float(double(time-burst.start)*1e-9);
    float birthTime=layer.delay-layer.prewarm+float(burst.next)/e.frequency;
    while(burst.attached&&birthTime<=elapsed&&((projectileEffect&&layer.duration==0)||birthTime<layer.delay+layer.duration)){
        const float life=e.life+random(0,e.randomLife);
        if(elapsed-birthTime<life){
            auto rot=obf2::rotationYawPitchRoll(random(-layer.directionSpread.y,layer.directionSpread.y),
                random(-layer.directionSpread.x,layer.directionSpread.x),random(-layer.directionSpread.z,layer.directionSpread.z));
            const auto born=burst.start+std::int64_t(std::llround(double(birthTime)*1e9));
            auto frame=burst.frame;
            if(projectileEffect&&!layer.local&&burst.lastUpdate>=0&&time>burst.lastUpdate){
                const float fraction=std::clamp(float(double(born-burst.lastUpdate)/double(time-burst.lastUpdate)),0.f,1.f);
                // Place world-space births along the sampled motion without shearing their local basis.
                for(int k=12;k<15;++k)frame.m[k]=previousFrame.m[k]+fraction*(frame.m[k]-previousFrame.m[k]);
            }
            burst.births.push_back({born,frame,
                life,random(-e.randomSize,e.randomSize),random(0,e.randomRotation)*.01745329252f,
                e.spin+random(0,layer.randomSpin),e.speed+random(-e.randomSpeed,e.randomSpeed),
                {random(-e.radius.x,e.radius.x),random(-e.radius.y,e.radius.y),random(-e.radius.z,e.radius.z)},
                obf2::transformPoint(rot,e.direction),e.randomFrame?std::uniform_int_distribution<int>(0,e.frames-1)(randomState):0});
            if(layer.radial.mode!=questmap::RadialEmitter::Mode::Standard){
                std::array<float,3> values;
                for(size_t i=0;i<values.size();++i){
                    const auto& axis=layer.radial.ranges[i];
                    const bool negative=axis.randomSign&&random(0,1)<.5f;
                    values[i]=axis.sample(axis.uniform?random(0,1):0.f,negative);
                }
                const auto sample=layer.radial.sample(e.radius,e.direction,random(0,1),values);
                auto& particle=burst.births.back();
                particle.offset=sample.offset;
                particle.direction=obf2::transformPoint(rot,sample.direction);
                particle.motion.position=obf2::transformPoint(frame,particle.offset);
                const auto direction=obf2::transformPoint(frame,particle.direction)-obf2::transformPoint(frame,{});
                particle.motion.velocity=direction*particle.speed;
            }
        }
        birthTime=layer.delay-layer.prewarm+float(++burst.next)/e.frequency;
    }
    std::erase_if(burst.births,[&](const SpriteBirth& b){return double(time-b.time)*1e-9>=b.life;});
    if(layer.radial.mode!=questmap::RadialEmitter::Mode::Standard){
        auto factor=[](const auto& c,float age){return std::clamp(((c[0]*age+c[1])*age+c[2])*age+c[3],0.f,1.f);};
        for(auto& birth:burst.births){
            const auto elapsedTicks=(time-birth.time)/10000000;
            while(birth.motion.ticks<elapsedTicks){
                const float age=birth.motion.ticks*.01f/birth.life;
                // Neither stock vehicle radial layer samples wind (windAffectionFactor 0).
                birth.motion.step({},layer.windAffection,e.drag*factor(layer.dragCurve,age),e.gravity*factor(layer.gravityCurve,age));
            }
        }
    }
    burst.lastUpdate=time;
}
void WeaponVisual::updateHeldSprites(const obf2::Mat4* itemWorld,std::int64_t time){
    spriteTime=time;
    for(auto& burst:bursts)updateBurst(burst,itemWorld,time,flashRandom,false);
    std::erase_if(bursts,[&](const SpriteBurst& b){
        return (!b.attached&&b.layer.local)||(b.births.empty()&&(!b.attached||double(time-b.start)*1e-9>=b.layer.delay+b.layer.duration));
    });
}
void WeaponVisual::collectSprites(const std::vector<SpriteBurst>& source,const XrPosef& eye,std::int64_t now,int quality,bool countermeasure){
    const obf2::Vec3f eyePosition{eye.position.x,eye.position.y,eye.position.z};
    auto curve=[](const auto& c,float t){return ((c[0]*t+c[1])*t+c[2])*t+c[3];};
    auto average=[](const auto& c,float t){return ((.25f*c[0]*t+c[1]/3)*t+.5f*c[2])*t+c[3];};
    for(const auto& burst:source){
        const auto& layer=burst.layer;const auto& e=layer.particle;
        if(e.quality>quality)continue;
        for(const auto& birth:burst.births){
            const float age=float(double(now-birth.time)*1e-9),t=age/birth.life;
            if(t<0||t>=1)continue;
            const auto& frame=layer.local?burst.frame:birth.frame;
            obf2::Vec3f p,velocity{};
            if(layer.radial.mode!=questmap::RadialEmitter::Mode::Standard){
                p=birth.motion.position;
                velocity=birth.motion.velocity;
            }else{
                const float drag=.5f*e.drag;
                const float resistance=1+drag*age*average(layer.dragCurve,t);
                const float travel=birth.speed*age*average(e.speedCurve,t)/resistance;
                p=obf2::transformPoint(frame,birth.offset+birth.direction*travel);
                const auto& gravity=layer.gravityCurve;
                const float fall=countermeasure?((gravity[0]*t/20.f+gravity[1]/12.f)*t+gravity[2]/6.f)*t+gravity[3]/2.f:.5f;
                p.y+=e.gravity*age*age*fall;
                if(layer.alignToSpeed){
                    const float speed=(birth.speed*curve(e.speedCurve,t)-travel*drag*curve(layer.dragCurve,t))/resistance;
                    velocity=(obf2::transformPoint(frame,birth.direction)-obf2::transformPoint(frame,{}))*speed;
                    velocity.y+=e.gravity*age*(countermeasure?average(layer.gravityCurve,t):1.f);
                }
            }
            const auto delta=p-eyePosition;
            const float mix=std::clamp(curve(e.colorCurve,t),0.f,1.f);
            const float size=std::max(0.f,std::min(1.f,curve(e.sizeCurve,t))*e.size+birth.sizeOffset);
            const float alpha=std::clamp(curve(e.alphaCurve,t),0.f,1.f);
            if(size<=0||alpha<=0)continue;
            const float anim=age*e.animationSpeed+birth.atlasStart;
            auto frameIndex=[&](int n){return e.playOnce?std::min(n,e.frames-1):n%e.frames;};
            int index=int(anim);
            spriteFrames.push_back({p,e.color1*(1-mix)+e.color2*mix,size,birth.angle+birth.spin*age*average(layer.rotationCurve,t),
                alpha,obf2::dot(delta,delta),frameIndex(index),&e,layer.alphaCull,frameIndex(index+1),
                quality>1&&e.frames>1?anim-index:0.f,true});
            if(countermeasure)spriteFrames.back().light=layer.light;
            if(layer.alignToSpeed)spriteFrames.back().velocity=velocity;
        }
    }
}
unsigned WeaponVisual::drawHeldSprites(const XrMatrix4x4f& vp,const XrPosef& eye,const MapEnvironment& env,int quality){
    spriteFrames.clear();collectSprites(bursts,eye,spriteTime,quality,false);
    return spriteRenderer.renderSprites(spriteFrames,vp,eye,env);
}
void WeaponVisual::clearCountermeasureSprites(){countermeasures.clear();counterTime=0;}
void WeaponVisual::updateCountermeasureSprites(const std::vector<VehicleCountermeasurePose>& live,std::int64_t time,int /*quality*/,
                                              const std::vector<VehicleSpritePose>& exhaust){
    if(time<counterTime)clearCountermeasureSprites();
    counterTime=time;
    std::map<EffectInstance,const VehicleSpritePose*> active;
    const auto add=[&](const std::vector<VehicleSpritePose>& poses,bool engine){
      for(const auto& pose:poses){
        const EffectInstance id{engine,pose.serial};
        if(!std::isfinite(pose.ageSeconds)||pose.ageSeconds<0)continue;
        auto name=obf2::normalizeAssetPath(pose.bundle);
        const auto definitions=counterTemplates.find(name);
        if(definitions==counterTemplates.end()||!active.emplace(id,&pose).second)continue;
        auto [it,created]=countermeasures.try_emplace(id);
        if(created||it->second.bundle!=name){
            auto& effect=it->second;effect.bundle=name;effect.layers.clear();
            auto start=time-std::int64_t(std::llround(double(pose.ageSeconds)*1e9));
            for(const auto& layer:definitions->second){
                auto& burst=effect.layers.emplace_back();burst.layer=layer;burst.start=start;
                burst.frame=pose.renderTransform*layer.attachment;burst.lastUpdate=time;
            }
        }
    }
    };
    add(live,false);add(exhaust,true);
    for(auto& [serial,effect]:countermeasures){
        const auto pose=active.find(serial);
        const obf2::Mat4* transform=pose==active.end()?nullptr:&pose->second->renderTransform;
        for(auto& burst:effect.layers)updateBurst(burst,transform,time,counterRandom,true);
        if(!transform)std::erase_if(effect.layers,[](const SpriteBurst& b){return b.layer.local||b.births.empty();});
    }
    std::erase_if(countermeasures,[&](const auto& entry){return !active.contains(entry.first)&&entry.second.layers.empty();});
}
unsigned WeaponVisual::drawCountermeasureSprites(const XrMatrix4x4f& vp,const XrPosef& eye,const MapEnvironment& env,int quality,MapVisual* map){
    spriteFrames.clear();
    for(const auto& [serial,effect]:countermeasures)collectSprites(effect.layers,eye,counterTime,quality,true);
    return map?map->drawDynamicEffects(spriteFrames,vp,eye,env,quality):spriteRenderer.renderSprites(spriteFrames,vp,eye,env);
}
void WeaponVisual::startHeldFlash(const WeaponDefinition& item,std::int64_t time){
    heldFlashes.clear();
    for(const auto& flash:item.firstPersonFlashes){
        if(!effectMeshes.contains(flash.geometry))throw std::runtime_error("Missing original first-person effect "+flash.geometry);
        float roll=std::uniform_real_distribution<float>(flash.rollMin,flash.rollMax)(flashRandom);
        if(flash.rollSnap>0)roll=std::round(roll/flash.rollSnap)*flash.rollSnap;
        const float size=std::uniform_real_distribution<float>(flash.sizeMin,flash.sizeMax)(flashRandom);
        heldFlashes.push_back({flash.geometry,flash.attachment*
            obf2::rotationYawPitchRoll(0,0,roll)*obf2::scaling(size),time+std::int64_t(flash.lifetime*1e9)});
    }
}
unsigned WeaponVisual::drawHeldFlash(const XrMatrix4x4f& vp,const obf2::Mat4& itemWorld,std::int64_t time)const{
    if(std::none_of(heldFlashes.begin(),heldFlashes.end(),[&](auto& flash){return time<flash.expires;}))return 0;
    obf2::Mat4 projection;std::copy_n(vp.m,16,projection.m);
    unsigned triangles=0;
    glUseProgram(flashProgram);glEnable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glActiveTexture(GL_TEXTURE0);glBindSampler(0,0);
    for(const auto& flash:heldFlashes){
        if(time>=flash.expires)continue;
        const auto matrix=projection*itemWorld*flash.local;glUniformMatrix4fv(flashMatrix,1,GL_FALSE,matrix.m);
        const auto& mesh=effectMeshes.at(flash.mesh);glBindVertexArray(mesh.vao);
        for(const auto& range:mesh.ranges){
            glBindTexture(GL_TEXTURE_2D,range.texture);
            glDrawElements(GL_TRIANGLES,range.count,GL_UNSIGNED_INT,(void*)(size_t(range.first)*sizeof(uint32_t)));
            triangles+=range.count/3;
        }
    }
    glBindVertexArray(0);glDepthMask(GL_TRUE);glDisable(GL_BLEND);return triangles;
}
void WeaponVisual::drawTracers(const XrMatrix4x4f& vp,const std::vector<ShotVisual>& shots){
    if(std::none_of(shots.begin(),shots.end(),[](auto& shot){return shot.tracer!=nullptr;}))return;
    glUseProgram(tracerProgram);glUniformMatrix4fv(tracerMatrix,1,GL_FALSE,vp.m);
    glEnable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glActiveTexture(GL_TEXTURE0);glBindSampler(0,0);
    for(const auto& shot:shots){
        if(!shot.tracer)continue;
        auto model=effectMeshes.find(shot.tracer->mesh);
        if(model==effectMeshes.end())continue;
        obf2::Vec3f delta{shot.to.x-shot.from.x,shot.to.y-shot.from.y,shot.to.z-shot.from.z};
        if(obf2::length(delta)<.0001f)continue;
        auto axis=obf2::normalize(delta);
        glUniform3f(tracerOrigin,shot.to.x,shot.to.y,shot.to.z);glUniform3f(tracerForward,axis.x,axis.y,axis.z);
        glBindVertexArray(model->second.vao);
        for(auto& range:model->second.ranges){
            glBindTexture(GL_TEXTURE_2D,range.texture);
            glDrawElements(GL_TRIANGLES,range.count,GL_UNSIGNED_INT,(void*)(size_t(range.first)*sizeof(uint32_t)));
        }
    }
    glBindVertexArray(0);glDepthMask(GL_TRUE);glDisable(GL_BLEND);
}
void WeaponVisual::line(WorldPoint a,WorldPoint b,WorldPoint color){vertices.push_back({a.x,a.y,a.z,color.x,color.y,color.z});vertices.push_back({b.x,b.y,b.z,color.x,color.y,color.z});}
void WeaponVisual::draw(const XrMatrix4x4f& vp,const XrPosef* left,const WeaponState& weapon,const std::vector<ShotVisual>& shots,const Bf2World& world){
    vertices.clear();
    drawTracers(vp,shots);
    for(const auto& shot:shots){
        if(shot.tracer || world.round().running())continue;
        if(!shot.impact){line(shot.from,shot.to,shot.enemy?WorldPoint{1,.25f,.05f}:WorldPoint{1,.85f,.35f});continue;}
        obf2::Vec3f n{shot.normal.x,shot.normal.y,shot.normal.z};
        auto a=obf2::normalize(obf2::cross(n,std::abs(n.y)<.8f?obf2::Vec3f{0,1,0}:obf2::Vec3f{1,0,0}))*.035f;
        auto b=obf2::cross(n,a);
        const auto p=shot.to;
        for(auto v:{a,b})line({p.x-v.x,p.y-v.y,p.z-v.z},{p.x+v.x,p.y+v.y,p.z+v.z},{1,.3f,.1f});
    }
    for(const auto& e:world.encounter().enemies())if(e.health>0&&e.windup>0){
        auto p=world.toRender(e.feet);line({p.x,p.y+1.9f,p.z},{p.x,p.y+2.15f,p.z},{1,.6f,.1f});
    }
    if(left){
        auto point=[&](float x,float y){XrVector3f p{x,y+.13f,-.13f},out;XrQuaternionf_RotateVector3f(&out,&left->orientation,&p);return WorldPoint{out.x+left->position.x,out.y+left->position.y,out.z+left->position.z};};
        auto panelLine=[&](float x,float y,float xx,float yy,WorldPoint c){line(point(x,y),point(xx,yy),c);};
        static const unsigned char glyphs[36][5]={
            {0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},{0x3e,0x41,0x49,0x49,0x7a},{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},{0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},{0x7f,2,0xc,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},{0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,8,0x14,0x63},{7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43},
            {0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3c,0x4a,0x49,0x49,0x30},{1,0x71,9,5,3},{0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1e}};
        auto text=[&](const char* str,float y,WorldPoint color){float x=-.14f;const float pixel=.0035f;
            for(;*str;str++,x+=6*pixel){int g=*str>='A'&&*str<='Z'?*str-'A':*str>='0'&&*str<='9'?26+*str-'0':-1;if(g<0)continue;
                for(int c=0;c<5;c++)for(int r=0;r<7;r++)if(glyphs[g][c]&(1<<r))panelLine(x+c*pixel,y-r*pixel,x+(c+.8f)*pixel,y-r*pixel,color);}};
        const auto& encounter=world.encounter();char message[48];
        switch(encounter.phase()){
            case EncounterPhase::Practice:text("Y START FIGHT",.16f,{.4f,1,1});break;
            case EncounterPhase::Countdown:std::snprintf(message,sizeof(message),"GET READY %d",int(std::ceil(encounter.timer())));text(message,.16f,{1,.8f,.2f});break;
            case EncounterPhase::Fighting:std::snprintf(message,sizeof(message),"ENEMIES %u",unsigned(encounter.enemies().size())-encounter.kills());text(message,.16f,{1,.8f,.2f});break;
            case EncounterPhase::Intermission:std::snprintf(message,sizeof(message),"NEXT WAVE %d",int(std::ceil(encounter.timer())));text(message,.16f,{.3f,1,.4f});break;
            case EncounterPhase::Secure:text("CAPTURE HOTEL",.16f,{.3f,1,.4f});break;
            case EncounterPhase::Won:text("CLEAR Y AGAIN",.16f,{.3f,1,.4f});break;
            case EncounterPhase::Dead:text("DOWN Y RESPAWN",.16f,{1,.2f,.1f});break;
        }
        std::snprintf(message,sizeof(message),"HEALTH %d",int(encounter.health()));text(message,.115f,encounter.hitFlash()>0?WorldPoint{1,.1f,.1f}:WorldPoint{.4f,1,.5f});
        text("B RELOAD",-.04f,{.5f,.9f,1});text("X PRACTICE",-.08f,{.5f,.9f,1});
        // Simple native VR ammo readout, not a recreation of BF2's HUD layout.
        static const unsigned digits[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
        static const float segments[7][4]={{0,1,1,1},{1,1,1,.5f},{1,.5f,1,0},{1,0,0,0},{0,0,0,.5f},{0,.5f,0,1},{0,.5f,1,.5f}};
        auto digit=[&](int value,float x){value=std::max(0,value);for(int s=0;s<7;++s)if(digits[value%10]&(1u<<s))panelLine(x+segments[s][0]*.026f,segments[s][1]*.05f,x+segments[s][2]*.026f,segments[s][3]*.05f,{.35f,1,1});};
        const int shownAmmo=std::max(0,weapon.ammo),shownMags=std::max(0,weapon.spareMagazines);
        digit(shownAmmo/10,-.073f);digit(shownAmmo,-.038f);panelLine(0,0,.016f,.05f,{.35f,1,1});digit(shownMags,.027f);
        if(weapon.reloadRemaining>0){float progress=1-weapon.reloadRemaining/weapon.definition.reloadSeconds;panelLine(-.073f,-.02f,.053f,-.02f,{.15f,.22f,.22f});panelLine(-.073f,-.02f,-.073f+.126f*progress,-.02f,{1,.6f,.2f});}
    }
    if(vertices.empty())return;
    glUseProgram(program);glUniformMatrix4fv(matrix,1,GL_FALSE,vp.m);glEnable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STREAM_DRAW);glLineWidth(2);glDrawArrays(GL_LINES,0,vertices.size());glLineWidth(1);glDepthMask(GL_TRUE);glBindVertexArray(0);
}
void WeaponVisual::destroy(){
    bursts.clear();spriteRenderer.destroy();clearHeldFlash();glDeleteProgram(flashProgram);flashProgram=0;
    for(auto& [_,m]:effectMeshes){glDeleteBuffers(1,&m.vbo);glDeleteBuffers(1,&m.ibo);glDeleteVertexArrays(1,&m.vao);}
    for(auto& [_,id]:effectTextures)glDeleteTextures(1,&id);
    clearCountermeasureSprites();counterTemplates.clear();effectMeshes.clear();effectTextures.clear();glDeleteProgram(tracerProgram);tracerProgram=0;
    glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);vbo=vao=program=0;
}
