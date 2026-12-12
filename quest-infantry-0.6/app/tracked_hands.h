#pragma once
#include "pcvr/palm_profiles.h"
#include "weapon_state.h"
#include "manual_reload.h"
#include "vr_settings_panel.h"
#include <array>
#include <cstring>
#include <xr_linear.h>

struct TrackedHands {
    using Mat = CleanVR::Mat;
    std::array<Mat,70> ready{};
    CleanVR::HandBinding binding,liveBinding;
    CleanVR::HandAimState aimHistory{};
    Mat rightPalm{},leftPalm{},liveRightPalm{},liveLeftPalm{};
    std::int64_t lastDisplayTime=0;
    unsigned lastPartJoint=54;
    bool supporting=false;
    static Mat native(const XrMatrix4x4f& m){
        Mat result;std::memcpy(&result,&m,sizeof(result));
        for(auto& row:result.m)row[2]=-row[2];
        return result;
    }
    static XrMatrix4x4f render(Mat m){
        for(auto& row:m.m)row[2]=-row[2];
        XrMatrix4x4f result;std::memcpy(&result,&m,sizeof(result));return result;
    }
    static Mat tracked(const XrPosef& p){
        return CleanVR::FromOpenXR({p.position.x,p.position.y,p.position.z},
            {p.orientation.x,p.orientation.y,p.orientation.z,p.orientation.w});
    }
    void bind(const XrMatrix4x4f* rest,unsigned lastUsedJoint=54){
        using namespace CleanVR;
        lastPartJoint=lastUsedJoint;
        for(int i=0;i<70;i++){
            ready[i]=native(rest[i]);
            // Unused BF2 weapon joints contain sentinel translations.
            if(unsigned(i)>lastPartJoint&&!Rigid(ready[i]))ready[i]=ready[54];
            if(!Rigid(ready[i]))throw std::runtime_error("Invalid BF2 ready-pose joint "+std::to_string(i));
        }
        // The importer gives us the settled native ready frame directly.
        binding.Update(ready.data(),1);binding.Update(ready.data(),101);binding.Update(ready.data(),201);
        for(unsigned ms=301;ms<=1101;ms+=100)binding.Update(ready.data(),ms);
        if(!binding.valid||!PalmBinding(ready.data(),33,rightPalm)||!PalmBinding(ready.data(),7,leftPalm))
            throw std::runtime_error("Invalid PCVR anatomical grip");
        reset();
    }
    void reset(){
        supporting=false;aimHistory={};liveBinding={};lastDisplayTime=0;
        liveRightPalm=rightPalm;liveLeftPalm=leftPalm;
    }
    bool apply(std::vector<XrMatrix4x4f>& joints,const XrPosef& head,const XrPosef& right,const XrPosef& aim,
               const XrPosef* left,float squeeze,const WeaponDefinition& item,bool armed,bool reloading,
               const VrPreferences& prefs,std::int64_t displayTime,QuestManualReload* manual=nullptr,const XrPosef* leftAim=nullptr,
               const XrPosef* rigWorld=nullptr){
        using namespace CleanVR;
        std::array<Mat,70> nativePose;
        for(size_t i=0;i<nativePose.size();++i){
            nativePose[i]=native(joints.at(i));
            if(!armed && i>=54)nativePose[i]=nativePose[1];
            else if(i>lastPartJoint && !Rigid(nativePose[i]))nativePose[i]=nativePose[54];
            if(!Rigid(nativePose[i]))return false;
        }
        if(displayTime>0){
            if(lastDisplayTime && (displayTime<lastDisplayTime || displayTime-lastDisplayTime>150000000)){
                supporting=false;aimHistory={};
            }
            lastDisplayTime=displayTime;
            const bool settled=liveBinding.rightReady;
            if(armed)liveBinding.Update(nativePose.data(),std::uint64_t(displayTime/1000000));
            if(!armed || !settled){
                Mat rp{},lp{};
                if(PalmBinding(nativePose.data(),33,rp) && PalmBinding(nativePose.data(),7,lp)){
                    liveRightPalm=rp;liveLeftPalm=lp;
                }
            }
        }
        // The native arm segments carry reference axes in the first-person rig.
        // Solve in that frame, then put the skin in the renderer's grip-local frame.
        const Mat body=rigWorld?tracked(*rigWorld):Mul(Inverse(Level(nativePose[0])),Level(tracked(head)));
        const Mat worldToBody=Inverse(body),rightWorld=tracked(right);
        const Mat rigToRight=Mul(body,Inverse(rightWorld));
        HandTargets t{};
        t.head=Mul(tracked(head),worldToBody);t.torso=LevelInRig(nativePose[0],body);
        t.rightValid=true;t.rightGrip=Mul(rightWorld,worldToBody);t.rightAim=Mul(tracked(aim),worldToBody);
        t.leftValid=left!=nullptr;t.leftGrip=left?Mul(tracked(*left),worldToBody):Identity();
        t.leftAim=leftAim?Mul(tracked(*leftAim),worldToBody):t.leftGrip;
        t.palmsValid=true;t.rightPalm=displayTime>0?liveRightPalm:rightPalm;
        t.leftPalm=displayTime>0?liveLeftPalm:leftPalm;t.wasSupporting=supporting;
        // The original timed reload animates the item while support still follows
        // the controller. Accepted manual part contacts release support below.
        t.supportPressed=left&&armed&&squeeze>(supporting?.35f:.65f);
        t.freeHands=!armed;auto grip=displayTime>0?liveBinding:binding;
        if(!armed){
            grip={};grip.valid=true;
            grip.right=Mul(nativePose[33],Inverse(nativePose[54]));
            grip.left=Mul(nativePose[7],Inverse(nativePose[54]));
        }
        struct SniperProfile{const char* weapon;const char* projectile;bool marker;};
        static constexpr SniperProfile profiles[]={
#include "pcvr/SniperCameraProfiles.inl"
        };
        t.virtualStock=prefs.virtualStock;t.aimSmoothing=prefs.aimSmoothing;
        t.sniperStabilization=prefs.sniperStabilization&&std::any_of(std::begin(profiles),std::end(profiles),[&](auto& p){return item.name==p.weapon;});
        t.sniperStability=prefs.sniperStability*.01f;t.frame=displayTime;t.time=displayTime;t.aimWeapon=reinterpret_cast<std::uintptr_t>(&item);
        auto carry=[&](const Mat& palm,const Mat& fromItem){
            t.freeHands=true;t.supportPressed=false;t.rightPalm=palm;grip.right=fromItem;grip.rightReady=true;
            if(displayTime>0){liveRightPalm=palm;liveBinding.right=fromItem;liveBinding.rightReady=true;}
        };
        if(armed)switch(item.kind){
            case ItemKind::Medkit:case ItemKind::Ammokit:carry(medkitWristFromPalm,medkitWristFromItem);break;
            case ItemKind::Grenade:carry(fragWristFromPalm,fragWristFromItem);break;
            case ItemKind::Smoke:carry(smokeWristFromPalm,smokeWristFromItem);break;
            case ItemKind::Knife:carry(knifeWristFromPalm,knifeWristFromItem);break;
            case ItemKind::C4:carry(c4ChargeWristFromPalm,c4ChargeWristFromItem);break;
            case ItemKind::Defibrillator:
                if(prefs.physicalDefib){
                    t.freeHands=true;t.supportPressed=false;t.virtualStock=false;
                    t.leftGrip=Mul(Yaw(.26179939f),t.leftGrip);t.rightGrip=Mul(Yaw(-.26179939f),t.rightGrip);
                }
                break;
            default:break;
        }
        std::array<Mat,70> solved;
        auto basis=nativePose;
        if(manual && armed){
            manual->prepareBasis(nativePose.data(),basis.data());
            manual->prepareTargets(t);
        }
        if(!SolveHands(basis.data(),grip,t,solved.data(),supporting,displayTime>0?&aimHistory:nullptr))return false;
        if(manual && armed && !t.freeHands)manual->adjustPose(t,nativePose.data(),basis.data(),solved.data(),supporting,grip.rightReady);
        if(armed&&left&&item.kind==ItemKind::Defibrillator&&prefs.physicalDefib)solved[55]=Mul(defibLeftFromWrist,solved[7]);
        // PCVR writes its IK result into the skeleton after the game samples the animation.
        for(int i=2;i<(armed?70:54);i++)joints[i]=render(Mul(solved[i],rigToRight));
        return true;
    }
};
