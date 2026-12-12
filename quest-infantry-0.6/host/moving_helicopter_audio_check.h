#pragma once
#include "bf2_world.h"
#include "game_mix.h"
#include <fstream>
#include <iomanip>

inline void checkMovingHelicopterSound(Bf2World& world,obf2::Vec3f origin,const std::filesystem::path& directory){
    constexpr float dt=1.f/30.f;
    const auto& bank=world.helicopterSounds();
    const auto& cabinBank=world.vehicleCabin();
    const auto& definitions=bank.engines.at("usthe_uh60");
    HelicopterAudio rotors;rotors.configure(&bank);
    VehicleCabinPlayer cabin;GameVoices voices;MenuMusic music;
    std::ofstream trace(directory/"usthe_uh60-flight.csv");
    std::ofstream audio(directory/"usthe_uh60-flight.f32",std::ios::binary);
    if(!trace||!audio)throw std::runtime_error("Could not open moving helicopter audio results");
    trace<<std::setprecision(9)<<"tick,seat,cabinSound,powered,exterior,earX,earY,earZ,rightX,rightY,rightZ,velocityX,velocityY,velocityZ,earVX,earVY,earVZ";
    for(const char* role:{"main","tail"}){
        trace<<','<<role<<"Blade";
        for(int i=0;i<16;++i)trace<<','<<role<<"Pose"<<i;
    }
    trace<<"\n";
    int frame=0,count=0,passenger=0;
    std::optional<obf2::Vec3f> outsidePoint;
    std::array<bool,2> seen{};
    std::array<obf2::Mat4,2> poses{};
    std::array<float,2> blades{};
    auto consume=[&](const AircraftSoundTick& tick){
        if(!tick.bladeRadians||tick.vehicle!="usthe_uh60")return;
        auto definition=std::find_if(definitions.begin(),definitions.end(),[&](const auto& d){return d.name==tick.engine;});
        if(definition==definitions.end())return;
        const int engine=definition->yaw?1:0;
        if(seen[engine])throw std::runtime_error("UH-60 sound engine emitted twice in one frame");
        seen[engine]=true;
        poses[engine]=definition->rootRelative?tick.hull:tick.enginePose;
        blades[engine]=*tick.bladeRadians;
        const auto camera=obf2::translation(origin)*world.vehicleCamera();
        if(!outsidePoint)outsidePoint=obf2::transformPoint(tick.hull,{17.f,1.f,-15.f});
        const bool outside=frame>175 && frame<575;
        const auto listener=outside?*outsidePoint:obf2::transformPoint(camera,{});
        const auto right=outside?obf2::Vec3f{1,0,0}:obf2::transformDirection(camera,{1,0,0});
        const auto earVelocity=outside?obf2::Vec3f{}:world.audioListenerVelocity().value_or(obf2::Vec3f{});
        rotors.tick(tick,listener,right,earVelocity);
        ++count;
        if(!seen[0]||!seen[1])return;
        seen={};
        const auto& craft=world.roundAssets().at(world.occupiedVehicleIndex().value());
        const auto seat=world.occupiedSeat();
        const auto& seatName=seat?craft.driver->passengers.at(seat-1).name:craft.templateName;
        trace<<frame<<','<<seat<<",s_"<<seatName<<"_ambient,"<<int(tick.powered)<<','<<int(outside);
        auto write=[&](obf2::Vec3f v){trace<<','<<v.x<<','<<v.y<<','<<v.z;};
        write(listener);write(right);write(tick.velocity);write(earVelocity);
        for(int i=0;i<2;++i){
            trace<<','<<blades[i];
            for(float value:poses[i].m)trace<<','<<value;
        }
        trace<<"\n";
        // The regular XR update also visits every unsimulated helicopter once per frame.
        rotors.advance(dt,world.roundAssets(),world.occupiedSeat()==0?world.occupiedVehicleIndex():std::nullopt,
                       0,0,listener,right,earVelocity);
        if(world.occupiedSeat()!=0)++passenger;
        if(outside)cabin.mute();
        else cabin.publish(cabinBank,world.roundAssets(),world.occupiedVehicleIndex(),world.occupiedSeat(),obf2::length(tick.velocity));
        std::array<float,3200> block{};
        mixGameOutput(block,48000,voices,music,nullptr,1.f,&cabin,&cabinBank,nullptr,nullptr,&rotors);
        audio.write(reinterpret_cast<const char*>(block.data()),sizeof(block));
        ++frame;
    };
    const auto recorder=[](void* ctx,const AircraftSoundTick& tick){(*static_cast<decltype(consume)*>(ctx))(tick);};
    world.runHelicopterFlightChecks(false,recorder,&consume);
    for(int i=0;i<155;++i)world.advanceAircraftDrive(dt,0,true,{},nullptr,recorder,&consume);
    if(passenger<151 || count!=frame*2 || frame<1600)throw std::runtime_error("UH-60 flight and release audio coverage incomplete");
    rotors.mute();cabin.mute();
    std::array<float,128> silent{};
    mixGameOutput(silent,48000,voices,music,nullptr,1.f,&cabin,&cabinBank,nullptr,nullptr,&rotors);
    if(std::any_of(silent.begin(),silent.end(),[](float v){return v!=0;}))throw std::runtime_error("UH-60 retained audio after focus loss");
    std::printf("UH-60 moving sound %d stereo frames, %d rotor events, %d passenger ticks\n",frame*1600,count,passenger);
}
