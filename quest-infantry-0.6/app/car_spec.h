#pragma once
#include "car_chassis.h"
#include "boat_spec.h"
#include "obf2/game/scene.h"
#include "obf2/core/path.h"
#include "obf2/server/collision_objects.h"
#include <functional>
#include <cstdio>
#include <stdexcept>

// BF2 stores the squared distance to the farthest bounds corner before taking its root.
inline float groundWheelCollisionRadius(obf2::Vec3f low,obf2::Vec3f high) {
    const double x=std::max(std::abs(low.x),std::abs(high.x));
    const double y=std::max(std::abs(low.y),std::abs(high.y));
    const double z=std::max(std::abs(low.z),std::abs(high.z));
    return std::sqrt(float(x*x+y*y+z*z));
}

inline questmap::TrackUvSettings wheelUvSettings(const obf2::game::ObjectTemplate& wheel){
    questmap::TrackUvSettings settings;
    auto index=[&](const char* key){
        const auto value=wheel.property(key);
        auto slot=value?value->asInt():std::optional<int>{};
        if(!slot || *slot<1 || *slot>7)throw std::runtime_error(wheel.name+" has an invalid UV palette slot");
        return *slot;
    };
    auto pair=[&](const char* key){
        std::array<float,2> result{};
        const auto text=wheel.text(key);
        char extra;
        if(std::sscanf(std::string(text).c_str(),"%f/%f%c",&result[0],&result[1],&extra)!=2)
            throw std::runtime_error(wheel.name+" lacks a UV pair for "+key);
        return result;
    };
    if(wheel.number("animatedUVTranslation").value_or(0)!=0){
        settings.translationIndex=index("animatedUVTranslationIndex");
        settings.size=pair("animatedUVTranslationSize");
        settings.limit=pair("animatedUVTranslationMax");
        settings.step=pair("animatedUVTranslationSpeed");
        settings.reverseTranslation=wheel.number("animatedUVTranslationReverse").value_or(0)!=0;
    }
    if(wheel.number("animatedUVRotation").value_or(0)!=0){
        settings.rotationIndex=index("animatedUVRotationIndex");
        settings.scale=pair("animatedUVRotationScale");
        settings.radius=wheel.number("animatedUVRotationRadius").value_or(0);
        if(settings.radius<=0)throw std::runtime_error(wheel.name+" has an invalid UV rotation radius");
        settings.reverseRotation=wheel.number("animatedUVRotationReverse").value_or(0)!=0;
    }
    return settings;
}

inline std::optional<CarChassisSpec> loadGroundCar(const obf2::game::Registry& registry,
        obf2::server::CollisionLibrary& library,const obf2::game::ObjectTemplate& root) {
    using namespace obf2;
    const auto model=normalizeAssetPath(root.name);
    const bool tracked=model=="rutnk_t90" || model=="tnk_type98" || model=="ustnk_m1a2" ||
                       model=="aav_tunguska" || model=="usaav_m6" || model=="aav_type95";
    size_t wheelCount=4;
    if(tracked)wheelCount=model=="ustnk_m1a2"?14:12;
    else if(model=="apc_wz551")wheelCount=6;
    else if(model=="usapc_lav25" || model=="apc_btr90")wheelCount=8;
    if(wheelCount==4 && model!="usjep_hmmwv" && model!="jep_vodnik" && model!="jeep_faav" && model!="jep_mec_paratrooper" && model!="jep_nanjing" && model!="jep_paratrooper")return std::nullopt;
    const auto* mesh=library.meshOf(root);
    if(!mesh)throw std::runtime_error("Missing ground vehicle collision mesh: "+root.name);
    auto number=[](const game::ObjectTemplate& obj,const std::string& key)->float {
        auto val=obj.number(key);
        if(!val)throw std::runtime_error(obj.name+" lacks "+key);
        return *val;
    };
    auto vec=[](const game::ObjectTemplate& object,const char* key,Vec3f fallback) {
        auto prop=object.property(key);
        if(!prop)return fallback;
        auto v=prop->asVec3();
        if(!v)throw std::runtime_error(object.name+" has invalid "+key);
        return Vec3f{v->x,v->y,v->z};
    };
    auto exterior=[&](size_t part){
        if(part>=mesh->parts.size())return static_cast<const mesh::CollisionLayer*>(nullptr);
        for(size_t g=0;g<mesh->parts[part].geometries.size();++g)
            if(auto layer=mesh->validLayer(part,g,mesh::ColType::Vehicle))return layer;
        return static_cast<const mesh::CollisionLayer*>(nullptr);
    };
    const auto* hull=exterior(0);
    if(!hull)throw std::runtime_error("Missing ground vehicle vehicle collision hull");
    CarChassisSpec car{};
    auto cv=[](auto v){return Vec3f{v.x,v.y,v.z};};
    car.hull={cv(hull->bounds.min),cv(hull->bounds.max)};
    for(const auto& v:hull->vertices)car.hullVertices.push_back(cv(v));
    car.collisionOffset=vec(root,"centerOfCollisionOffset",{});
    auto mapMaterial=[&](int local){
        // The stock .tweak overrides the placeholder mappings in the earlier .con.
        if(const auto* maps=root.propertyHistory("mapMaterial")){
            for(auto it=maps->rbegin();it!=maps->rend();++it){
                if(it->asInt(0)==local && it->asInt(2))return *it->asInt(2);
            }
        }
        throw std::runtime_error(root.name+" has an unmapped vehicle collision material");
    };
    if(hull->vertexMaterials.size()!=hull->vertices.size())throw std::runtime_error(root.name+" lacks body vertex materials");
    for(const auto local:hull->vertexMaterials)car.hullMaterials.push_back(mapMaterial(local));
    car.mass=number(root,"mass");
    car.drag=number(root,"drag");
    car.gravityModifier=number(root,"gravityModifier");
    car.dragModifier=vec(root,"dragModifier",{1.f,1.f,1.f});
    car.inertiaModifier=vec(root,"inertiaModifier",{1.f,1.f,1.f});
    const bool hasWaterEngine=std::any_of(root.children.begin(),root.children.end(),[&](const auto& child){
        const auto* component=registry.find(child.name);
        return component && normalizeAssetPath(component->text("setEngineType"))=="c_etship";
    });
    if(hasWaterEngine){
        car.waterParts=loadBoatParts(registry,root,false);
        car.centerOfMassOffset=vec(root,"centerOfMassOffset",{});
    }
    car.wheels.reserve(wheelCount);
    for(const auto& mount:root.children){
        const auto* engine=registry.find(mount.name);
        if(!engine || normalizeAssetPath(engine->text("setEngineType"))!=(tracked?"c_ettank":"c_etnewcar2"))continue;
        if(tracked) {
            const auto accel=vec(*engine,"setAcceleration",{});
            car.tracked=TrackedEngineSettings{number(*engine,"setDifferential"),number(*engine,"trackTurnAcceleration"),
                number(*engine,"trackTurnSpeed"),accel.x,accel.z};
            car.trackTorque=number(*engine,"setTorque");
        } else {
            const auto* ratios=engine->property("setGearRatios");
            if(!ratios || ratios->args.size()!=5)throw std::runtime_error("Missing ground vehicle gearbox curve");
            const auto* drive=engine->component("newCar2");
            if(!drive)throw std::runtime_error("Missing NewCar2 properties");
            auto n=[&](const std::string& key){
                auto it=drive->properties.find(normalizeAssetPath(key));
                if(it==drive->properties.end() || it->second.empty())throw std::runtime_error(engine->name+" lacks newCar2."+key);
                return it->second.back().asFloat().value();
            };
            car.gearbox={int(number(*engine,"setNumberOfGears")),number(*engine,"setGearUp"),
                number(*engine,"setGearChangeTime"),n("minRpm"),n("maxRpm"),{}};
            for(size_t i=0;i<5;++i)car.gearbox.authoredRatios[i]=ratios->asFloat(i).value();
            auto friction=[&](const std::string& prefix){return TireFriction{n(prefix+"FrictionMod"),n(prefix+"DriveFrictionMod"),
                n(prefix+"PeakAt"),n(prefix+"MinDynamicFriction"),n(prefix+"Scale")};};
            car.tire={number(*engine,"setTorque"),number(*engine,"setDifferential"),n("wheelInertia"),
                n("engineFeedbackMod"),n("brakeTorque"),n("engineBrakeTorque"),n("frictionTorque"),n("frictionMod"),
                n("slopeTorqueMod"),n("useClutchedTorque")!=0,friction("wheelLong"),friction("wheelLat")};
        }
        std::vector<CarWheelJoint> joints{{game::childTransform(mount),false}};
        std::function<void(const game::ObjectTemplate&,Mat4,float,float,float,int)> visit;
        visit=[&](const auto& object,Mat4 parent,float lower,float upper,float acceleration,int depth){
            if(depth>5)throw std::runtime_error("Invalid ground vehicle wheel hierarchy");
            for(const auto& child:object.children){
                const auto* item=registry.find(child.name);
                if(!item)continue;
                const auto basis=parent*game::childTransform(child);
                const auto classname=normalizeAssetPath(item->className);
                if(classname=="rotationalbundle" && normalizeAssetPath(item->text("setInputToYaw"))=="piyaw"){
                    joints.push_back({game::childTransform(child),true});
                    visit(*item,basis,vec(*item,"setMinRotation",{}).x,vec(*item,"setMaxRotation",{}).x,
                          vec(*item,"setAcceleration",{}).x,depth+1);
                    joints.pop_back();
                }else if(classname=="spring"){
                    const auto part=size_t(number(*item,"collisionPart"));
                    const auto* patch=exterior(part);
                    if(!patch||patch->vertices.empty()||car.wheels.size()>=CarChassis::maxWheels)throw std::runtime_error("Missing ground vehicle wheel contact patch");
                    const mesh::CollisionLayer* first=nullptr;
                    // PC collision radius scans geoms then valid LOD slots, taking the first available bound.
                    for(const auto& geom:mesh->parts[part].geometries){
                        for(int slot:geom.table)if(slot>=0&&size_t(slot)<geom.lods.size()&&geom.lods[slot]>=0){
                            first=&mesh->layers.at(geom.lods[slot]);break;
                        }
                        if(first)break;
                    }
                    const Vec3f lo=cv(first->bounds.min),hi=cv(first->bounds.max);
                    const float radius=groundWheelCollisionRadius(lo,hi);
                    if(patch->vertexMaterials.empty())throw std::runtime_error(root.name+" lacks spring vertex materials");
                    const auto sourceMaterial=patch->vertexMaterials.front();
                    if(std::any_of(patch->vertexMaterials.begin(),patch->vertexMaterials.end(),[&](auto m){return m!=sourceMaterial;}))
                        throw std::runtime_error(root.name+" has a mixed-material spring");
                    const int material=mapMaterial(sourceMaterial);
                    auto& wheel=car.wheels.emplace_back();
                    wheel={basis,radius,number(*item,"setStrength"),number(*item,"setDamping"),
                        lower,upper,acceleration,material,int(item->number("grip").value_or(2)),{}};
                    if(questmap::hasVerifiedTrackUvs(model))wheel.trackUv=wheelUvSettings(*item);
                    wheel.joints=joints;
                    wheel.joints.push_back({game::childTransform(child),false});
                    if(root.number("groundContactVolume").value_or(0)>0) {
                        for(const auto& effect:item->children) {
                            const auto* bundle=registry.find(effect.name);
                            if(!bundle || normalizeAssetPath(bundle->className)!="wheeleffectbundle")continue;
                            if(car.groundAudioRoleCount==car.groundAudioRoles.size())break;
                            if(const auto material=bundle->number("material"))
                                car.groundAudioRoles[car.groundAudioRoleCount++]={unsigned(car.wheels.size()-1),int(*material)};
                        }
                    }
                    for(const auto& vertex:patch->vertices)wheel.contactVertices.push_back(cv(vertex));
                }
            }
        };
        visit(*engine,game::childTransform(mount),0,0,0,0);
    }
    if(car.wheels.size()!=(wheelCount))throw std::runtime_error("Incomplete ground vehicle drive hierarchy");
    return car;
}

