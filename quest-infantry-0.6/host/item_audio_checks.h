#pragma once
#include "game_voices.h"
#include <filesystem>

static void checkVoiceCancellation(){
    using Group=GameVoices::Group;
    GameVoices mixer;
    PcmClip radio,item;
    radio.rate=item.rate=48000;radio.channels=item.channels=1;
    radio.samples.assign(2000,.25f);item.samples.assign(2000,.5f);
    auto block=[&](float left,float right){
        std::array<float,32> out{};
        mixer.mix(out,48000);
        for(size_t i=0;i<out.size();i+=2)require(out[i]==left && out[i+1]==right,"Incorrect gameplay voice cancellation");
    };
    mixer.play(radio,Group::World,1,1);
    mixer.play(item,Group::HeldItem);
    block(.5f,.75f);
    mixer.play(item,Group::HeldItem);
    mixer.cancel(Group::HeldItem);
    block(0,.25f);
    mixer.play(item,Group::HeldItem);
    block(.5f,.75f);
    for(int i=0;i<64;i++)mixer.play(item,Group::HeldItem);
    mixer.cancel(Group::HeldItem);
    mixer.cancel(Group::World);
    block(0,0);
    mixer.play(radio,Group::World,1,-1,1);
    std::array<float,3200> delayed{};
    mixer.mix(delayed,48000);
    require(std::all_of(delayed.begin(),delayed.end(),[](float s){return s==0;}),"Lost native sound propagation delay");
    block(.25f,0);
    mixer.reset();
    mixer.play(item,Group::World,1,-1,0,1);
    mixer.play(radio,Group::World,1,1,0,2);
    block(.5f,.25f);
    mixer.play(radio,Group::World,1,-1,0,1);
    block(.25f,.25f);
    PcmClip silent;
    mixer.play(silent,Group::World,1,0,0,2);
    block(.25f,0);
    mixer.play(item,Group::World,1,-1,1,1);
    delayed.fill(0);
    mixer.mix(delayed,48000);
    for(size_t i=0;i<delayed.size();i+=2)
        require(delayed[i]==.25f && delayed[i+1]==0,"Distant reload cut before the replacement cue arrived");
    block(.5f,0);
}

static void checkItemAudio(const std::filesystem::path& data,const std::filesystem::path& pcm){
    checkVoiceCancellation();
    std::ifstream scene(data/"karkand.bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing Karkand origin");
    Bf2World world;world.load(data.string(),origin);
    std::ofstream sink(pcm,std::ios::binary);
    auto render=[&](const PcmClip& clip,const std::string& name,const char* role,bool local){
        GameVoices mixer;
        mixer.play(clip,local?GameVoices::Group::HeldItem:GameVoices::Group::World,1,!local && clip.spatial?.5f:0.f);
        const size_t frames=clip.samples.empty()?0:size_t(std::ceil(double(clip.samples.size()/clip.channels)*48000/(double(clip.rate)*clip.pitch)))+1;
        std::cout<<"ITEM AUDIO\t"<<name<<"\t"<<role<<"\t"<<(frames?clip.assetPath:"-")<<"\t"<<frames<<"\n";
        for(size_t offset=0;offset<frames;){
            std::array<float,502> block{};
            size_t n=std::min<size_t>(block.size()/2,frames-offset);
            mixer.mix({block.data(),n*2},48000);
            sink.write(reinterpret_cast<const char*>(block.data()),std::streamsize(n*2*sizeof(float)));
            offset+=n;
        }
    };
    std::set<std::string> seen;
    auto& items=world.equipment();
    for(unsigned k=0;k<items.kits().size();++k){
        items.selectKit(k);
        for(int slot=0;slot<7;++slot){
            if(!items.equip(slot))continue;
            auto& weapon=items.weapon();const auto& def=weapon.definition;
            const unsigned original=weapon.fireMode;
            require(weapon.cycleFireMode()==(def.fireModes.size()>1),"Selector reported the wrong action");
            require(weapon.fireMode==(original+1)%def.fireModes.size(),"Selector ended on wrong mode");
            if(!seen.insert(def.name).second)continue;
            render(def.sounds[int(WeaponSound::Deploy)],def.name,"deploy1p",true);
            render(def.sounds[int(WeaponSound::SwitchFireRate)],def.name,"switchfirerate",true);
        }
    }
    for(int team:{1,2})for(int kit=0;kit<7;++kit)for(int slot:{0,1}){
        auto id=std::to_string(team)+"."+std::to_string(kit)+"."+std::to_string(slot);
        for(auto type:{BotWeaponSound::Reload,BotWeaponSound::Deploy})
            render(world.botWeaponSound({type,team,kit,slot,{}}),id,type==BotWeaponSound::Reload?"reload3p":"deploy3p",false);
    }
    sink.close();require(bool(sink),"Could not write the stereo replay");
}
