#pragma once
#include "obf2/core/math.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/mesh/skeleton.h"

// Store the capsule endpoints in BF2 model space alongside the visual pose.
// Both caches use the same animation samples and the same loop seam.
struct CollisionBone {
    std::string name;
    int index, material;
    obf2::Vec3f offset;
    float radius, length;
};
struct SoldierHitExport {
    std::string name;
    std::vector<CollisionBone> bones;
    std::vector<std::vector<obf2::Vec3f>> frames;
    std::array<float,3> cameraY{};

    SoldierHitExport(const obf2::game::Registry& registry,const obf2::mesh::Skeleton& rig,std::string soldier)
        : name(std::move(soldier)) {
        auto* definition=registry.find(name);
        auto* list=definition?definition->propertyHistory("setSkeletonCollisionBone"):nullptr;
        if(!list || list->empty())throw std::runtime_error("Missing collision bones for "+name);
        auto* camera=definition->propertyHistory("poseCameraPosition");
        std::array<bool,3> defined{};
        if(camera)for(const auto& property:*camera){
            auto pose=property.asInt();auto position=property.asVec3(1);
            if(pose && *pose>=0 && *pose<3 && position){cameraY[*pose]=position->y;defined[*pose]=true;}
        }
        if(!std::all_of(defined.begin(),defined.end(),[](bool b){return b;}) ||
           !(cameraY[0]>cameraY[1] && cameraY[1]>cameraY[2]))throw std::runtime_error("Missing pose camera heights for "+name);
        for(const auto& property:*list) {
            std::string boneName(property.value());
            auto material=property.asInt(1);
            auto offset=property.asVec3(2);
            auto radius=property.asFloat(3),length=property.asFloat(4);
            int index=rig.find(boneName);
            if(index<0 || !material || !offset || !radius || !length || !(*radius>0))
                throw std::runtime_error("Invalid collision bone "+name+"/"+boneName);
            CollisionBone value{boneName,index,*material,{offset->x,offset->y,offset->z},*radius,*length};
            auto existing=std::find_if(bones.begin(),bones.end(),[&](const auto& b){return b.index==index;});
            if(existing==bones.end())bones.push_back(value);
            else *existing=value; // Reopening the template sets this bone again.
        }
    }
    void sample(const std::vector<obf2::mesh::Mat4>& pose) {
        auto& frame=frames.emplace_back();
        for(const auto& bone:bones) {
            obf2::Mat4 transform;
            std::copy_n(pose.at(bone.index).m,16,transform.m);
            frame.push_back(obf2::transformPoint(transform,bone.offset));
            // In 3p_setup.ske the left knee is +Y from left_upperleg,
            // the right knee -Y. The template lengths use the opposite sign.
            frame.push_back(obf2::transformPoint(transform,bone.offset-obf2::Vec3f{0,bone.length,0}));
        }
    }
    void write(std::ostream& out,unsigned expectedFrames) const {
        text(out,name);for(float y:cameraY)put(out,y);put(out,uint32_t(bones.size()));
        for(const auto& bone:bones){text(out,bone.name);put(out,int32_t(bone.material));put(out,bone.radius);}
        if(frames.size()!=expectedFrames)throw std::runtime_error("Incomplete soldier hit poses");
        for(const auto& frame:frames){
            for(const auto& v:frame) {
                put(out,v.x);put(out,v.y);put(out,v.z);
            }
        }
    }
};
