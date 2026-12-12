#include "room_follow.h"

static void checkRoomFollow(const std::filesystem::path& data) {
    // Reference: r194 InfantryLocomotion.inl writes square-root packet axes.
    // The standalone engine consumes their values after the squared response.
    constexpr float halfPi=1.5707963268f;
    unsigned comparisons=0;
    for(float radius:{.08f,.18f,.50f}) for(float distance:{0.f,.08f,.18f,.25f,.8f,1.99f,2.f,2.1f})
        for(float speed:{.1f,3.f,5.8f,13.f}) for(int angle=0;angle<8;angle++) for(int view=0;view<4;view++){
            const float bearing=angle*halfPi*.5f,heading=view*halfPi;
            const float x=distance*std::sin(bearing),z=-distance*std::cos(bearing);
            const auto cmd=RoomStep::fromOffset(x,z,radius,heading,speed);
            const float length=std::hypot(x,z);
            const float pcSpeed=speed<.5f||speed>12.f?3.f:speed;
            const float amount=length>radius&&length<2?
                std::min(.7f,std::min(1.8f,(length-radius)*5.f)/pcSpeed):0.f;
            auto packet=[&](float axis){return std::copysign(std::sqrt(std::abs(axis*amount)),axis);};
            const float forward=packet(std::cos(bearing+heading)),strafe=packet(std::sin(bearing+heading));
            require(std::abs(cmd.forward-forward*std::abs(forward))<1e-5f &&
                    std::abs(cmd.strafe-strafe*std::abs(strafe))<1e-5f,"Room-scale PC movement axis mismatch");
            ++comparisons;
        }
    const auto cmd=RoomStep::fromOffset(.3f,0,.18f,0,5.8f);
    require(cmd.acceptedTravel(0,0)==0 && cmd.acceptedTravel(-.1f,0)==0 &&
            cmd.acceptedTravel(.4f,0)==0,"Blocked, reverse or teleport displacement advanced tracking origin");
    require(cmd.acceptedTravel(.03f,.04f)==1 && std::abs(cmd.acceptedTravel(.20f,0)-.6f)<1e-5f,
            "Room-scale wall slide or remaining travel cap differs from PC");

    std::ifstream scene(data/"karkand.bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing Karkand scene origin");
    Bf2World world;world.load(data.string(),origin);
    for(int hz:{72,90,120}){
        world.beginRound();std::string reason;
        require(world.roomFollowSpeed(0)==0,"Room-scale movement before deploy");
        for(const auto& flag:world.round().flags())
            if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason))break;
        const float speed=world.roomFollowSpeed(0);
        require(speed>0 && world.roomFollowSpeed(-2)==0,"Room-scale stance gate");
        const auto start=world.renderedFeet();
        float referenceX=0,referenceZ=0;
        double pcReferenceX=0,pcReferenceZ=0,peakEyeError=0;
        for(int frame=0;frame<3*hz;frame++){
            const float physicalX=std::min(.65f,1.f*frame/hz);
            const auto step=RoomStep::fromOffset(physicalX-referenceX,-referenceZ,.18f,halfPi,speed);
            const auto before=world.renderedFeet();
            world.advance(1.f/hz,step.forward,step.strafe,halfPi,false,false);
            const auto after=world.renderedFeet();const float dx=after.x-before.x,dz=after.z-before.z;
            const float scale=step.acceptedTravel(dx,dz);
            referenceX+=scale*dx;referenceZ+=scale*dz;
            // Independently apply r194's reference update to the observed body
            // displacement. Once the lean margin is reached, ordinary soldier
            // deceleration still moves the body and camera together.
            const double relativeX=physicalX-pcReferenceX,relativeZ=-pcReferenceZ;
            const double distance=std::hypot(relativeX,relativeZ),length=std::hypot(dx,dz);
            if(distance>.18 && distance<2 && length<.4 && relativeX*dx+relativeZ*dz>0){
                const double accepted=std::min(length,distance-.18);
                pcReferenceX+=dx*accepted/std::max(.00001,length);
                pcReferenceZ+=dz*accepted/std::max(.00001,length);
            }
            peakEyeError=std::max(peakEyeError,std::hypot(pcReferenceX-referenceX,pcReferenceZ-referenceZ));
        }
        const auto final=world.renderedFeet();
        require(std::abs(referenceX-(.65f-.18f))<.001f && peakEyeError<.0001,
                "Physical step or camera reference differs from PC policy");
        std::printf("ROOM FOLLOW KARKAND PASS hz=%d physical=0.65 lean=0.18 followed=%.5f bodyTravel=%.5f peakEyeError=%.8f\n",
                    hz,referenceX,final.x-start.x,peakEyeError);
    }
    std::printf("ROOM FOLLOW PASS %u original packet comparisons\n",comparisons);
}
