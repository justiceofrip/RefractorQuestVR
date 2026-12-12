#include "player_footsteps.h"
#include "obf2/core/path.h"
#include "obf2/conscript/interpreter.h"
#include "obf2/game/object_template.h"
#include "obf2/mesh/animation.h"
#include <cmath>

unsigned PlayerFootsteps::draw(){
    random=random*214013u+2531011u;
    return (random>>16)&32767u;
}

void PlayerFootsteps::loadRecordings(obf2::FileSystem& files,const obf2::game::Registry& templates,
                                     const VehicleSoundTweaks& tweaks,const SoldierDamageMaterials& materials){
    reset();
    crouchStrideScale=1.7f;proneStrideScale=3.f;
    obf2::con::Interpreter settings(files,[&](const obf2::con::Command& command){
        if(command.lowerPath!="vars.set")return;
        const auto value=command.argFloat(1);
        if(!value)return;
        if(command.argStr(0)=="anim-soldier-1p-speed-crouch")crouchStrideScale=*value;
        else if(command.argStr(0)=="anim-soldier-1p-speed-prone")proneStrideScale=*value;
    });
    settings.runFile("objects/soldiers/common/common.con");
    recordings.clear();
    surfaces.clear();
    gaits.clear();
    soldierGaits.clear();
    swimmer.clear();
    for(const auto& [material,names]:materials.footstepSounds()){
        for(unsigned slot=0;slot<names.size();++slot){
            const auto& name=names[slot];
            if(name.empty())continue;
            auto [it,added]=recordings.try_emplace(name);
            auto& recording=it->second;
            if(added){
                const auto* sound=templates.find(name);
                if(!sound)throw std::runtime_error("Missing stock footstep sound "+name);
                recording.bank=loadVoiceBank(files,*sound,tweaks.forSound(name));
                recording.volume=FootstepEnvelope::load(std::string(sound->text("volumeEnvelope")),random);
                recording.pitch=FootstepEnvelope::load(std::string(sound->text("pitchEnvelope")),random);
            }
            surfaces[material][slot]=&recording;
        }
    }
}

void PlayerFootsteps::addItem(obf2::FileSystem& files,const obf2::game::ObjectTemplate& item){
    const auto id=obf2::normalizeAssetPath(item.name);
    loadGait(files,id,std::string(item.text("animationSystem1P")),gaits);
}

void PlayerFootsteps::loadGait(obf2::FileSystem& files,const std::string& id,const std::string& script,
                              std::map<std::string,Gait>& destination){
    if(script.empty() || destination.contains(id))return;
    std::string error;
    auto graph=obf2::anim::System::load(files,script,&error);
    if(!graph)throw std::runtime_error("Cannot read original movement graph "+script+": "+error);
    auto& gait=destination[id];
    gait.graph=std::move(*graph);
    std::map<std::string,float> clipLengths;
    for(const auto& [name,bundle]:gait.graph.bundles()){
        if(!bundle.looping)continue;
        float duration=0;
        for(const auto& path:bundle.animations){
            const auto key=obf2::normalizeAssetPath(path);
            const auto& animation=gait.graph.animations().at(key);
            auto [it,added]=clipLengths.try_emplace(key,animation.length);
            if(added && it->second<=0){
                auto bytes=files.read(path);
                auto clip=bytes?obf2::mesh::loadBoneAnimation(*bytes):std::nullopt;
                if(!clip)throw std::runtime_error("Missing original locomotion clip "+path);
                it->second=clip->duration();
            }
            duration=std::max(duration,it->second);
        }
        if(duration>0)gait.durations.emplace(name,duration);
    }
}

void PlayerFootsteps::addSoldier(obf2::FileSystem& files,const obf2::game::ObjectTemplate& soldier,
                                const VehicleSoundTweaks& tweaks){
    const auto id=obf2::normalizeAssetPath(soldier.name);
    if(swimmer.contains(id))return;
    auto roles=readSoldierSoundRoles(files,soldier);
    auto& banks=swimmer[id];
    const std::array<std::string,3> suffix={"_Swim","_Swim_Sprint","_Swim_Still"};
    for(unsigned i=0;i<banks.size();++i){
        const auto name="S_"+soldier.name+suffix[i];
        const auto* sound=roles.find(name);
        if(!sound)continue;
        banks[i].bank=loadVoiceBank(files,*sound,tweaks.forSound(name));
        banks[i].volume=FootstepEnvelope::load(std::string(sound->text("volumeEnvelope")),random);
        banks[i].pitch=FootstepEnvelope::load(std::string(sound->text("pitchEnvelope")),random);
    }
    loadGait(files,id,std::string(soldier.text("animationSystem3P")),soldierGaits);
    addItem(files,soldier);
    auto gait=gaits.find(id);
    if(gait==gaits.end())return;
    // The soldier swimming graph authors bare bundle lengths without any BAF clips.
    std::string current;
    obf2::con::Interpreter lengths(files,[&](const obf2::con::Command& command){
        if(command.lowerPath=="animationsystem.createbundle")
            current=obf2::normalizeAssetPath(command.argStr(0));
        else if(command.lowerPath=="animationbundle.length"){
            auto duration=command.argFloat(0);
            if(duration && *duration>0 && gait->second.graph.bundles().contains(current))
                gait->second.durations[current]=*duration;
        }
    });
    lengths.runFile(std::string(soldier.text("animationSystem1P")));
}
void PlayerFootsteps::reset(){
    local={};
}

std::optional<PlayerFootstepCue> PlayerFootsteps::tick(std::string_view item,obf2::Vec3f position,
    obf2::Vec3f velocity,float yaw,unsigned pose,bool sprint,bool grounded,int material,float dt,float runSpeed){
    auto it=gaits.find(obf2::normalizeAssetPath(item));
    return advance(local,it==gaits.end()?nullptr:&it->second,false,item,position,velocity,yaw,pose,sprint,grounded,
                   material,dt,runSpeed);
}

std::optional<PlayerFootstepCue> PlayerFootsteps::tickBot(Clock& clock,std::string_view soldier,
    obf2::Vec3f position,obf2::Vec3f velocity,float yaw,unsigned pose,bool grounded,int material,float dt,float runSpeed){
    auto it=soldierGaits.find(obf2::normalizeAssetPath(soldier));
    return advance(clock,it==soldierGaits.end()?nullptr:&it->second,true,soldier,position,velocity,yaw,pose,false,
                   grounded,material,dt,runSpeed);
}

std::optional<PlayerFootstepCue> PlayerFootsteps::advance(Clock& clock,const Gait* gait,bool thirdPerson,
    std::string_view item,obf2::Vec3f position,obf2::Vec3f velocity,float yaw,unsigned pose,bool sprint,
    bool grounded,int material,float dt,float runSpeed){
    if(pose>3){
        clock={};
        return std::nullopt;
    }
    const auto* graph=gait?&gait->graph:nullptr;
    auto& clocks=clock.loops;
    auto& state=clock.state;
    if(clock.previous!=graph){clocks.clear();clock.previous=graph;}
    float cycle=0,phase=0;
    if(gait){
        obf2::anim::State motion;
        motion.pose=static_cast<obf2::anim::Pose>(pose);
        const float horizontalSpeed=std::hypot(velocity.x,velocity.z);
        // In the unzoomed first-person camera, both stance graphs cap their scaled speed at a run.
        motion.speed=horizontalSpeed;
        if(!thirdPerson && (pose==1 || pose==2)){
            const float scale=pose==1?crouchStrideScale:proneStrideScale;
            motion.speed=std::clamp(horizontalSpeed*scale,0.f,runSpeed);
        }
        const float c=std::cos(yaw),s=std::sin(yaw);
        if(horizontalSpeed>0){
            motion.direction[0]=(velocity.x*c-velocity.z*s)/horizontalSpeed;
            motion.direction[2]=(velocity.x*s+velocity.z*c)/horizontalSpeed;
        }
        for(auto& active:clocks)active.requested=false;
        for(const auto* bundle:gait->graph.select(motion)){
            if(!gait->durations.contains(obf2::normalizeAssetPath(bundle->name)))continue;
            auto active=std::find_if(clocks.begin(),clocks.end(),[&](const auto& loop){return loop.bundle==bundle;});
            if(active==clocks.end()){
                clocks.push_back({bundle});
                active=std::prev(clocks.end());
            }
            const auto* holder=gait->graph.holderForBundle(bundle->name);
            active->rate=holder && holder->extra!=0?motion.speed/holder->extra:1.f;
            active->requested=true;
        }
        // The PC clock getter reads the last looping player still in its active list.
        // A fading run keeps its time and rate even if its trigger missed this tick.
        for(auto active=clocks.begin();active!=clocks.end();){
            auto& loop=*active;
            const auto& bundle=*loop.bundle;
            const float duration=gait->durations.at(obf2::normalizeAssetPath(bundle.name));
            loop.time=std::fma(loop.rate,dt,loop.time);
            if(loop.time>duration)loop.time-=duration;
            if(loop.requested){
                loop.fade=bundle.fadeInTime>0?std::min(1.f,loop.fade+dt/bundle.fadeInTime):1.f;
            }else{
                if(bundle.fadeOutTime>0)loop.fade-=dt/bundle.fadeOutTime;
                if(bundle.fadeOutTime<=0 || loop.fade<=0){
                    active=clocks.erase(active);
                    continue;
                }
            }
            cycle=duration*loop.rate;
            phase=loop.time*loop.rate;
            ++active;
        }
    }
    if(!grounded && pose!=3)return std::nullopt;
    const bool previousHalf=state.firstHalf;
    const int slot=state.advance(pose,sprint,obf2::length(velocity),cycle,phase);
    if(slot<0)return std::nullopt;
    Recording* source=nullptr;
    if(pose==3){
        auto water=swimmer.find(obf2::normalizeAssetPath(item));
        if(water!=swimmer.end())source=&water->second[slot-6];
    }else{
        auto surface=surfaces.find(material);
        if(surface!=surfaces.end())source=surface->second[slot];
    }
    if(!source || source->bank.clips.empty())return std::nullopt;
    auto& bank=source->bank;
    unsigned variant=draw();
    int index=0;
    if(bank.clips.size()>1){
        auto [last,inserted]=clock.lastClip.try_emplace(&bank,-1);
        do{index=int(draw()%bank.clips.size());}while(index==last->second);
        last->second=index;
    }
    const float c=std::cos(yaw),s=std::sin(yaw);
    auto offset=pose==3 ? obf2::Vec3f{previousHalf?-.05f:.05f,0,.4f} : bank.offset;
    position=position+obf2::Vec3f{offset.x*c+offset.z*s,offset.y,offset.z*c-offset.x*s};
    return PlayerFootstepCue{&bank.clips[index],position,source->volume.sample(variant>>8),
                             source->pitch.sample(variant),material,slot};
}
