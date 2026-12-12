#pragma once
#include "bf2_world.h"
#include "vehicle_seat_wheel.h"
#include <fstream>
#include <iterator>

// Exercise the control on an occupied map vehicle, including release over
// empty sectors. Simulation time stays fixed while the controller moves.
class CrewWheelCheck {
    Bf2World& world;
    VehicleSeatWheel wheel;
    std::vector<std::uint8_t> image;
    std::uint64_t now=300;

    bool select(int seat){
        using namespace CleanVR;
        const int previous=world.occupiedSeat();
        const auto key=1+8*world.occupiedVehicleIndex().value()+previous;
        const auto head=Yaw(.41f);
        auto hand=head;
        SetPosition(hand,Point({-.18f,-.32f,.36f},head));
        auto update=[&](bool y){return wheel.update(true,y,key,1,now,head,hand);};
        auto present=[&]{
            if(!wheel.draw(now,image))throw std::runtime_error("Vehicle seat wheel failed to draw");
            wheel.presented(now);
        };
        now+=300;
        update(false); // Complete any pending pulse from the previous seat.
        now+=12;
        update(false);
        now+=12;
        if(update(true).ms!=25)throw std::runtime_error("Left Y failed to open the seat wheel");
        present();
        const float angle=float(seat)*.7853981634f;
        SetPosition(hand,Point({.09f*std::sin(angle),.09f*std::cos(angle),0},wheel.panel));
        now+=40;
        const auto hover=update(true);
        if(hover.seat!=-1 || hover.ms!=18 || previous!=world.occupiedSeat())
            throw std::runtime_error("Seat wheel switched on hover or missed its sector");
        present();
        now+=12;
        const auto release=update(false);
        if(release.seat!=seat || release.ms!=35 || wheel.active)
            throw std::runtime_error("Seat wheel failed to select the displayed sector on release");
        const bool accepted=seat==previous || world.selectVehicleSeat(release.seat);
        if(world.occupiedSeat()!=(accepted?seat:previous))
            throw std::runtime_error("Seat transfer resolved to the wrong crew station");
        return accepted;
    }
public:
    CrewWheelCheck(Bf2World& w,const char* atlas):world(w){
        std::ifstream file(atlas,std::ios::binary);
        if(!file)throw std::runtime_error("Missing original seat wheel artwork");
        std::vector<std::uint8_t> pixels((std::istreambuf_iterator<char>(file)),{});
        wheel.load(pixels.data(),pixels.size());
    }
    void check(){
        const auto& model=world.roundAssets().at(world.occupiedVehicleIndex().value()).templateName;
        unsigned mask=0;
        for(int seat=0;seat<8;++seat){
            if(select(seat))mask|=1u<<seat;
        }
        if(!select(0))throw std::runtime_error("Seat wheel failed to return to the driver");
        std::printf("CREW WHEEL %s %u\n",model.c_str(),mask);
    }
};
