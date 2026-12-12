#include "aircraft_gunner_view.h"
#include "vehicle_seat_wheel.h"
#include <fstream>

template<class Airframe, class Advance>
static void replayFlyingSeatWheel(Bf2World& world,const Airframe& craft,
                                  obf2::Vec3f mapOrigin,const char* atlasFile,Advance&& advance,int stations=1) {
    std::ifstream input(atlasFile,std::ios::binary);
    std::vector<std::uint8_t> atlas(std::istreambuf_iterator<char>(input),{});
    VehicleSeatWheel wheel;
    wheel.load(atlas.data(),atlas.size());
    auto head=CleanVR::Yaw(.54f);
    CleanVR::SetPosition(head,{.24f,1.64f,-.18f});
    auto hand=CleanVR::Identity();
    const CleanVR::Vec start=CleanVR::Point({-.14f,-.32f,.38f},head);
    std::vector<std::uint8_t> rgba;
    std::uint64_t now=1000;
    auto event=[&](bool down){
        const auto key=1+8*world.occupiedVehicleIndex().value()+world.occupiedSeat();
        return wheel.update(true,down,key,1,now,head,hand);
    };
    auto sample=[&](const char* phase,int tick) {
        std::printf("GUNNER VIEW %s %s %d %d %d %d",craft.templateName.c_str(),
                    phase,tick,world.occupiedSeat(),int(world.aimedVehicleSeat()),int(world.freeLookSeat()));
        for(float v:craft.transform().m)std::printf(" %.9g",v);
        for(float v:world.vehicleCamera().m)std::printf(" %.9g",v);
        std::printf(" %.9g %.9g %.9g\n",mapOrigin.x,mapOrigin.y,mapOrigin.z);
    };
    auto choose=[&](int target) {
        // Y is released to arm, pressed to show the frozen panel, and held
        // while moving the left controller into the displayed F1 or F2 sector.
        wheel.update(false,false,0,1,now,head,hand);
        CleanVR::SetPosition(hand,start);event(false);now+=12;
        if(event(true).ms!=25||!wheel.draw(now,rgba))throw std::runtime_error("Seat wheel failed to open");wheel.presented(now);
        advance();now+=33;
        const float a=float(target)*.7853981634f;
        CleanVR::SetPosition(hand,CleanVR::Point({.087f*std::sin(a),.087f*std::cos(a),0},wheel.panel));
        if(event(true).ms!=18||!wheel.draw(now,rgba))throw std::runtime_error("Seat sector failed to appear");wheel.presented(now);
        advance();now+=33;
        auto selected=event(false);
        if(selected.seat!=target||selected.ms!=35||!world.selectVehicleSeat(selected.seat)||world.occupiedSeat()!=target)
            throw std::runtime_error("Released seat wheel did not select its displayed seat");
        std::printf("GUNNER SELECT %s %d %d\n",craft.templateName.c_str(),target,world.occupiedSeat());
    };
    sample("before",0);
    for(int seat=1;seat<=stations;++seat){
        choose(seat);sample("entry",0);
        for(int t=1;t<=14;++t){advance();now+=33;sample("gunner",t);}
    }
    choose(0);sample("retake",0);advance();sample("pilot",1);
}
