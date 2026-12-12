#pragma once
#include "driver_rig.h"
#include "ground_driver_pose.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/session/remote_world.h"

static int replayDriverGrips(const DriverRig& rig){
    using namespace CleanVR;
    const auto wheel=driverWheelGeometry(rig,0);
    int frames=0;
    for(int mask:{1,2,3}){
        GroundDriverInput input;
        std::array<GroundDriverHand,2> hands{};
        for(int h=0;h<2;++h)hands[h]={true,0,0,wheel.contact[h]};
        input.sample(&wheel,hands,1,1,true,true,false,0,0,false,false,1);
        for(int h=0;h<2;++h)if(mask&(1<<h))hands[h].squeeze=1;
        auto start=input.sample(&wheel,hands,1,1,true,true,false,0,0,false,false,12);
        for(int h=0;h<2;++h)if(start.grabbed[h]!=bool(mask&(1<<h)))
            throw std::runtime_error("Authored grip contact failed on "+rig.wheelName);
        for(int i=0;i<180;++i){
            const float angle=.3f*std::sin(i*.04f);
            const auto hull=obf2::translation({32.f+i*.03f,2.f,-8.f})*obf2::rotationYawPitchRoll(i*.4f,8,-17);
            const auto invHull=Inverse(driverPoseMatrix(hull));
            for(int h=0;h<2;++h){
                const auto spoke=Sub(wheel.contact[h],wheel.center);
                const auto offset=Scale(wheel.axis,Dot(spoke,wheel.axis));
                auto turned=Add(offset,Add(Scale(Sub(spoke,offset),std::cos(angle)),Scale(Cross(wheel.axis,spoke),std::sin(angle))));
                const auto hand=Add(wheel.center,turned);
                const auto tracked=obf2::transformPoint(hull,{hand.x,hand.y,hand.z});
                hands[h].hullPosition=Point({tracked.x,tracked.y,tracked.z},invHull);
            }
            const auto out=input.sample(&wheel,hands,1,1,true,true,false,0,0,false,false,22+11*i);
            if(std::abs(out.steer-angle/wheel.lockRadians)>.00015f)
                throw std::runtime_error("Moving hull changed grip steering on "+rig.wheelName);
            ++frames;
        }
    }
    return frames;
}

void replaySteeringWheel(const DriverRig& rig);

static void printDriverRigs(const std::filesystem::path& data,std::string_view wheelModel={}){
    obf2::FileSystem files;
    std::string error;
    if(!files.mountArchive(data/"Objects_server.zip","Objects",&error))throw std::runtime_error(error);
    const auto booster=data/"Booster_server.zip";
    if(std::filesystem::exists(booster)&&!files.mountArchive(booster,"Objects",&error))throw std::runtime_error(error);
    auto registry=obf2::session::buildRegistry(files);
    if(!wheelModel.empty()){
        const auto rig=loadDriverRig(registry,wheelModel);
        if(!rig || !rig->minRotation || !rig->maxRotation || !rig->acceleration ||
           !rig->automaticReset.value_or(false) || rig->wheelPart<0)
            throw std::runtime_error("Missing native steering part for "+std::string(wheelModel));
        replaySteeringWheel(*rig);
        return;
    }
    for(const auto* root:registry.all()){
        auto rig=loadDriverRig(registry,root->name);
        if(!rig)continue;
        const auto name=obf2::normalizeAssetPath(root->name);
        if(rig->camera&&rig->exit.primary&&!rig->entries.empty()){
            std::printf("DRIVERDEF %s",name.c_str());
            for(float v:rig->camera->m)std::printf(" %.8f",v);
            std::putchar('\n');
            for(const auto& item:rig->items)
                std::printf("DRIVERITEM %s %s %d %s %s %s\n",name.c_str(),item.name.c_str(),item.itemIndex,
                            item.input.c_str(),item.projectile.empty()?"-":item.projectile.c_str(),
                            item.targetSystem.empty()?"-":item.targetSystem.c_str());
        }
        if(rig->aircraft && rig->camera){
            std::printf("PILOTDEF %s %zu",name.c_str(),rig->entries.size());
            for(float v:rig->camera->m)std::printf(" %.8f",v);
            std::putchar('\n');
        }
        if(rig->wheelName.empty())continue;
        std::printf("RIGINPUT %s %d\n",name.c_str(),replayDriverGrips(*rig));
        std::printf("RIG %s %s %d %.1f %d\n",name.c_str(),rig->wheelName.c_str(),
                    rig->inputAxis,rig->signedLockDegrees,int(rig->horn));
        auto printPose=[&](const char* tag,const obf2::Mat4& matrix,float radius=0){
            std::printf("RIGPOSE %s %s %.6f",name.c_str(),tag,radius);
            for(float v:matrix.m)std::printf(" %.8f",v);
            std::putchar('\n');
        };
        printPose("wheel",rig->wheel);
        printPose("left",rig->handInHull(0,0));
        printPose("right",rig->handInHull(1,0));
        require(rig->minRotation && rig->maxRotation && rig->acceleration && rig->automaticReset,
                "Missing authored steering travel in original vehicle");
        std::printf("RIGTRAVEL %s %.6f %.6f %.6f %.6f %d\n",name.c_str(),
                    *rig->minRotation,*rig->maxRotation,rig->maxSpeed,*rig->acceleration,int(*rig->automaticReset));
        for(size_t i=0;i<2;i++){
            printPose(i?"rightLower":"leftLower",rig->handInHull(i,*rig->minRotation-1.f));
            printPose(i?"rightUpper":"leftUpper",rig->handInHull(i,*rig->maxRotation+1.f));
        }
        if(rig->camera)printPose("camera",*rig->camera);
        if(rig->exit.primary){
            const auto& r=rig->exit.rotation;
            printPose("exit",obf2::translation(*rig->exit.primary)*obf2::rotationYawPitchRoll(r.x,r.y,r.z));
        }
        if(rig->exit.alternate)printPose("alternateExit",obf2::translation(*rig->exit.alternate));
        for(const auto& entry:rig->entries)printPose("entry",entry.pose,entry.radius);
    }
}
