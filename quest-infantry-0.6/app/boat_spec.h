#pragma once
#include "boat_chassis.h"
#include "jet_wings.h"
#include "obf2/game/scene.h"
#include "obf2/server/collision_objects.h"
#include <cstdio>
#include <stdexcept>

inline float boatNumber(const obf2::game::ObjectTemplate& item,const char* name) {
    const auto value=item.number(name);
    if(!value)throw std::runtime_error(item.name+" lacks "+name);
    return *value;
}
inline obf2::Vec3f boatVector(const obf2::game::ObjectTemplate& item,const char* name,obf2::Vec3f fallback) {
    const auto* prop=item.property(name);
    if(!prop)return fallback;
    const auto value=prop->asVec3();
    if(!value)throw std::runtime_error(item.name+" has invalid "+name);
    return {value->x,value->y,value->z};
}

inline std::vector<BoatPart> loadBoatParts(const obf2::game::Registry& registry,
        const obf2::game::ObjectTemplate& root,bool includeWheel){
    using namespace obf2;
    const auto wings=loadJetWings(registry,root);
    std::vector<BoatPart> parts;
    for(const auto& link:root.children){
        const auto* item=registry.find(link.name);
        if(!item)continue;
        BoatPart part{};
        const auto kind=normalizeAssetPath(item->className);
        if(kind=="floatingbundle"){
            part.kind=BoatPartType::Float;
            part.floater={item->number("setHullHeight").value_or(1.f),boatNumber(*item,"setFloatMinLift"),boatNumber(*item,"setFloatMaxLift")};
        } else if(kind=="wing"){
            auto it=std::find_if(wings.begin(),wings.end(),[&](const auto& w){return w.name==normalizeAssetPath(link.name);});
            if(it==wings.end())throw std::runtime_error(item->name+" lacks a pressure surface");
            part.kind=BoatPartType::Wing;
            part.wing=it->mount;
        } else if(kind=="engine" || kind=="rotationalbundle"){
            const game::ObjectTemplate* motor=nullptr;
            part.engine.attachment=Mat4::identity();
            if(normalizeAssetPath(item->text("setEngineType"))=="c_etship")motor=item;
            else if(kind=="rotationalbundle"){
                for(const auto& sub:item->children){
                    const auto* child=registry.find(sub.name);
                    if(child && normalizeAssetPath(child->text("setEngineType"))=="c_etship"){
                        motor=child;
                        part.engine.attachment=game::childTransform(sub);
                        break;
                    }
                }
            }
            if(motor){
                part.kind=BoatPartType::Outboard;
                part.engine.lowerLimit=boatVector(*motor,"setMinRotation",{}).z;
                part.engine.upperLimit=boatVector(*motor,"setMaxRotation",{}).z;
                part.engine.acceleration=boatVector(*motor,"setAcceleration",{}).z;
                part.engine.referenceSpeed=motor->number("noPropellerEffectAtSpeed").value_or(100.f);
                part.engine.differential=boatNumber(*motor,"setDifferential");
                part.engine.torque=boatNumber(*motor,"setTorque");
            } else if(includeWheel && normalizeAssetPath(item->text("setInputToRoll"))=="piyaw")part.kind=BoatPartType::Wheel;
            else continue;
        } else continue;
        part.attachment=game::childTransform(link);
        part.geometryPart=int(item->number("geometryPart").value_or(-1));
        const char* command[]={"setInputToYaw","setInputToPitch","setInputToRoll"};
        const char* regulator[]={"regulateYaw","regulatePitch","regulateRoll"};
        for(int axis=0;axis<3;++axis){
            if(normalizeAssetPath(item->text(command[axis]))!="piyaw")continue;
            auto& rig=part.steering.emplace();
            rig.wheel=part.attachment;rig.inputAxis=axis;
            auto component=[&](const char* name){
                auto v=boatVector(*item,name,{});
                return axis==0?v.x:axis==1?v.y:v.z;
            };
            rig.minRotation=component("setMinRotation");rig.maxRotation=component("setMaxRotation");
            rig.acceleration=component("setAcceleration");
            if(auto r=item->text(regulator[axis]);!r.empty()){
                if(std::sscanf(std::string(r).c_str(),"%f/%f",&rig.wheelRegulator[0],&rig.wheelRegulator[1])!=2)
                    throw std::runtime_error(item->name+" has an invalid steering regulator");
            }
            break;
        }
        parts.push_back(std::move(part));
    }
    return parts;
}
inline std::optional<BoatSpec> loadBoat(const obf2::game::Registry& registry,
        obf2::server::CollisionLibrary& library,const obf2::game::ObjectTemplate& root){
    using namespace obf2;
    if(normalizeAssetPath(root.name)!="boat_rib")return {};
    const auto* mesh=library.meshOf(root);
    const mesh::CollisionLayer* hull=nullptr;
    if(mesh && !mesh->parts.empty())
        for(size_t g=0;g<mesh->parts[0].geometries.size()&&!hull;++g)
            hull=mesh->validLayer(0,g,mesh::ColType::Vehicle);
    if(!hull || hull->vertices.empty() || hull->vertices.size()!=hull->vertexMaterials.size())
        throw std::runtime_error("Missing RIB hull collision vertices");
    auto cv=[](auto v){return Vec3f{v.x,v.y,v.z};};
    BoatSpec spec{};
    spec.hull={cv(hull->bounds.min),cv(hull->bounds.max)};
    for(auto p:hull->vertices)spec.hullVertices.push_back(cv(p));
    for(auto local:hull->vertexMaterials){
        std::optional<int> id;
        if(auto history=root.propertyHistory("mapMaterial"))
            for(auto it=history->rbegin();it!=history->rend() && !id;++it)
                if(it->asInt(0)==local)id=it->asInt(2);
        if(!id)throw std::runtime_error("Missing RIB hull material mapping");
        spec.hullMaterials.push_back(*id);
    }
    spec.collisionOffset=boatVector(root,"centerOfCollisionOffset",{});
    spec.centerOfMassOffset=boatVector(root,"centerOfMassOffset",{});
    spec.inertiaModifier=boatVector(root,"inertiaModifier",{1,1,1});
    spec.dragModifier=boatVector(root,"dragModifier",{1,1,1});
    spec.mass=boatNumber(root,"mass");spec.drag=boatNumber(root,"drag");
    spec.gravityModifier=root.number("gravityModifier").value_or(1.f);
    spec.parts=loadBoatParts(registry,root,true);
    if(std::none_of(spec.parts.begin(),spec.parts.end(),[](const BoatPart& p){return p.kind==BoatPartType::Outboard;}))
        throw std::runtime_error("Missing RIB outboard engine");
    return spec;
}
