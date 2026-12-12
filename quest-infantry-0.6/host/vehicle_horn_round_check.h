#pragma once
#include "bf2_world.h"
#include "game_mix.h"
#include "ground_driver_pose.h"
#include <array>
#include <iostream>
#include <stdexcept>

inline void checkHornRound(Bf2World& world) {
    struct Replay {
        Bf2World& world;
        VehicleHornAudio horn;
        GroundDriverInput wheel;
        GameVoices voices;
        MenuMusic music;
        int ticks=0,passengerTicks=0,driverReturns=0;
    } r{world};
    world.runGroundDriveChecks([](void* context,const GroundDriveAudioTick& step) {
        auto& r=*static_cast<Replay*>(context);
        const int seat=r.world.occupiedSeat();
        const auto& vehicle=r.world.roundAssets().at(r.world.occupiedVehicleIndex().value());
        const auto& bank=r.world.vehicleHorns();
        if (!seat && !bank.mount(vehicle,seat)) throw std::runtime_error("Occupied Humvee missing original horn mount");
        if (seat>0 && bank.mount(vehicle,seat)) throw std::runtime_error("Crew station inherited the Humvee horn");
        const auto t=r.ticks++;
        const auto now=std::uint64_t(std::llround(step.simulationSeconds*1000.));
        const bool pedals=t>=7 && t<=19;
        const bool immersive=pedals || (t>=27 && t<=32);
        const bool click=(t>=14 && t<=19) || (t>=29 && t<=32);
        const bool inhibited=t==17 || t==18;
        const float trigger=(t==1 || t==2 || (t>=8 && t<=21) || t==23 || t==27 || t==28 || t>=34)?.8f:0.f;
        const auto rim=driverWheelGeometry(*vehicle.driver,0);
        std::array<GroundDriverHand,2> hands{};
        for (int h=0;h<2;++h) hands[h]={true,.9f,h?trigger:0.f,rim.contact[h]};
        const auto driving=r.wheel.sample(immersive && !seat ? &rim : nullptr,hands,int(vehicle.spawner),1,
                                          pedals,true,inhibited,0,0,click,false,now);
        if (t==20) r.horn.mute(); // Same method as Android suspend/focus loss.
        else r.horn.drive(bank,&vehicle,seat,inhibited,true,trigger,driving,pedals,now);
        std::array<float,3200> stereo{};
        mixGameOutput(stereo,48000,r.voices,r.music,nullptr,t==30?0.f:1.f,
                      nullptr,nullptr,nullptr,&r.horn);
        const bool audible=std::any_of(stereo.begin(),stereo.end(),[](float v){return v!=0;});
        if (seat>0) {
            if (++r.passengerTicks>3 && audible) throw std::runtime_error("Passenger trigger sustained the horn");
        } else {
            if (r.passengerTicks) ++r.driverReturns;
            if ((t==0 || (t>=6 && t<=13) || t==20 || t==21 || t==22 || t==30) && audible)
                throw std::runtime_error("Pedal, focus reset or master effects mute produced horn audio");
            if ((t==1 || t==2 || t==3 || t==14 || t==15 || t==19 || t==23 || t==27 || t==31) && !audible)
                throw std::runtime_error("Ordinary trigger, recorded tail or wheel R3 failed");
        }
    },&r);
    if (r.ticks<35 || r.passengerTicks<4 || !r.driverReturns)
        throw std::runtime_error("Replay missed an actual driver/passenger transition");
    std::cout<<"HORN ROUND "<<world.roundAssets().size()<<" assets, "<<r.ticks<<" drive ticks, "
             <<r.passengerTicks<<" passenger ticks. Primary, R3, pedals, effects volume and focus passed.\n";
}
