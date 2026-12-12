#include "manual_reload.h"
#include "weapon_state.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string_view>

using namespace CleanVR;
namespace {
// Authored BF2 mesh coordinates and native animation wrist/finger contacts.
#include "pcvr/ReloadProfiles.inl"
#include "pcvr/ReloadContacts.inl"
#include "pcvr/MagazineGuideProfiles.inl"
static_assert(std::size(reloadWeapons)==std::size(reloadContacts));

enum class PartPhase { Installed, Removed, Ejecting, AtWaist, InHand };

const ReloadWeaponProfile* detachableMagazine(const WeaponDefinition& item){
    // These selectable models use the ordinary detachable-magazine sequence in r194.
    // Belt, loose-round and bolt-action profiles have separate PC interaction states.
    constexpr std::string_view supported[]={
#include "pcvr/DetachableMagazineModels.inl"
    };
    if(std::find(std::begin(supported),std::end(supported),item.name)==std::end(supported))return nullptr;
    return FindReloadWeapon(item.name.c_str());
}

Mat waistPart(const HandTargets& target, Vec meshCenter){
    Mat pouch=target.torso;
    SetPosition(pouch,Position(target.head));
    const Vec center=Point({-.20f,-.42f,.12f},pouch);
    SetPosition(pouch,Sub(center,Direction(meshCenter,pouch)));
    return pouch;
}
}

struct QuestManualReload::State {
    WeaponState* owner=nullptr;
    const ReloadWeaponProfile* profilePtr=nullptr;
    int model=-1;
    std::uint64_t origin=0,ejectTick=0;
    std::int64_t sample=0,processed=-1;
    PartPhase phase=PartPhase::Installed;
    Mat heldFromGrip{},ejected{},socketLocal{};
    Vec ejectDirection{};
    std::array<Mat,54> handRest{};
    bool captured=false,grab=false,lastGrab=false,eject=false,waitRelease=true;
    bool refill=false,replaceSame=false;
    bool removalSoundPlayed=false,completedThisFrame=false;
    Feedback feedback{};
    bool inRange=false;
    std::uint64_t feedbackTick=0;
    int previousAmmo=0,previousReserves=0;
    bool guideEnabled=true,magazineGuided=false,magazineGuideSeated=false;
    float magazineGuideBlend=0,magazineSeatBlend=0;
    std::uint64_t magazineGuideTick=0;
#include "pcvr/MagazineGuide.inl"

    void clearGuide(){
        magazineGuided=magazineGuideSeated=false;
        magazineGuideBlend=magazineSeatBlend=0;
        magazineGuideTick=0;
    }
    void near(bool inside,std::uint64_t now){
        if(inside&&!inRange&&now-feedbackTick>500){
            feedback.strength=.18f;feedback.milliseconds=25;feedbackTick=now;
        }
        inRange=inside;
    }
};

QuestManualReload::QuestManualReload():state(std::make_unique<State>()){}
QuestManualReload::~QuestManualReload()=default;
void QuestManualReload::cancel(){*state=State{};}
bool QuestManualReload::ownsReload()const{return state->profilePtr!=nullptr;}
bool QuestManualReload::blocksFire()const{return ownsReload()&&(state->phase!=PartPhase::Installed||state->completedThisFrame);}
QuestManualReload::Feedback QuestManualReload::takeFeedback(){
    Feedback feedback=state->feedback;state->feedback={};return feedback;
}
bool QuestManualReload::takeRefill(int& ammo,int& reserves){
    if(!state->refill)return false;
    ammo=state->previousAmmo;reserves=state->previousReserves;state->refill=false;
    return true;
}
void QuestManualReload::beginFrame(WeaponState& weapon,std::uint64_t origin,std::int64_t time,
                                   bool enabled,bool guide,bool grab,bool eject){
    auto& s=*state;
    if(!enabled||time<=0||weapon.reloadRemaining>0){cancel();return;}
    if(s.owner!=&weapon||s.model!=weapon.definition.model||s.origin!=origin||
       time<s.sample||(s.sample&&time-s.sample>150000000)){
        cancel();s.owner=&weapon;s.model=weapon.definition.model;s.origin=origin;
        s.profilePtr=detachableMagazine(weapon.definition);
    }
    if(!grab)s.waitRelease=false;
    if(time!=s.sample)s.completedThisFrame=false;
    s.sample=time;s.grab=grab&&!s.waitRelease;s.eject=eject;s.guideEnabled=guide;
    if(!guide)s.clearGuide();
}
void QuestManualReload::prepareTargets(HandTargets& target)const{
    if(state->phase!=PartPhase::Installed)target.supportPressed=false;
}
void QuestManualReload::prepareBasis(const Mat native[70],Mat basis[70])const{
    if(blocksFire()&&state->captured)
        for(int i=2;i<54;++i)basis[i]=Mul(state->handRest[i],native[1]);
}
void QuestManualReload::adjustPose(const HandTargets& target,const Mat native[70],
                                   const Mat basis[70],Mat solved[70],bool,bool itemGripSettled){
    auto& s=*state;
    if(!s.profilePtr)return;
    if(!target.leftValid||!target.rightValid){cancel();return;}
    const auto& p=*s.profilePtr;
    const auto now=std::uint64_t(s.sample/1000000);
    const bool advance=s.processed!=s.sample;
    const bool press=advance&&s.grab&&!s.lastGrab;
    const bool release=advance&&!s.grab&&s.lastGrab;
    if(advance){s.lastGrab=s.grab;s.processed=s.sample;}
    if(s.phase==PartPhase::Installed&&itemGripSettled){
        const Mat relative=Mul(native[p.magazineBone],Inverse(native[54]));
        const Mat handle=p.handleBone?Mul(native[p.handleBone],Inverse(native[54])):Identity();
        if(Near(relative,p.magazineInstalled,.025f,.025f)&&Near(handle,p.handleInstalled,.025f,.025f)){
            s.socketLocal=relative;s.captured=true;
            const Mat inv=Inverse(native[1]);
            for(int i=2;i<54;++i)s.handRest[i]=Mul(native[i],inv);
        }
    }
    if(!s.captured)return;
    const Mat socket=Mul(s.socketLocal,solved[54]);
    const Vec seat=Point(p.magazineCenter,socket),palm=Position(target.leftGrip);
    const Mat pouch=waistPart(target,p.magazineCenter);
    const auto& contact=reloadContacts[p.soundIndex].magazine;
    const bool isPistol=p.pistol||(p.soundIndex>=35&&p.soundIndex<=40);
    const bool canReplace=s.owner->ammo<s.owner->definition.capacity&&s.owner->spareMagazines!=0;
    const auto startingPhase=s.phase;
    Mat displayed=socket;
    switch(s.phase){
    case PartPhase::Installed:
        if(advance&&canReplace&&!isPistol)s.near(Length(Sub(palm,seat))<.12f,now);
        if(advance&&isPistol&&s.eject){
            s.ejected=socket;s.ejectTick=now;s.ejectDirection=Scale(Row(solved[54],1),-1);
            s.phase=PartPhase::Ejecting;s.replaceSame=!canReplace;
            s.feedback={Cue::Remove,.5f,55};
        }else if(press&&!isPistol&&canReplace&&Length(Sub(palm,seat))<.14f){
            s.heldFromGrip=Mul(socket,Inverse(target.leftGrip));s.phase=PartPhase::Removed;
            s.replaceSame=false;
            s.removalSoundPlayed=false;s.feedback={Cue::None,.4f,50};
        }else return;
        s.previousAmmo=s.owner->ammo;s.previousReserves=s.owner->spareMagazines;
        break;
    case PartPhase::Ejecting:
        if(advance&&now-s.ejectTick>=220)s.phase=PartPhase::AtWaist;
        break;
    case PartPhase::Removed:{
        displayed=Mul(s.heldFromGrip,target.leftGrip);
        const float distance=Length(Sub(Point(p.magazineCenter,displayed),seat));
        if(advance&&distance>.025f&&!s.removalSoundPlayed){
            s.feedback.cue=Cue::Remove;s.removalSoundPlayed=true;
        }
        if(release){
            s.phase=distance>=.10f?PartPhase::AtWaist:PartPhase::Installed;
            if(s.phase==PartPhase::AtWaist){s.feedback.strength=.45f;s.feedback.milliseconds=55;}
            else if(s.removalSoundPlayed)s.feedback.cue=Cue::Insert;
        }
        break;
    }
    case PartPhase::AtWaist:
        if(advance)s.near(Length(Sub(palm,Point(p.magazineCenter,pouch)))<.16f,now);
        if(press&&Length(Sub(palm,Point(p.magazineCenter,pouch)))<.19f){
            const Mat part=Mul(Inverse(contact[0]),solved[7]);
            if(Rigid(part)){
                s.heldFromGrip=Mul(part,Inverse(target.leftGrip));s.clearGuide();
                s.phase=PartPhase::InHand;
                s.feedback={Cue::None,.5f,60};
            }
        }
        break;
    case PartPhase::InHand:
        break;
    }
    if(s.phase==PartPhase::Ejecting){
        const float t=std::min(.22f,float(now-s.ejectTick)*.001f);
        displayed=s.ejected;
        SetPosition(displayed,Add(Position(displayed),Add(Scale(s.ejectDirection,t*.8f),Vec{0,-4.9f*t*t,0})));
    }else if(s.phase==PartPhase::InHand){
        const Mat raw=Mul(s.heldFromGrip,target.leftGrip);
        const auto guide=s.GuideReloadMagazine(raw,socket,solved[54],now,advance,s.grab);
        displayed=guide.pose;
        const float distance=Length(Sub(Point(p.magazineCenter,raw),seat));
        const bool aligned=Dot(Row(raw,1),Row(socket,1))>.6f&&Dot(Row(raw,2),Row(socket,2))>.4f;
        const bool guidedSeat=s.AssistedMagazineSeat(guide)||(guide.guided&&guide.side<.09f&&
            ((guide.seated&&guide.depth>=-.14f&&guide.depth<.045f)||
             (guide.depth>=-.035f&&guide.depth<.045f)));
        const bool seated=guide.enabled?(guidedSeat||(distance<.055f&&aligned)):(distance<.11f&&aligned);
        if(advance)s.near(seated,now);
        if(release){
            if(seated){
                s.refill=!s.replaceSame;s.phase=PartPhase::Installed;s.completedThisFrame=true;
                s.feedback={Cue::Insert,.65f,90};
            }else{
                s.phase=PartPhase::AtWaist;s.feedback={Cue::None,.15f,35};
            }
            s.clearGuide();
        }
    }
    if(s.phase==PartPhase::Installed)displayed=socket;
    if(s.phase==PartPhase::AtWaist)displayed=pouch;
    if(s.phase!=startingPhase)s.inRange=false;
    solved[p.magazineBone]=displayed;
    if(s.grab&&(s.phase==PartPhase::Removed||s.phase==PartPhase::InHand)){
        Mat fingers[21];
        for(int i=0;i<21;++i)fingers[i]=Mul(contact[i],displayed);
        SolveLeftContact(basis,target,fingers,solved);
    }
}
