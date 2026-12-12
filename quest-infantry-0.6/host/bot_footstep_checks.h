#pragma once
#include "game_voices.h"

static void checkBotFootsteps(const std::filesystem::path& data,const LevelChoice& map,const std::string& path,bool requireShore){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"No map origin");
    Bf2World world;world.load(data.string(),origin,{},map);world.beginRound();
    std::string reason;
    for(const auto& flag:world.round().flags())
        if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason))break;
    require(!world.awaitingSpawn(),"Could not deploy");
    std::ofstream log(path),pcm(path+".f32",std::ios::binary);
    require(bool(log)&&bool(pcm),"Missing output for bot footstep replay");
    log<<std::setprecision(9);
    GameVoices voices;
    std::map<int,unsigned> counts;
    unsigned loud=0;
    std::set<std::pair<size_t,unsigned>> swimmers;
    bool heardAshore=false;
    for(int frame=0;frame<(requireShore?3600:555);++frame){
        auto head=world.renderedFeet();head.y+=1.6f;
        const auto listener=world.toGame(head);
        log<<"L "<<frame<<" "<<listener.x<<" "<<listener.y<<" "<<listener.z<<"\n";
        world.advanceEncounter(1.f/30.f,head);
        const auto& roster=world.encounter().enemies();
        for(size_t i=0;i<roster.size();++i){
            const auto step=world.botGroundForChecks(i);
            if(!step)continue;
            const auto& a=roster[i];const auto& v=step->velocity;
            if(requireShore && step->swimming)swimmers.emplace(i,a.lifeId);
            log<<"K "<<frame<<" "<<i<<" "<<a.lifeId<<" "<<step->ticks<<" "<<step->soldier<<" "
               <<v.x<<" "<<v.y<<" "<<v.z<<" "<<a.yaw<<" "<<unsigned(a.pose)<<" "<<step->grounded<<" "
               <<step->swimming<<" "<<step->lastSurface.material<<" "<<a.feet.x<<" "<<a.feet.y<<" "<<a.feet.z<<"\n";
        }
        for(const auto& event:world.takeBotFootsteps()){
            const auto& cue=event.sound;
            require(cue.clip && cue.clip->channels==1,"Missing mono bot footstep PCM");
            auto point=world.toRender(cue.position);
            obf2::Vec3f d{point.x-head.x,point.y-head.y,point.z-head.z};
            float dist=obf2::length(d),pan=cue.clip->spatial && dist>0 ? d.x/dist : 0;
            auto delay=world.soundPropagation().delayTicks(*cue.clip,dist);
            log<<"E "<<frame<<" "<<event.actor<<" "<<event.life<<" "<<event.tick<<" "<<cue.slot<<" "
               <<cue.material<<" "<<cue.clip->assetPath<<" "<<cue.volume<<" "<<cue.pitch<<" "
               <<cue.clip->volume<<" "<<cue.clip->pitch<<" "<<cue.position.x<<" "<<cue.position.y<<" "
               <<cue.position.z<<" "<<dist<<" "<<pan<<" "<<delay<<" "<<cue.clip->referenceDistance<<"\n";
            voices.play(*cue.clip,GameVoices::Group::World,cue.volume*cue.clip->gainAt(dist),pan,delay,0,cue.pitch);
            ++counts[int(event.actor)];
            if(cue.slot<4 && swimmers.contains({event.actor,event.life}))heardAshore=true;
        }
        require(world.takeBotFootsteps().empty(),"Duplicate stereo bot cue");
        std::array<float,3200> stereo{};voices.mix(stereo,48000);
        pcm.write(reinterpret_cast<const char*>(stereo.data()),sizeof(stereo));
        loud+=std::count_if(stereo.begin(),stereo.end(),[](float v){return std::abs(v)>.0001f;});
        if(requireShore && heardAshore)break;
    }
    if(requireShore)require(heardAshore,"No original dry step after an observed water crossing");
    std::cout<<"Bot footsteps: "<<counts.size()<<" actors, "<<loud<<" audible stereo samples\n";
    require(counts.size()>1 && loud>3200,"No audible third-person footsteps");
    world.beginRound();
    require(world.takeBotFootsteps().empty(),"Previous round left active bot cues");
}
