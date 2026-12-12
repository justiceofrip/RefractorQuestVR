#pragma once
#include "helicopter_drive.h"
#include "aircraft_mount.h"
#include "jet_wings.h"
#include "grounded_helicopter.h"
#include "rotor_phase.h"
#include "obf2/game/scene.h"
#include <stdexcept>
#include <string_view>
#include <vector>

enum class RotorInput {None,Pitch,Roll,Yaw,Throttle};
inline RotorInput rotorInput(std::string_view name){
    const auto key=obf2::normalizeAssetPath(name);
    if(key=="pipitch")return RotorInput::Pitch;
    if(key=="piroll")return RotorInput::Roll;
    if(key=="piyaw")return RotorInput::Yaw;
    if(key=="pithrottle")return RotorInput::Throttle;
    return RotorInput::None;
}

// Rotor engine governors and drive gimbals use the established helicopter control update.
struct RotorRotationControl {
    float pitch=0, rate=0;
    void advance(const WingActuator& spec,float input) {
        if(spec.acceleration==0)return;
        constexpr float step=1.f/30.f;
        const float increment=std::abs(spec.acceleration)*step;
        const float signedInput=spec.acceleration<0?-input:input;
        if(spec.autoReset){
            pitch+=std::clamp(signedInput*spec.maximum-pitch,-increment,increment);
        }else{
            rate+=std::clamp(signedInput*spec.maxRate-rate,-increment,increment);
            pitch+=rate*step;
        }
        pitch=std::clamp(pitch,spec.minimum,spec.maximum);
    }
};

struct HelicopterMotor {
    std::string name;
    HelicopterDriveSpec drive;
    WingActuator governor;
    RotorInput input=RotorInput::None;
    float defaultPitch=0,maximumPitch=20,slew=0,verticalThreshold=0,relaxSpeed=0;
    bool relax=false;
    RotorRotationControl roll{};
    float rpm=0,load=0,blade=0;

    void advanceControls(bool powered,float inputValue,float vertical){
        constexpr float seconds=1.f/30.f,radians=std::numbers::pi_v<float>/180.f;
        const float sign=governor.acceleration>0?1.f:-1.f;
        roll.advance(governor,powered?sign:0.f);
        if(!powered){rpm=0;blade=0;return;}
        const bool relaxing=relax && inputValue<.07f && std::abs(vertical)<verticalThreshold;
        const float target=relaxing?0.f:
            (defaultPitch+std::clamp(inputValue*sign,-1.f,1.f)*(maximumPitch-defaultPitch))*radians;
        const float speed=(relaxing?relaxSpeed:slew)*radians*seconds;
        blade=speed>0?blade+std::clamp(target-blade,-speed,speed):target;
        // The stock passive root engine has no roll range and zero differential.
        // Its original x87 engine clamps the zero-range result to its upper RPM.
        rpm=governor.maximum>0?std::clamp(float(rpm+.05f*(double(roll.pitch/governor.maximum)-load-.5*double(rpm))),-1.f,1.2f):1.2f;
        if(std::abs(rpm)<.01f)rpm=0;
    }
};

struct HelicopterDriveJoint {
    int parent=-1;
    obf2::Mat4 attachment=obf2::Mat4::identity(),pose=obf2::Mat4::identity();
    obf2::Mat4 localPose=obf2::Mat4::identity();
    WingActuator pitch,roll;
    RotorRotationControl pitchControl{},rollControl{};
    RotorInput pitchInput=RotorInput::None,rollInput=RotorInput::None;
    std::optional<HelicopterMotor> motor;
};

struct HelicopterRotorGeometry {
    std::size_t motor;
    float solidSpeed,blurSpeed,changeLodAt,tolerance;
    RotorPhase phase{};
};

struct HelicopterRig {
    std::vector<HelicopterRotorGeometry> visualRotors;
    std::vector<HelicopterDriveJoint> joints;
    void advance(const AircraftBody& hull,obf2::Vec3f centerOffset,bool pilot,
                 float throttle,JetPilotAxes axes,float ceiling,float waterHeight,AirframeAcceleration& forces) {
        using namespace obf2;
        auto input=[&](RotorInput action){
            if(!pilot)return 0.f;
            switch(action){
                case RotorInput::Pitch:return axes.pitch;
                case RotorInput::Roll:return axes.roll;
                case RotorInput::Yaw:return axes.yaw;
                case RotorInput::Throttle:return throttle;
                default:return 0.f;
            }
        };
        const auto world=translation(hull.position)*hull.orientation;
        const auto up=transformDirection(world,{0,1,0});
        for(auto& joint:joints){
            const auto& parent=joint.parent<0?world:joints[joint.parent].pose;
            joint.pitchControl.advance(joint.pitch,input(joint.pitchInput));
            joint.rollControl.advance(joint.roll,input(joint.rollInput));
            const auto motion=rotationYawPitchRoll(0,joint.pitchControl.pitch,joint.rollControl.pitch);
            const auto relative=composeAircraftMount(joint.attachment,motion);
            joint.pose=composeAircraftMount(parent,relative);
            const auto localParent=joint.parent<0?Mat4::identity():joints[joint.parent].localPose;
            joint.localPose=composeAircraftMount(localParent,relative);
            if(!joint.motor)continue;
            auto& motor=*joint.motor;
            motor.advanceControls(pilot,input(motor.input),hull.velocity.y);
            const auto at=transformPoint(joint.pose,{});
            if(at.y<waterHeight){motor.rpm=0;motor.load=0;continue;}
            motor.load=applyHelicopterDrive(motor.drive,hull,at,transformDirection(joint.pose,{0,0,1}),up,
                                           centerOffset,motor.rpm,motor.blade,ceiling,forces);
        }
        for(auto& rotor:visualRotors){
            const auto& motor=*joints[rotor.motor].motor;
            rotor.phase.advance(pilot,motor.roll.pitch,motor.rpm,rotor.solidSpeed,rotor.blurSpeed,
                                rotor.changeLodAt,rotor.tolerance);
        }
    }
};

inline HelicopterRig loadHelicopterRig(const obf2::game::Registry& registry,const obf2::game::ObjectTemplate& root){
    using namespace obf2;
    HelicopterRig rig;
    if(!groundedHelicopterTemplate(root.name) || normalizeAssetPath(root.text("vehicleCategory"))!="vchelicopter")return rig;
    auto collect=[&](auto&& self,const game::ObjectTemplate& node,int parent,unsigned depth)->void{
        if(depth>16)throw std::runtime_error("Cyclic helicopter drive mount");
        for(const auto& link:node.children){
            const auto* obj=registry.find(link.name);
            if(!obj)continue;
            const auto kind=normalizeAssetPath(obj->className);
            const bool engine=kind=="engine" && normalizeAssetPath(obj->text("setEngineType"))=="c_ethelicopter";
            if(!engine && kind!="rotationalbundle")continue;
            auto get=[&](const char* key,float fallback){return obj->number(key).value_or(fallback);};
            auto axis=[&](const char* key,bool roll){
                const auto* p=obj->property(key);
                if(p)if(const auto v=p->asVec3())return roll?v->z:v->y;
                return 0.f;
            };
            auto settings=[&](bool roll){return WingActuator{axis("setMinRotation",roll),axis("setMaxRotation",roll),
                axis("setMaxSpeed",roll),axis("setAcceleration",roll),get("setAutomaticReset",0)!=0};};
            const auto index=rig.joints.size();
            HelicopterDriveJoint joint;
            joint.attachment=game::childTransform(link);joint.parent=parent;
            if(engine){
                auto& motor=joint.motor.emplace();
                motor.name=normalizeAssetPath(link.name);
                auto& drive=motor.drive;
                drive.referenceSpeed=get("noPropellerEffectAtSpeed",100);
                drive.differential=get("setDifferential",10);
                drive.torque=get("setTorque",60);
                drive.perpendicularSpeed=get("noEffectAtPerpSpeed",10000);
                drive.horizontalGain=get("horizontalSpeedMagnifier",1);
                drive.windmill=get("spinWhenNoEngineInAir",0);
                drive.dampingAngle=get("horizontalDampAngle",-1);
                drive.dampingAngleFactor=get("horizontalDampAngleFactor",1);
                drive.dampingSpeed=get("dampHorizontalVel",0);
                drive.dampingFactor=get("dampHorizontalVelFactor",0);
                drive.pureRotation=get("pureRotational",0)!=0;
                motor.governor=settings(true);motor.input=rotorInput(obj->text("setInputToRoll"));
                motor.defaultPitch=get("defaultAngleOfAttack",0);motor.maximumPitch=get("maxAngleOfAttack",20);
                motor.slew=get("attackSpeed",0);motor.relax=get("decreaseAngleToZero",0)!=0;
                motor.verticalThreshold=get("decreaseAngleToZeroVerticalVel",0);
                motor.relaxSpeed=get("decreaseAngleToZeroSpeed",0);
                if(!(drive.torque>0 && drive.referenceSpeed>0 && drive.perpendicularSpeed>0))
                    throw std::runtime_error("Invalid helicopter drive settings");
            }else{
                joint.pitch=settings(false);joint.roll=settings(true);
                joint.pitchInput=rotorInput(obj->text("setInputToPitch"));
                joint.rollInput=rotorInput(obj->text("setInputToRoll"));
            }
            rig.joints.push_back(joint);
            if(!engine){
                self(self,*obj,int(index),depth+1);
                if(rig.joints.size()==index+1)rig.joints.pop_back();
            }
        }
    };
    collect(collect,root,-1,0);
    for(const auto& link:root.children){
        const auto* rotor=registry.find(link.name);
        if(!rotor || normalizeAssetPath(rotor->className)!="rotor")continue;
        const auto engine=normalizeAssetPath(rotor->text("engineName"));
        auto motor=std::find_if(rig.joints.begin(),rig.joints.end(),[&](const auto& joint){
            return joint.motor && joint.motor->name==engine;
        });
        if(motor==rig.joints.end())continue;
        rig.visualRotors.push_back({std::size_t(motor-rig.joints.begin()),rotor->number("rotationSpeedMod").value(),
            rotor->number("rotationSpeedModBlur").value(),rotor->number("changeLodAt").value(),rotor->number("tolerance").value()});
    }
    return rig;
}
