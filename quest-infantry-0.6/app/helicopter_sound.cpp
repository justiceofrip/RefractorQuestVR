#include "helicopter_sound.h"
#include "obf2/core/path.h"
#include "obf2/game/scene.h"
#include <numbers>

namespace {
using namespace obf2;
using namespace obf2::game;

void findEngines(FileSystem& files,const Registry& registry,const VehicleSoundTweaks& tweaks,
                 const ObjectTemplate& node, Mat4 mount,std::vector<HelicopterSoundEngine>& output,unsigned depth) {
    if(depth>32)throw std::runtime_error("Cyclic helicopter attachment");
    if(node.className=="Engine") {
        auto recordings=CarEngineRecordings::load(files,registry,node,tweaks,CarEngineRecordings::Style::Helicopter);
        if(!recordings)return;
        const auto input=normalizeAssetPath(node.text("setInputToRoll"));
        const auto* max=node.property("setMaxRotation");
        const auto* acc=node.property("setAcceleration");
        if((input!="pithrottle" && input!="piyaw") || !max || !acc)return;
        const auto range=max->asVec3(),ramp=acc->asVec3();
        if(!range || !ramp || !(range->z>0 && ramp->z>0))return;
        auto& engine=output.emplace_back();
        engine.bank=std::move(*recordings);
        engine.name=normalizeAssetPath(node.name);
        engine.mount=mount;
        engine.maximumRoll=range->z;
        engine.rollAcceleration=ramp->z;
        engine.defaultAngle=node.number("defaultAngleOfAttack").value_or(0);
        engine.maximumAngle=node.number("maxAngleOfAttack").value_or(20);
        engine.angleSpeed=node.number("attackSpeed").value_or(0);
        engine.relax=node.number("decreaseAngleToZero").value_or(0)!=0;
        engine.relaxSpeed=node.number("decreaseAngleToZeroSpeed").value_or(0);
        engine.verticalThreshold=node.number("decreaseAngleToZeroVerticalVel").value_or(0);
        engine.yaw=input=="piyaw";
        if(const auto* config=node.component("Audio")){
            const auto flag=config->properties.find("transformationrelativeroot");
            engine.rootRelative=flag!=config->properties.end() && !flag->second.empty() &&
                                flag->second.back().asFloat()==1.f;
        }
        return;
    }
    for(const auto& link:node.children){
        const auto* child=registry.find(link.name);
        if(!child || child->className=="PlayerControlObject")continue;
        findEngines(files,registry,tweaks,*child,mount*childTransform(link),output,depth+1);
    }
}
float bladeLevel(float angle) {
    const float value=(.5f+std::clamp(2.f*angle,-.5f,.5f))*(1.f/1.2f);
    return value<.0001f?0.f:value;
}
}

float HelicopterSoundState::step(const HelicopterSoundEngine& engine,float input,float vertical,bool power) {
    constexpr float radians=std::numbers::pi_v<float>/180.f;
    constexpr float tick=1.f/30.f;
    if(!power){
        angle=0;
        roll=std::max(0.f,roll-engine.rollAcceleration*tick);
        return 0.f;
    }
    roll=std::min(engine.maximumRoll,roll+engine.rollAcceleration*tick);
    const bool relax=engine.relax && input<.07f && std::abs(vertical)<engine.verticalThreshold;
    const float target=relax?0.f:(engine.defaultAngle+std::clamp(input,-1.f,1.f)*(engine.maximumAngle-engine.defaultAngle))*radians;
    const float rate=relax?engine.relaxSpeed:engine.angleSpeed;
    if(rate>0){
        float amount=rate*radians*tick;
        angle+=std::clamp(target-angle,-amount,amount);
    }else angle=target;
    return bladeLevel(angle);
}

void HelicopterSoundBank::add(obf2::FileSystem& files,const obf2::game::Registry& registry,const VehicleSoundTweaks& tweaks,
                              std::size_t spawner,std::string vehicle) {
    vehicle=obf2::normalizeAssetPath(vehicle);
    const auto* root=registry.find(vehicle);
    if(!root || obf2::normalizeAssetPath(root->text("vehicleCategory"))!="vchelicopter")return;
    auto [found,inserted]=engines.try_emplace(vehicle);
    if(inserted)findEngines(files,registry,tweaks,*root,obf2::Mat4::identity(),found->second,0);
    if(found->second.empty())return;
    if(std::none_of(sites.begin(),sites.end(),[&](const Site& s){return s.spawner==spawner && s.vehicle==vehicle;}))
        sites.push_back({spawner,std::move(vehicle)});
}

void HelicopterAudio::configure(const HelicopterSoundBank* bank) {
    sources.clear();
    elapsedSeconds=0;
    if(!bank)return;
    for(const auto& site:bank->sites)for(const auto& engine:bank->engines.at(site.vehicle)){
        auto source=std::make_unique<Source>();
        source->site=&site;source->definition=&engine;
        sources.push_back(std::move(source));
    }
}
void HelicopterAudio::mute() {
    for(const auto& source:sources){
        source->stream.mute();source->started=false;
    }
}
void HelicopterAudio::tick(const AircraftSoundTick& tick,obf2::Vec3f listener,obf2::Vec3f right,
                           std::optional<obf2::Vec3f> listenerVelocity) {
    if(!tick.bladeRadians)return;
    for(auto& source:sources){
        const auto& site=*source->site;
        const auto& engine=*source->definition;
        if(tick.spawner!=site.spawner || tick.vehicle!=site.vehicle || tick.engine!=engine.name)continue;
        source->drivenByPhysics=true;
        if(!tick.powered && !source->started)return;
        source->started=true;
        const auto& pose=engine.rootRelative?tick.hull:tick.enginePose;
        const auto placement=CarAudioStream::place({&engine.bank,pose},listener,right,tick.velocity,listenerVelocity);
        source->stream.legacyEngineTick(engine.bank,site.spawner,tick.powered,
                                        tick.powered?bladeLevel(*tick.bladeRadians):0.f,placement);
        return;
    }
}

void HelicopterAudio::advance(float elapsed,const std::vector<RoundAsset>& assets,std::optional<std::size_t> pilot,
                             float throttle,float yaw,obf2::Vec3f listener,obf2::Vec3f right,
                             std::optional<obf2::Vec3f> listenerVelocity) {
    if(!std::isfinite(elapsed)||elapsed<0)return;
    constexpr double tick=1./30;
    elapsedSeconds+=elapsed;
    while(elapsedSeconds>=tick) {
        elapsedSeconds-=tick;
        for(const auto& source:sources) {
            const auto& site=*source->site;
            const auto found=std::find_if(assets.begin(),assets.end(),[&](const RoundAsset& obj){
                return obj.spawner==site.spawner && obj.templateName==site.vehicle;
            });
            if(found==assets.end()){
                if(source->started){source->stream.mute();source->started=false;}
                source->state={};source->drivenByPhysics=false;continue;
            }
            if(source->drivenByPhysics)continue;
            const bool powered=pilot && *pilot==std::size_t(found-assets.begin());
            if(!powered && !source->started)continue;
            const auto& engine=*source->definition;
            // A helicopter without a simulated motor uses its original parked sound response.
            const float level=source->state.step(engine,engine.yaw?yaw:throttle,0.f,powered);
            source->started=true;
            auto basis=found->transform();
            if(!engine.rootRelative)basis=basis*engine.mount*obf2::rotationYawPitchRoll(0,0,source->state.roll);
            const auto placement=CarAudioStream::place({&engine.bank,basis},listener,right,{},listenerVelocity);
            source->stream.helicopterTick(engine.bank,site.spawner,powered,level,placement);
        }
    }
}
void HelicopterAudio::mix(std::span<float> output,int rate) {
    for(const auto& source:sources)source->stream.mix(output,rate);
}
