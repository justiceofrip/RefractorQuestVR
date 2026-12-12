#pragma once
#include "game_voices.h"

static void checkPlayerFootsteps(const std::filesystem::path& data,const LevelChoice& map,const std::string& path,bool stanceTest=false){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Cannot load original scene for footstep check");
    Bf2World world;world.load(data.string(),origin,{},map);
    world.beginRound();
    std::string reason;
    for(const auto& flag:world.round().flags())
        if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason))break;
    require(!world.awaitingSpawn(),"Could not deploy local soldier");
    std::ofstream log(path);require(bool(log),"Cannot write footstep trace");
    log<<std::setprecision(9);
    std::ofstream pcm(path+".f32",std::ios::binary);
    GameVoices voices;
    size_t events=0,loudFrames=0;
    std::array<unsigned,4> slotCounts{};
    for(int tick=0;tick<580;++tick){
        if(tick==290)world.equipment().equip(3);
        if(tick==380)world.equipment().stow();
        if(tick==420)world.equipment().equip(2);
        const float forward=tick<30||tick>=550?0.f:tick<115?.5f:1.f;
        const bool sprint=tick>=160&&tick<215;
        const float yaw=float(tick/140)*1.5707963f;
        const bool prone=stanceTest && ((tick>=66&&tick<114)||(tick>=326&&tick<370)||(tick>=500&&tick<535));
        const bool crouch=stanceTest && ((tick>=35&&tick<66)||(tick>=290&&tick<326)||(tick>=452&&tick<500));
        const float trackedEyeDelta=prone?-1.55f:(crouch?-.55f:0.f);
        world.advance(1.f/30,forward,0,-yaw,tick==270,sprint,trackedEyeDelta);
        const auto velocity=world.audioListenerVelocity().value();
        const auto surface=world.localFootstepSurface();
        const auto [ground,sprinting]=world.localGaitFlagsForChecks();
        log<<"T "<<tick<<" "<<world.equipment().weapon().definition.name<<" "<<world.equipment().armed()
           <<" "<<velocity.x<<" "<<velocity.y<<" "<<velocity.z<<" "<<ground<<" "<<sprinting<<" "
           <<(surface?surface->material:-1)<<" "<<(prone?2:(crouch?1:0))<<"\n";
        for(const auto& cue:world.takePlayerFootsteps()){
            require(cue.clip && cue.clip->channels==1,"Lost original mono footstep");
            log<<"E "<<tick<<" "<<cue.material<<" "<<cue.slot<<" "<<cue.clip->assetPath<<" "
               <<cue.volume<<" "<<cue.pitch<<" "<<cue.clip->volume<<" "<<cue.clip->pitch<<"\n";
            voices.play(*cue.clip,GameVoices::Group::World,cue.volume,0,0,0,cue.pitch);
            ++events;
            ++slotCounts.at(cue.slot);
        }
        require(world.takePlayerFootsteps().empty(),"Footstep repeated across consumers");
        std::array<float,3200> stereo{};
        voices.mix(stereo,48000);
        pcm.write(reinterpret_cast<const char*>(stereo.data()),sizeof(stereo));
        loudFrames+=std::count_if(stereo.begin(),stereo.end(),[](float x){return std::abs(x)>.001f;});
    }
    require(events>=8 && loudFrames>2400,"Failed to hear original footsteps along normal deployed route");
    if(stanceTest){
        require(slotCounts[1]>=3 && slotCounts[2]>=3,"Missing tracked crouch or prone footfalls");
        std::cout<<slotCounts[1]<<" crouched and "<<slotCounts[2]<<" prone footfalls\n";
    }
    world.reset();
    require(world.takePlayerFootsteps().empty(),"Re-deploy retained queued footsteps");
    std::cout<<events<<" audible events, "<<loudFrames<<" non-silent stereo samples\n";
}

static void checkPlayerSwim(const std::filesystem::path& data,const LevelChoice& map,const std::string& path){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Cannot load original scene for swimming check");
    Bf2World world;world.load(data.string(),origin,{},map);world.beginRound();
    std::string reason;
    require(world.deploy({2,5,601},reason),"Could not deploy at the original US beach on Oman");
    std::ofstream log(path), pcm(path+".f32",std::ios::binary);
    require(log && pcm,"Could not open swimming audio trace");
    log<<std::setprecision(9);
    GameVoices voices;std::array<unsigned,3> count{};int inWater=0;
    for(int tick=0;tick<3000 && inWater<460;++tick){
        // Walk around the original stone fence at the US beach before going south into the surf.
        const float yaw=tick>=95 && tick<545?1.57079633f:3.14159265f;
        if(tick==1000)world.equipment().stow();
        float forward=1,strafe=0;
        if(inWater>=80 && inWater<170)forward=0;
        else if(inWater>=305 && inWater<365)forward=-1;
        else if(inWater>=365){forward=0;strafe=1;}
        const bool fast=inWater>=170&&inWater<255;
        world.advance(1.f/30,forward,strafe,-yaw,inWater==0 && tick%55==35,fast);
        obf2::Vec3f pos,velocity;std::string soldier;
        const bool swimming=world.swimmingMotionForChecks(pos,velocity,soldier);
        if(!swimming){world.takePlayerFootsteps();continue;}
        const bool sprint=world.localGaitFlagsForChecks().second;
        log<<"T "<<inWater<<" "<<soldier<<" "<<velocity.x<<" "<<velocity.y<<" "<<velocity.z<<" "
           <<pos.x<<" "<<pos.y<<" "<<pos.z<<" "<<yaw<<" "<<sprint<<"\n";
        for(const auto& cue:world.takePlayerFootsteps()){
            require(cue.slot>=6 && cue.slot<=8 && cue.clip,"Water raised a non-swimming cue");
            log<<"E "<<inWater<<" "<<cue.slot<<" "<<cue.position.x<<" "<<cue.position.y<<" "<<cue.position.z
               <<" "<<cue.clip->assetPath<<" "<<cue.clip->volume<<" "<<cue.clip->pitch<<" "<<cue.volume<<" "<<cue.pitch<<"\n";
            ++count[cue.slot-6];
            // A fixed 1.6 m ear pose measures the alternating hand offsets in the stereo mix.
            const auto delta=cue.position-(pos+obf2::Vec3f{0,1.6f,0});
            const float distance=obf2::length(delta);
            const float pan=obf2::dot(delta,{std::cos(yaw),0,-std::sin(yaw)})/distance;
            voices.play(*cue.clip,GameVoices::Group::World,cue.volume*cue.clip->gainAt(distance),pan,
                        world.soundPropagation().delayTicks(*cue.clip,distance),0,cue.pitch);
        }
        std::vector<float> stereo(3200);voices.mix(stereo,48000);
        pcm.write(reinterpret_cast<const char*>(stereo.data()),std::streamsize(stereo.size()*sizeof(float)));
        ++inWater;
    }
    for(unsigned i=0;i<count.size();++i)std::cout<<"Water slot "<<i+6<<"="<<count[i]<<"\n";
    require(inWater==460 && count[0] && count[1] && count[2],"Missing an original movement sound after walking into the sea");
}
