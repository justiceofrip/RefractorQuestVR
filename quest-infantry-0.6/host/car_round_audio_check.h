#pragma once
#include "bf2_world.h"
#include "car_audio_stream.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

inline void checkCarRoundAudio(Bf2World& world) {
    struct Replay {
        Bf2World& world;
        CarAudioStream audio;
        std::minstd_rand takes{23};
        double power=0;
        unsigned ticks=0, powered=0, stopped=0, audible=0;
    } replay{world};
    world.runGroundDriveChecks([](void* context,const GroundDriveAudioTick& step){
        auto& r=*static_cast<Replay*>(context);
        auto sound=r.world.occupiedCarSoundPose();
        if(!sound)throw std::runtime_error("Occupied original Humvee has no packed engine recordings");
        const auto index=r.world.occupiedVehicleIndex().value();
        const auto& rig=*r.world.roundAssets().at(index).driver;
        const auto eye=sound->worldFromHull * rig.camera.value();
        auto place=CarAudioStream::place(*sound,obf2::transformPoint(eye,{}),obf2::transformDirection(eye,{1,0,0}));
        r.audio.tick(*sound->bank,step,place,r.takes);
        std::array<float,3200> pcm{};
        r.audio.mix(pcm,48000);
        double energy=0.;
        for(float v:pcm){if(!std::isfinite(v))throw std::runtime_error("Invalid Humvee PCM");energy+=v*v;}
        r.power+=energy;r.audible+=energy>0.;++r.ticks;
        if(step.engine.powered)++r.powered;
        else ++r.stopped;
    },&replay);
    if(!replay.powered || !replay.stopped || !replay.audible || replay.power<=0)
        throw std::runtime_error("Actual driver/seat audio lifecycle incomplete");
    std::cout<<"Humvee audio "<<replay.ticks<<" fixed ticks, "<<replay.powered<<" powered, "
             <<replay.stopped<<" stopped, "<<replay.audible<<" audible, stereo RMS "
             <<std::sqrt(replay.power/(3200.*replay.ticks))<<"\n";
}
