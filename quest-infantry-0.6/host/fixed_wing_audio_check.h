#pragma once
#include "bf2_world.h"
#include "game_mix.h"
#include "jet_drives.h"
#include <fstream>
#include <iomanip>
#include <sstream>

inline void checkFixedWingAudio(Bf2World& world,obf2::Vec3f origin,const std::filesystem::path& directory){
    auto check=[](bool value,const char* error){if(!value)throw std::runtime_error(error);};
    std::ifstream controls(directory/"jet-envelopes.csv"),directions(directory/"jet-cones.csv");
    check(bool(controls)&&bool(directions),"Missing stock jet reference controls");
    std::string line;
    auto values=[](std::string row){
        std::replace(row.begin(),row.end(),',',' ');
        return std::istringstream(row);
    };
    std::getline(controls,line);
    int envelopes=0,cones=0;
    float envelopeError=0,coneError=0;
    while(std::getline(controls,line)){
        float rpm,expected;
        check(bool(values(line)>>rpm>>expected),"Invalid native jet sound envelope row");
        envelopeError=std::max(envelopeError,std::abs(expected-FixedWingAudio::envelope(rpm)));
        ++envelopes;
    }
    std::getline(directions,line);
    while(std::getline(directions,line)){
        CarEngineRecordings recordings;
        auto& layer=recordings.layers[0];
        float angle,expected;
        check(bool(values(line)>>angle>>layer.coneInner>>layer.coneOuter>>layer.coneOuterGain>>expected),"Invalid native jet direction row");
        constexpr float radians=3.14159265358979323846f/180.f;
        layer.coneDirection={0,0,1};
        const auto placed=CarAudioStream::place({&recordings,obf2::Mat4::identity()},
            {std::sin(angle*radians),0,std::cos(angle*radians)},{1,0,0});
        coneError=std::max(coneError,std::abs(expected-placed[0].coneGain));
        ++cones;
    }
    check(envelopes==605 && cones==1083 && envelopeError<2e-7f && coneError<2e-6f,"Stock jet sound controller or directivity differs");
    std::printf("Jet controls %d, error %.9g; directed sources %d, error %.9g\n",envelopes,envelopeError,cones,coneError);
    std::ifstream transforms(directory/"jet-transforms.csv");
    check(bool(transforms),"Missing stock engine transform reference");
    std::getline(transforms,line);
    int poseCount=0;
    float poseError=0;
    while(std::getline(transforms,line)){
        auto row=values(line);
        std::string craft,engine;
        obf2::Vec3f position,rotation;
        float governor;
        check(bool(row>>craft>>engine>>position.x>>position.y>>position.z>>rotation.x>>rotation.y>>rotation.z>>governor),"Invalid stock engine mount");
        JetDrive drive;
        drive.engine.roll=governor;
        drive.spec.attachment=obf2::translation(position)*obf2::rotationYawPitchRoll(rotation.x,rotation.y,rotation.z);
        for(float value:drive.soundPose(obf2::Mat4::identity()).m){
            float expected;
            check(bool(row>>expected),"Missing stock engine transform component");
            poseError=std::max(poseError,std::abs(expected-value));
        }
        ++poseCount;
    }
    std::printf("Jet transforms %d, error %.9g\n",poseCount,poseError);
    check(poseCount==520 && poseError<.00003f,"Fixed-wing engine mount differs from stock transform");
    const auto& bank=world.fixedWingSounds();
    const auto& cabinBank=world.vehicleCabin();
    for(const char* name:{"usair_f15","ruair_su34"}){
        auto index=world.boardAircraftForAudioCheck(name);
        const auto& craft=world.roundAssets().at(index);
        const auto own=std::find_if(bank.sites.begin(),bank.sites.end(),[&](const auto& site){
            return site.spawner==craft.spawner && site.vehicle==name;
        });
        check(own!=bank.sites.end(),"Missing original jet audio source");
        const auto& definition=bank.engines.at(own->engine);
        check(std::count_if(bank.sites.begin(),bank.sites.end(),[&](const auto& site){return site.spawner==craft.spawner && site.vehicle==name;})==1,
              "Silent jet engine attachment published an additional recording");
        check(cabinBank.trackFor(craft,0) && cabinBank.trackFor(craft,1),"Original jet crew cabin loop missing");
        const auto& pilot=cabinBank.tracks.at(cabinBank.trackFor(craft,0)-1);
        const auto& crew=cabinBank.tracks.at(cabinBank.trackFor(craft,1)-1);
        check(pilot.recording==crew.recording,"Jet crew should share the original cockpit recording");
        FixedWingAudio scene;scene.configure(&bank);
        VehicleCabinPlayer cabin;GameVoices voices;MenuMusic music;
        std::ofstream trace(directory/(std::string(name)+"-flight.csv"));
        std::ofstream audio(directory/(std::string(name)+"-flight.f32"),std::ios::binary);
        check(bool(trace)&&bool(audio),"Could not create flight readbacks");
        trace<<std::setprecision(9)<<"tick,seat,powered,exterior,rpm,earX,earY,earZ,rightX,rightY,rightZ,velocityX,velocityY,velocityZ,earVX,earVY,earVZ";
        for(int col=0;col<16;++col)trace<<",pose"<<col;
        trace<<"\n";
        const float height=craft.position.y;
        float topSpeed=0,climb=0;
        int crewStart=-1;
        for(int frame=0;frame<1150;++frame){
            if((frame==0 || frame==crewStart)&&!world.selectVehicleSeat(1))throw std::runtime_error("Jet rear crew selection failed");
            if(frame==3 && !world.selectVehicleSeat(0))throw std::runtime_error("Jet pilot entry failed");
            const auto currentSpeed=obf2::length(world.occupiedVehicleVelocity().value_or(obf2::Vec3f{}));
            const auto camera=obf2::translation(origin)*world.vehicleCamera();
            const bool outside=frame>=65 && frame<185;
            const auto listener=outside?obf2::transformPoint(craft.transform(),{21,1,-24}):obf2::transformPoint(camera,{});
            const auto right=outside?obf2::Vec3f{1,0,0}:obf2::transformDirection(camera,{1,0,0});
            const auto earVelocity=outside?obf2::Vec3f{}:world.audioListenerVelocity().value_or(obf2::Vec3f{});
            int sourced=0;
            auto publish=[&](const AircraftSoundTick& step){
                if(step.spawner!=craft.spawner || step.engine!=own->engine)return;
                ++sourced;
                scene.tick(step,listener,right,earVelocity);
                trace<<frame<<','<<world.occupiedSeat()<<','<<int(step.powered)<<','<<int(outside)<<','<<step.rpm;
                auto xyz=[&](obf2::Vec3f v){trace<<','<<v.x<<','<<v.y<<','<<v.z;};
                xyz(listener);xyz(right);xyz(step.velocity);xyz(earVelocity);
                for(const auto v:(definition.relativeToHull?step.hull:step.enginePose).m)trace<<','<<v;
                trace<<"\n";
            };
            AircraftStickFrame stick{};stick.y=currentSpeed>55 && craft.rotation.y>-12.f?.70f:0.f;
            scene.sync(world.roundAssets());
            world.advanceAircraftDrive(1.f/30.f,frame<33?0.f:1.f,false,{},&stick,
                [](void* ctx,const AircraftSoundTick& step){(*static_cast<decltype(publish)*>(ctx))(step);},&publish);
            check(sourced==1,"Jet engine audio lost or duplicated a game tick");
            topSpeed=std::max(topSpeed,currentSpeed);
            climb=std::max(climb,craft.position.y-height);
            if(crewStart<0 && climb>50 && currentSpeed>55)crewStart=frame+1;
            if(outside)cabin.mute();
            else cabin.publish(cabinBank,world.roundAssets(),world.occupiedVehicleIndex(),world.occupiedSeat(),currentSpeed);
            std::array<float,3200> block{};
            mixGameOutput(block,48000,voices,music,nullptr,1.f,&cabin,&cabinBank,nullptr,nullptr,nullptr,&scene);
            audio.write(reinterpret_cast<const char*>(block.data()),sizeof(block));
            if(crewStart>=0 && frame>=crewStart+150)break;
        }
        check(crewStart>=0 && topSpeed>55 && climb>50 && world.occupiedSeat()==1,"Flight audio did not cover runway, climb and return to crew");
        scene.mute();cabin.mute();
        std::array<float,1024> buffer{};
        mixGameOutput(buffer,48000,voices,music,nullptr,1.f,&cabin,&cabinBank,nullptr,nullptr,nullptr,&scene);
        check(std::all_of(buffer.begin(),buffer.end(),[](float value){return value==0;}),"Jet sound continued after focus reset");
        std::printf("Jet sound %s, speed %.1f m/s, climb %.1f m, pilot-to-crew tick %d\n",name,topSpeed,climb,crewStart);
    }
}
