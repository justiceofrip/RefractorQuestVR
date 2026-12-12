#pragma once
#include "jet_landing_gear.h"
#include "grounded_helicopter.h"
#include "obf2/game/scene.h"
#include "obf2/core/path.h"
#include <vector>

enum class JetGearKind { LandingGear, Steering, Wheel, Fixed };
struct JetGearJoint {
    std::string name;
    JetGearKind kind;
    int parent,geometryPart;
    obf2::Mat4 attachment,inverseRest;
    JetLandingGearSettings settings;
};

inline obf2::Mat4 inverseJetJoint(const obf2::Mat4& m) {
    auto axes=obf2::Mat4::identity();
    for(int c=0;c<3;++c)for(int r=0;r<3;++r)axes.m[c*4+r]=m.m[r*4+c];
    return axes*obf2::translation({-m.m[12],-m.m[13],-m.m[14]});
}

inline std::vector<JetGearJoint> loadJetGearJoints(const obf2::game::Registry& registry,
                                                  const obf2::game::ObjectTemplate& hull){
    using namespace obf2;
    std::vector<JetGearJoint> joints;
    auto walk=[&](auto&& self,const game::ObjectTemplate& obj,int parent,const Mat4& rest,unsigned depth)->void {
        if(depth>16)return;
        for(const auto& mount:obj.children){
            const auto* child=registry.find(mount.name);
            if(!child)continue;
            const auto kind=normalizeAssetPath(child->className);
            if(parent<0 && kind!="landinggear" && !(kind=="spring" && groundedHelicopterTemplate(hull.name)))continue;
            if(kind!="landinggear" && kind!="rotationalbundle" && kind!="spring" && kind!="simpleobject")continue;
            const auto jointType=kind=="landinggear"?JetGearKind::LandingGear:
                kind=="rotationalbundle" && normalizeAssetPath(child->text("setInputToYaw"))=="piyaw"?JetGearKind::Steering:
                kind=="spring"?JetGearKind::Wheel:JetGearKind::Fixed;
            const auto local=game::childTransform(mount);
            const auto restPose=rest*local;
            JetGearJoint joint{normalizeAssetPath(child->name),jointType,parent,
                int(child->number("geometryPart").value_or(-1)),local,inverseJetJoint(restPose),{}};
            auto& settings=joint.settings;
            auto number=[&](const char* key,float fallback){return child->number(key).value_or(fallback);};
            settings.downHeight=number("setGearDownHeight",30);settings.upHeight=number("setGearUpHeight",20);
            settings.downSpeed=number("setGearDownSpeed",60);settings.upSpeed=number("setGearUpSpeed",70);
            settings.downDelay=number("setGearDownDelay",0);settings.upDelay=number("setGearUpDelay",0);
            settings.inverted=number("invertGear",0)!=0;
            auto vector=[&](const char* key){
                std::array<float,3> result{};
                if(const auto* prop=child->property(key))
                    if(const auto v=prop->asVec3())result={v->x,v->y,v->z};
                return result;
            };
            const auto low=vector("setMinRotation"),high=vector("setMaxRotation"),
                       rate=vector("setMaxSpeed"),accel=vector("setAcceleration");
            for(int i=0;i<3;++i)
                settings.axes[i]={low[i],high[i],rate[i],accel[i],number("setAutomaticReset",0)!=0};
            const int current=int(joints.size());
            joints.push_back(joint);
            self(self,*child,current,restPose,depth+1);
        }
    };
    walk(walk,hull,-1,Mat4::identity(),0);
    return joints;
}

struct JetGearJointState {
    JetLandingGearMotion movement;
    obf2::Mat4 relativePose=obf2::Mat4::identity();
    obf2::Mat4 worldPose=obf2::Mat4::identity();
    obf2::Mat4 pose=obf2::Mat4::identity();
};
