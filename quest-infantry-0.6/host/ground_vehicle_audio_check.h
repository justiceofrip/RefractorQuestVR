#pragma once
#include "bf2_world.h"
#include "game_mix.h"
#include <bit>
#include <fstream>
#include <iomanip>

inline void checkGroundVehicleSound(Bf2World& world,obf2::Vec3f origin,const std::string& model,const std::filesystem::path& directory){
    const auto index=world.boardGroundCarForChecks(model);
    const auto& craft=world.roundAssets().at(index);
    const auto sound=world.carSoundPose(index);
    if(!sound || !craft.driver)throw std::runtime_error("Stock vehicle engine or crew rig missing");
    const auto& bank=*sound->bank;
    const auto& cabinBank=world.vehicleCabin();
    const auto prefix=(directory/model).string();
    std::ofstream clips(prefix+"-clips.csv");
    std::ofstream trace(prefix+"-drive.csv");
    std::ofstream rendered(prefix+"-drive.f32",std::ios::binary);
    if(!clips || !trace || !rendered)throw std::runtime_error("Could not open original ground vehicle comparison files");
    clips<<std::setprecision(9)<<"role,take,file,rate,channels,samples,sampleHash,start,end,volume,pitch,minDistance,rolloff,x,y,z\n";
    auto dump=[&](std::string role,int take,const PcmClip& clip,obf2::Vec3f p,float volume,float pitch){
        std::uint64_t hash=14695981039346656037ull;
        for(const float sample:clip.samples){hash^=std::bit_cast<std::uint32_t>(sample);hash*=1099511628211ull;}
        clips<<role<<','<<take<<','<<clip.assetPath<<','<<clip.rate<<','<<clip.channels<<','<<clip.samples.size()<<','<<hash<<','
             <<(clip.sustainRegion?clip.sustainRegion->start:0)<<','<<(clip.sustainRegion?clip.sustainRegion->end:0)<<','
             <<volume<<','<<pitch<<','<<clip.referenceDistance<<','<<clip.rolloff<<','<<p.x<<','<<p.y<<','<<p.z<<"\n";
    };
    for(int i=0;i<CarEngineRecordings::Count;++i){
        const auto& layer=bank.layers[i];
        static constexpr const char* roles[]={"idle","rpm1","rpm2","load"};
        if(layer.takes.size()!=(i==CarEngineRecordings::Shift?5:1))throw std::runtime_error("Missing or unexpected original engine recordings");
        for(unsigned j=0;j<layer.takes.size();++j){
            const auto& clip=layer.takes[j];dump(roles[i],j,clip,layer.position,clip.volume,clip.pitch);
        }
    }
    const int seats=int(craft.driver->passengers.size())+1;
    for(int i=0;i<seats;++i){
        if(!world.selectVehicleSeat(i))throw std::runtime_error("Failed to board original passenger seat");
        const auto track=cabinBank.trackFor(craft,i);
        const auto name=std::string("s_")+(i?craft.driver->passengers.at(i-1).name:craft.templateName)+"_ambient";
        if(!track){clips<<name<<','<<i<<",\n";continue;}
        const auto& channel=cabinBank.tracks.at(track-1);
        dump(name,i,cabinBank.recordings.at(channel.recording),{},channel.volume,channel.pitch);
    }
    if(!world.selectVehicleSeat(0))throw std::runtime_error("Could not switch from crew to driver");
    WorldCarAudio motors;motors.configure(world.spawnerCount());
    VehicleCabinPlayer cabin;GameVoices voices;MenuMusic music;
    std::minstd_rand rng{23};
    const auto spot=obf2::transformPoint(craft.transform(),{3,1.5f,8});
    const auto roadForward=obf2::transformDirection(craft.transform(),{0,0,1});
    float minProjection=100,maxProjection=-100,topSpeed=0;
    unsigned reported=0,powered=0,unpowered=0,roadside=0;
    double insideEnergy=0,outsideEnergy=0;
    trace<<std::setprecision(9)<<"tick,seat,powered,inputActive,gear,rpm,clutch,speed,time,shiftTake,outside,range,groundLevel,groundFile,earX,earY,earZ,rightX,rightY,rightZ,velocityX,velocityY,velocityZ,earVX,earVY,earVZ";
    for(int i=0;i<16;++i)trace<<",pose"<<i;
    trace<<"\n";
    for(int frame=0;frame<620;++frame){
        if(frame>=360 && frame<360+(seats-1)*18 && (frame-360)%18==0){
            if(!world.selectVehicleSeat(1+(frame-360)/18))throw std::runtime_error("Moving crew transfer failed");
        }
        if(frame==535 && !world.selectVehicleSeat(0))throw std::runtime_error("Could not restart engine");
        const auto camera=obf2::translation(origin)*world.vehicleCamera();
        const bool outside=frame>=15 && frame<230;
        const auto ear=outside?spot:obf2::transformPoint(camera,{});
        const auto right=outside?obf2::Vec3f{1,0,0}:obf2::transformDirection(camera,{1,0,0});
        const auto earVelocity=outside?obf2::Vec3f{}:world.audioListenerVelocity().value_or(obf2::Vec3f{});
        int observed=0;
        auto publish=[&](const GroundDriveAudioTick& step){
            if(step.assetIndex!=index)return;
            ++observed;++reported;
            if(step.engine.powered)++powered;else ++unpowered;
            const auto pose=world.carSoundPose(index).value();
            auto previousRng=rng;
            motors.tick(pose,step,ear,right,rng,earVelocity);
            const auto shiftTake=previousRng==rng?-1:std::uniform_int_distribution<int>(0,int(bank.layers[CarEngineRecordings::Shift].takes.size())-1)(previousRng);
            const auto location=obf2::transformPoint(pose.worldFromHull,{});
            const auto speed=obf2::length(step.velocity);
            topSpeed=std::max(topSpeed,speed);
            if(outside){
                ++roadside;
                const auto progress=obf2::dot(location-spot,roadForward);
                minProjection=std::min(minProjection,progress);maxProjection=std::max(maxProjection,progress);
            }
            trace<<frame<<','<<world.occupiedSeat()<<','<<step.engine.powered<<','<<step.engine.inputActive<<','<<step.engine.gear<<','
                 <<step.engine.signedRpm<<','<<step.engine.clutch<<','<<speed<<','<<step.simulationSeconds<<','<<shiftTake<<','<<outside<<','<<obf2::length(location-ear)
                 <<','<<step.ground.level<<','<<(step.ground.recording?step.ground.recording->clip.assetPath:"");
            auto v=[&](obf2::Vec3f x){trace<<','<<x.x<<','<<x.y<<','<<x.z;};
            v(ear);v(right);v(step.velocity);v(earVelocity);
            for(float value:pose.worldFromHull.m)trace<<','<<value;
            trace<<"\n";
            if(outside)cabin.mute();else cabin.publish(cabinBank,world.roundAssets(),index,world.occupiedSeat(),speed);
        };
        world.advanceGroundDrive(1.f/30.f,0.f,frame<5||frame>285?0.f:1.f,false,
             [](void* context,const GroundDriveAudioTick& step){(*static_cast<decltype(publish)*>(context))(step);},&publish,GroundDriveSources::All);
        if(observed!=1)throw std::runtime_error("Duplicated or missing ground vehicle audio tick");
        std::array<float,3200> block{};mixGameOutput(block,48000,voices,music,nullptr,1.f,&cabin,&cabinBank,&motors);
        rendered.write(reinterpret_cast<const char*>(block.data()),sizeof(block));
        for(float f:block){if(!std::isfinite(f))throw std::runtime_error("Invalid vehicle audio");(outside?outsideEnergy:insideEnergy)+=double(f)*f;}
    }
    std::printf("Ground audio %s: %d seats, %u ticks, %u on, %u off, %u exterior; roadside %.4f..%.4f m, top %.3f m/s, inside/outside energy %.3f/%.3f\n",
                model.c_str(),seats,reported,powered,unpowered,roadside,minProjection,maxProjection,topSpeed,insideEnergy,outsideEnergy);
    if(topSpeed<3.f || minProjection>=0 || maxProjection<=0 || !powered || !unpowered || !insideEnergy || !outsideEnergy)
        throw std::runtime_error("Drive failed to cover acceleration, passing fixed listener, seat change and restart");
}
