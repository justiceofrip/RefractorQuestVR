#pragma once
#include "bf2_world.h"
#include "game_mix.h"
#include <fstream>
#include <iostream>

inline void checkHelicopterAudio(Bf2World& world,const char* nativeTrace=nullptr,const char* captureFile=nullptr) {
    const auto index=world.boardHelicopterForAudioCheck();
    const auto& assets=world.roundAssets();
    const auto found=assets.begin()+index;
    const auto& bank=world.vehicleCabin();
    VehicleCabinPlayer player;
    GameVoices voices;
    MenuMusic music;
    std::vector<float> stereo(8192);
    auto mix=[&]{mixGameOutput(stereo,48000,voices,music,nullptr,1,&player,&bank);};
    const auto silent=[&]{return std::all_of(stereo.begin(),stereo.end(),[](float f){return f==0;});};
    const auto& rotorBank=world.helicopterSounds();
    const auto& engines=rotorBank.engines.at(found->templateName);
    if(engines.size()!=2)throw std::runtime_error("Incorrect number of audible UH-60 engines");
    for(const auto& engine:engines){
        const auto& idle=engine.bank.layers[CarEngineRecordings::Idle].takes.at(0);
        const auto& jet=engine.bank.layers[CarEngineRecordings::Unloaded].takes;
        if(!idle.sustainRegion || !engine.bank.layers[CarEngineRecordings::Idle].playRelease)
            throw std::runtime_error("UH-60 idle loop or shutdown region missing");
        if(engine.yaw){
            if(engine.rootRelative || !jet.empty() || idle.sustainRegion->start!=53982 || idle.sustainRegion->end!=102144)
                throw std::runtime_error("UH-60 tail sound source or region differs");
        }else if(!engine.rootRelative || jet.size()!=1 ||
                 idle.sustainRegion->start!=61246 || idle.sustainRegion->end!=131390 ||
                 jet[0].sustainRegion->start!=28656 || jet[0].sustainRegion->end!=53360 ||
                 engine.bank.layers[CarEngineRecordings::Unloaded].playRelease)
            throw std::runtime_error("UH-60 main rotor or turbine template differs");
    }
    HelicopterAudio rotors;
    rotors.configure(&rotorBank);
    const auto ear=obf2::transformPoint(found->transform(),{0,1.8f,-1});
    const auto right=obf2::transformPoint(found->transform(),{1,0,0})-found->position;
    std::vector<float> rotorBlock(3200);
    auto run=[&](float throttle,int frames,float effects=1.f){
        double energy=0;
        for(int i=0;i<frames;++i) {
            rotors.advance(1.f/30,assets,world.occupiedSeat()==0?world.occupiedVehicleIndex():std::nullopt,
                           throttle,0,ear,right,{});
            mixGameOutput(rotorBlock,48000,voices,music,nullptr,effects,nullptr,nullptr,nullptr,nullptr,&rotors);
            for(float f:rotorBlock)energy+=double(f)*f;
        }
        return energy;
    };
    if(!world.selectVehicleSeat(1) || run(0,12)>0 || !world.selectVehicleSeat(0) ||
       run(0,20)<=0 || run(1,190)<=0 || run(1,8,0)>0)
        throw std::runtime_error("UH-60 crew seat, startup, sustain or effects gain failed");
    if(!world.selectVehicleSeat(1) || run(0,20)<=0 || run(0,180)<=0 || run(0,8)>0)
        throw std::runtime_error("UH-60 released loops did not play out and end");
    if(!world.selectVehicleSeat(0) || run(0,15)<=0)throw std::runtime_error("UH-60 restart inaudible");
    rotors.mute();
    if(!world.selectVehicleSeat(1) || run(0,1)>0)throw std::runtime_error("UH-60 focus mute failed");
    if(nativeTrace && captureFile){
        std::ifstream trace(nativeTrace);std::ofstream capture(captureFile,std::ios::binary);
        std::string line,last;std::getline(trace,line);
        HelicopterSoundState state;
        CarEngineVoiceMix sound;
        bool lastOn=false;unsigned observations=0;
        float worst=0;
        while(std::getline(trace,line)){
            std::replace(line.begin(),line.end(),',',' ');
            std::istringstream row(line);std::string role;int tick,powered;
            float input,originalAngle,originalEnvelope;row>>role>>tick>>powered>>input>>originalAngle>>originalEnvelope;
            if(!row)throw std::runtime_error("Invalid original UH-60 trace");
            const auto& engine=*std::find_if(engines.begin(),engines.end(),[&](const auto& e){return e.yaw==(role=="tail");});
            if(role!=last){state={};sound={};lastOn=false;last=role;}
            const float level=state.step(engine,input,0,powered);
            worst=std::max({worst,std::abs(state.angle-originalAngle),std::abs(level-originalEnvelope)});
            if(powered && !lastOn)sound.start(engine.bank,true);
            if(!powered && lastOn)sound.release(engine.bank);
            lastOn=powered;
            sound.placement[0].pan=-.3f;
            sound.placement[1].pan=.45f;
            std::fill(rotorBlock.begin(),rotorBlock.end(),0.f);
            sound.mix(engine.bank,{level,1,1,false},rotorBlock,48000);
            capture.write(reinterpret_cast<const char*>(rotorBlock.data()),rotorBlock.size()*sizeof(float));
            ++observations;
        }
        if(!capture || observations!=720 || worst>1.e-6f)throw std::runtime_error("UH-60 control trace mismatch: "+std::to_string(worst));
        std::cout<<"UH-60 ORIGINAL CONTROLS "<<observations<<" worst="<<worst<<"\n";
    }
    std::size_t seats=0;
    for(int seat=0;seat<=int(found->driver->passengers.size());++seat){
        const auto id=bank.trackFor(*found,seat);
        if(!id)throw std::runtime_error("Missing a UH-60 seat recording");
        const auto& track=bank.tracks.at(id-1);
        const auto& clip=bank.recordings.at(track.recording);
        const auto& name=seat?found->driver->passengers[seat-1].name:found->templateName;
        const float gain=seat==0?.52f:name=="usthe_uh60_copilot"?.4f:.2f;
        if(clip.assetPath!="objects/vehicles/air/ahe_ah1z/sounds/helicopter_ambloop.ogg" ||
           clip.rate!=22050 || clip.channels!=2 || std::abs(track.volume-gain)>1e-6f || track.pitch!=1.f)
            throw std::runtime_error("UH-60 occupied ambient recording or original mix differs: "+name+" "+clip.assetPath);
        if(!world.selectVehicleSeat(seat))throw std::runtime_error("UH-60 seat not selectable");
        player.publish(bank,assets,world.occupiedVehicleIndex(),world.occupiedSeat(),{});mix();
        for(size_t f=0;f<stereo.size()/2;++f){
            double at=double(f)*clip.rate/48000.;auto a=size_t(at);
            for(int c=0;c<2;++c) {
                float sample=std::lerp(clip.samples[a*2+c],clip.samples[(a+1)*2+c],float(at-a))*gain;
                if(std::abs(sample-stereo[f*2+c])>1.e-6f)throw std::runtime_error("UH-60 seat PCM differs");
            }
        }
        if(silent())throw std::runtime_error("Parked UH-60 cabin inaudible");
        ++seats;
    }
    float heading=0;
    if(!world.useVehicle(heading) || world.inVehicle())throw std::runtime_error("Could not leave UH-60");
    player.publish(bank,assets,world.occupiedVehicleIndex(),world.occupiedSeat(),{});mix();
    if(!silent() || seats!=6)throw std::runtime_error("UH-60 exit or crew ownership failed");
    std::cout<<"UH-60 CABIN PASS "<<seats<<" seats. Original stereo source, gain, entry and exit.\n";
}
