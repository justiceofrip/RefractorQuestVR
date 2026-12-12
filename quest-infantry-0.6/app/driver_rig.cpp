#include "driver_rig.h"
#include "vehicle_view.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
using namespace obf2;
using namespace obf2::game;

Mat4 pose(con::Vec3 position,con::Vec3 rotation) {
    return translation({position.x,position.y,position.z})*
           rotationYawPitchRoll(rotation.x,rotation.y,rotation.z);
}

std::optional<con::Vec3> vectorAt(const Property* property,size_t index=0) {
    auto v=property?property->asVec3(index):std::nullopt;
    if(v && std::isfinite(v->x) && std::isfinite(v->y) && std::isfinite(v->z))return v;
    return std::nullopt;
}

std::optional<con::Vec3> ikVector(const Component& ik,const char* key) {
    auto value=ik.properties.find(key);
    if(value==ik.properties.end() || value->second.empty())return std::nullopt;
    return vectorAt(&value->second.back());
}

std::string componentText(const ObjectTemplate& part,const char* name,const char* key){
    const auto* component=part.component(name);
    if(!component)return {};
    const auto entry=component->properties.find(key);
    if(entry==component->properties.end()||entry->second.empty()||entry->second.back().args.empty())return {};
    return normalizeAssetPath(entry->second.back().args.front());
}

void readWheel(DriverRig& rig,const ObjectTemplate& part,const Mat4& transform) {
    const auto* ik=part.component("ik");
    auto speed=vectorAt(part.property("setMaxSpeed"));
    if(!ik || !speed)return;
    const char* bindings[]{"setInputToYaw","setInputToPitch","setInputToRoll"};
    int axis=-1;
    for(int i=0;i<3;++i)if(normalizeAssetPath(part.text(bindings[i]))=="piyaw")axis=i;
    const float rates[]{speed->x,speed->y,speed->z};
    if(axis<0 || std::abs(rates[axis])<=.1f || std::abs(rates[axis])>720.f)return;

    auto left=ikVector(*ik,"positionleft"),right=ikVector(*ik,"positionright");
    auto leftRotation=ikVector(*ik,"rotationleft"),rightRotation=ikVector(*ik,"rotationright");
    if(!left || !right || !leftRotation || !rightRotation)return;
    Vec3f l{left->x,left->y,left->z},r{right->x,right->y,right->z};
    const float span=length(l-r);
    if(span<=.12f || span>=1.3f || length(l)>=2 || length(r)>=2)return;
    rig.inputAxis=axis;
    // The PCVR grip calibration uses the sign of the authored drive speed.
    rig.signedLockDegrees=std::copysign(axis==2?75.f:35.f,rates[axis]);
    rig.maxSpeed=rates[axis];
    auto axisValue=[&](const char* name)->std::optional<float>{
        auto value=vectorAt(part.property(name));
        if(!value)return std::nullopt;
        const float axes[]{value->x,value->y,value->z};
        return axes[axis];
    };
    rig.minRotation=axisValue("setMinRotation");
    rig.maxRotation=axisValue("setMaxRotation");
    rig.acceleration=axisValue("setAcceleration");
    if(const auto* reset=part.property("setAutomaticReset"))rig.automaticReset=reset->asBool();
    rig.wheelName=normalizeAssetPath(part.name);
    rig.wheelPart=int(part.number("geometryPart").value_or(-1));
    const char* regulators[]{"regulateYaw","regulatePitch","regulateRoll"};
    if(const auto value=part.text(regulators[axis]);!value.empty()){
        float gain,time;
        if(std::sscanf(std::string(value).c_str(),"%f/%f",&gain,&time)==2&&std::isfinite(gain)&&std::isfinite(time))
            rig.wheelRegulator={gain,time};
    }
    rig.wheel=transform;
    rig.hands={pose(*left,*leftRotation),pose(*right,*rightRotation)};
}

DriverRig::CockpitMesh cockpitMesh(const ObjectTemplate& object, DriverRig::CockpitMesh inherited) {
    auto read = [&](const char* key, int fallback) {
        const auto* property = object.property(key);
        const int value = property ? property->asInt().value_or(-1) : -1;
        return value < 0 ? fallback : value;
    };
    return {read("cockpitSubGeom", inherited.geometry), read("cockpitLod", inherited.lod)};
}

std::optional<AircraftOpticsAxis> readOpticsAxis(const ObjectTemplate& node,const Mat4& attachment,int i,bool automatic=false){
    const char* binding=i?"setInputToPitch":"setInputToYaw";
    if(normalizeAssetPath(node.text(binding))!=(i?"pimouselooky":"pimouselookx"))return {};
    if((node.number("setAutomaticReset").value_or(0)!=0)!=automatic || node.number("toggleMouseLook").value_or(0))return {};
    auto axis=[&](const char* key){
        const auto v=vectorAt(node.property(key)).value_or(con::Vec3{});
        return i?v.y:v.x;
    };
    AircraftOpticsAxis result{};
    result.rest=attachment;
    result.geometryPart=int(node.number("geometryPart").value_or(-1));
    result.speed=axis("setMaxSpeed");
    result.acceleration=axis("setAcceleration");
    result.minimum=axis("setMinRotation");
    result.maximum=axis("setMaxRotation");
    if(!result.speed || !result.acceleration || result.minimum>=result.maximum)return {};
    if(const auto p=vectorAt(node.property("setPivotPosition")))result.pivot={p->x,p->y,p->z};
    if(auto value=node.text(i?"regulatePitch":"regulateYaw");!value.empty()){
        auto& r=result.regulation;
        if(std::sscanf(std::string(value).c_str(),"%f/%f",&r[0],&r[1])!=2 || !std::isfinite(r[0]) || !std::isfinite(r[1]))return {};
    }
    return result;
}

struct OpticalMount { AircraftOpticsAxis yaw; Mat4 pitchAttachment; };

void readParts(DriverRig& rig,const Registry& registry,const ObjectTemplate& parent,
               const Mat4& parentPose,std::vector<const ObjectTemplate*>& ancestors,
               std::optional<AircraftOptics>* optics=nullptr,const OpticalMount* mount=nullptr) {
    for(const auto& child:parent.children){
        const auto* part=registry.find(child.name);
        if(!part || std::find(ancestors.begin(),ancestors.end(),part)!=ancestors.end())continue;
        const auto type=normalizeAssetPath(part->className);
        if(type=="playercontrolobject")continue;  // Another occupant owns this subtree.
        const Mat4 attachment=pose(child.position,child.rotation);
        const Mat4 local=parentPose*attachment;
        if(type=="genericfirearm"){
            auto input=componentText(*part,"fire","fireinput");
            rig.items.push_back({normalizeAssetPath(part->name),int(part->number("itemIndex").value_or(0)),
                                 input.empty()?"pifire":input,normalizeAssetPath(part->text("projectileTemplate")),
                                 componentText(*part,"target","targetsystem")});
        }
        if(!rig.aircraft && type=="rotationalbundle" && rig.wheelName.empty())readWheel(rig,*part,local);
        if(type=="camera" && !rig.camera && part->number("cameraId").value_or(0)==0){
            rig.camera=local;
            if(optics && normalizeAssetPath(parent.className)=="rotationalbundle"){
                if(mount){
                    auto pitch=readOpticsAxis(parent,mount->pitchAttachment,1);
                    auto cameraYaw=readOpticsAxis(*part,attachment,0,true);
                    auto cameraPitch=readOpticsAxis(*part,attachment,1,true);
                    if(pitch && cameraYaw && cameraPitch && cameraYaw->regulation==std::array<float,2>{}
                       && cameraPitch->regulation==std::array<float,2>{})
                        *optics=AircraftOptics{{mount->yaw,*pitch},std::array{*cameraYaw,*cameraPitch}};
                }else{
                    auto yaw=readOpticsAxis(parent,parentPose,0);
                    auto pitch=readOpticsAxis(*part,attachment,1);
                    if(yaw && pitch)*optics=AircraftOptics{{*yaw,*pitch}};
                }
            }
            rig.cockpit=cockpitMesh(*part,rig.cockpit);
        }
        if(type=="entrypoint"){
            auto radius=part->number("setEntryRadius");
            if(radius && std::isfinite(*radius) && *radius>0)rig.entries.push_back({local,*radius});
        }
        if(normalizeAssetPath(part->name).find("horn")!=std::string::npos)rig.horn=true;
        ancestors.push_back(part);
        std::optional<OpticalMount> nextMount;
        if(optics && type=="rotationalbundle" && normalizeAssetPath(parent.className)=="rotationalbundle")
            if(auto yaw=readOpticsAxis(parent,parentPose,0))nextMount=OpticalMount{*yaw,attachment};
        readParts(rig,registry,*part,local,ancestors,optics,nextMount?&*nextMount:nullptr);
        ancestors.pop_back();
    }
}

DriverRig::SeatExit readExit(const ObjectTemplate& node, const Mat4& seatInHull) {
    DriverRig::SeatExit exit;
    exit.seatInHull=seatInHull;
    const auto* location=node.property("setSoldierExitLocation");
    if(auto p=vectorAt(location))exit.primary=Vec3f{p->x,p->y,p->z};
    if(auto r=vectorAt(location,1))exit.rotation={r->x,r->y,r->z};
    if(auto p=vectorAt(node.property("altSoldierExitPosition")))exit.alternate=Vec3f{p->x,p->y,p->z};
    if(const auto* restricted=node.property("hasRestrictedExit"))exit.restricted=restricted->asBool().value_or(false);
    if(const auto* disabled=node.property("dontAllowExit"))exit.disabled=disabled->asBool().value_or(false);
    return exit;
}

void readCrew(DriverRig& rig,const Registry& registry,const ObjectTemplate& root,
              const Mat4& parentPose,std::vector<const ObjectTemplate*>& ancestors){
    for(const auto& child:root.children){
        const auto* node=registry.find(child.name);
        if(!node||std::find(ancestors.begin(),ancestors.end(),node)!=ancestors.end())continue;
        auto local=parentPose*pose(child.position,child.rotation);
        ancestors.push_back(node);
        if(normalizeAssetPath(node->className)=="playercontrolobject"){
            DriverRig view{};
            view.cockpit=cockpitMesh(*node,{});
            std::optional<AircraftOptics> optics;
            readParts(view,registry,*node,local,ancestors,rig.aircraft?&optics:nullptr);
            DriverRig::CrewPosition seat{normalizeAssetPath(node->name),view.camera};
            seat.usesDriverCockpit=rig.aircraft && view.camera && view.cockpit==rig.cockpit;
            seat.aimedSeat=pcvrAimedSeat(seat.name);
            if(seat.aimedSeat)seat.optics=optics;
            seat.pitchOnlyAim=pcvrSeatRole(seat.name)==VehicleRole::PitchAimed;
            seat.landLookSeat=!rig.aircraft&&!seat.aimedSeat&&pcvrLandLookSeat(seat.name);
            seat.items=std::move(view.items);
            const auto* body=node->property("seatInformation");
            if(body && normalizeAssetPath(body->value())==seat.name){
                auto offset=vectorAt(body,1),angle=vectorAt(body,2);
                if(offset && angle)seat.soldierAnchor=local*pose(*offset,*angle);
            }
            seat.exit=readExit(*node,local);
            rig.passengers.push_back(seat);
        }
        readCrew(rig,registry,*node,local,ancestors);
        ancestors.pop_back();
    }
}
}

std::optional<DriverRig> loadDriverRig(const obf2::game::Registry& registry,std::string_view name) {
    const auto* root=registry.find(name);
    if(!root || obf2::normalizeAssetPath(root->className)!="playercontrolobject")return std::nullopt;
    DriverRig rig{};
    rig.cockpit=cockpitMesh(*root,{});
    const auto role=pcvrSeatRole(normalizeAssetPath(name));
    rig.pitchOnlyAim=role==VehicleRole::PitchAimed;
    rig.aimedSeat=role==VehicleRole::Aimed || rig.pitchOnlyAim;
    const auto category=obf2::normalizeAssetPath(root->text("vehicleCategory"));
    rig.aircraft=category=="vcair" || category=="vchelicopter";
    rig.landLookSeat=!rig.aircraft&&!rig.aimedSeat&&pcvrLandLookSeat(normalizeAssetPath(name));
    std::vector<const obf2::game::ObjectTemplate*> ancestors{root};
    readParts(rig,registry,*root,obf2::Mat4::identity(),ancestors);
    rig.exit=readExit(*root,obf2::Mat4::identity());
    if(rig.wheelName.empty() && (!rig.camera || !rig.exit.primary || rig.entries.empty()))return std::nullopt;
    readCrew(rig,registry,*root,obf2::Mat4::identity(),ancestors);
    return rig;
}

std::optional<obf2::Vec3f> DriverRig::SeatExit::candidate(const SeatExit& root,
        const obf2::Mat4& hull, int index) const {
    if(disabled || index<0 || index>=(restricted?4:1))return {};
    auto point=(index<2?primary:alternate).value_or(obf2::Vec3f{});
    auto frame=hull*seatInHull;
    if(restricted && obf2::dot(point,point)==0) {
        // The original fourth fallback mirrors the root primary, even though
        // the fourth seat-local candidate uses the alternate.
        point=(index==2?root.alternate:root.primary).value_or(obf2::Vec3f{});
        if(obf2::dot(point,point)==0)return {};
        frame=hull;
    }
    if(index==1 || index==3)point.x=-point.x;
    point=obf2::transformPoint(frame,point);
    if(restricted)point.y+=.5f;
    return point;
}

float DriverRig::SeatExit::heading(const obf2::Mat4& hull) const {
    const auto facing=hull*obf2::rotationYawPitchRoll(rotation.x,0,0);
    const auto forward=obf2::transformDirection(facing,{0,0,1});
    return -std::atan2(forward.x,forward.z);
}

obf2::Mat4 DriverRig::handInHull(std::size_t hand,float wheelDegrees) const {
    if(minRotation)wheelDegrees=std::max(*minRotation,wheelDegrees);
    if(maxRotation)wheelDegrees=std::min(*maxRotation,wheelDegrees);
    return wheel*wheelRotation(wheelDegrees)*hands.at(hand);
}
