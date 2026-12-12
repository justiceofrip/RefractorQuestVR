#include "car_audio_stream.h"
#include "mono_region_voice.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

CarAudioStream::Placement CarAudioStream::place(const CarEngineSoundPose& pose, obf2::Vec3f listener, obf2::Vec3f right,
                                                obf2::Vec3f sourceVelocity, std::optional<obf2::Vec3f> listenerVelocity) {
    // The game zeros a source vector if any component reaches 300 m/s.
    // It limits the listener's total speed before sending it to OpenAL.
    auto finite=[](obf2::Vec3f v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); };
    if (!finite(sourceVelocity) || std::max({std::abs(sourceVelocity.x),std::abs(sourceVelocity.y),std::abs(sourceVelocity.z)})>=300.f)
        sourceVelocity={};
    if (listenerVelocity) {
        if (!finite(*listenerVelocity)) listenerVelocity.reset();
        else if (const float speed=obf2::length(*listenerVelocity);speed>300.f)
            *listenerVelocity=*listenerVelocity*(300.f/speed);
    }
    auto locate=[&](obf2::Vec3f hullOffset,obf2::Vec3f velocity) {
        const auto delta=obf2::transformPoint(pose.worldFromHull,hullOffset)-listener;
        const float distance=obf2::length(delta);
        CarEngineVoiceMix::Placement placement{distance,distance>0.f ? obf2::dot(delta,right)/distance : 0.f};
        if (listenerVelocity && distance>0.f) {
            const auto direction=delta*(1.f/distance);
            constexpr float speedOfSound=343.3f;
            const float source=speedOfSound+obf2::dot(velocity,direction);
            const float ear=speedOfSound+obf2::dot(*listenerVelocity,direction);
            placement.doppler=ear/std::max(source,std::numeric_limits<float>::epsilon());
        }
        return placement;
    };
    Placement result{};
    for(std::size_t i=0;i<result.size();++i){
        const auto& layer=pose.bank->layers[i];
        auto& placement=result[i];
        placement=locate(layer.position,sourceVelocity);
        if(layer.coneInner>=360.f || placement.distance<=0.f)continue;
        const auto forward=obf2::transformDirection(pose.worldFromHull,layer.coneDirection);
        const auto length=obf2::length(forward);
        if(length<=0.f)continue;
        const auto toEar=listener-obf2::transformPoint(pose.worldFromHull,layer.position);
        const float cosine=std::clamp(obf2::dot(toEar,forward)/(placement.distance*length),-1.f,1.f);
        const float angle=std::acos(cosine)*(180.f/std::numbers::pi_v<float>);
        // Generic Software compares its source-to-listener angle directly to the original angle fields.
        if(angle>layer.coneInner){
            const float amount=angle>=layer.coneOuter?1.f:(angle-layer.coneInner)/(layer.coneOuter-layer.coneInner);
            placement.coneGain=1.f+(layer.coneOuterGain-1.f)*amount;
        }
    }
    // The PC ground-contact provider gives OpenAL the hull origin and zero source velocity.
    result.ground=locate({}, {});
    return result;
}

void CarAudioStream::tick(const CarEngineRecordings& bank,const GroundDriveAudioTick& step,
                          const Placement& placement,std::minstd_rand& takes) {
    // The original audio controller receives -2 when an object ID is unavailable.
    const CarEngineSoundInput input{step.engine.signedRpm,step.engine.clutch,obf2::length(step.velocity),
                                    float(step.simulationSeconds),step.engine.gear,-2,step.engine.inputActive};
    tick(bank,step.spawner,step.engine.powered,input,placement,takes,step.ground);
}

void CarAudioStream::mute() {
    if (selected) generation.fetch_add(1, std::memory_order_release);
    selected.reset();
    producerPowered = false;
    control = {};
}

void CarAudioStream::tick(const CarEngineRecordings& bank, std::size_t vehicle, bool powered,
                          const CarEngineSoundInput& input, const Placement& placement, std::minstd_rand& takes, GroundSoundTick ground) {
    if (selected != vehicle) { mute(); selected = vehicle; }
    if (powered && !producerPowered) control = {};
    const auto levels = powered ? control.advance(input,random) : CarEngineSoundLevels{};
    producerPowered = powered;
    int take = -1;
    const auto& shifts = bank.layers[CarEngineRecordings::Shift].takes;
    if (levels.playShift && !shifts.empty())
        take = std::uniform_int_distribution<int>(0,int(shifts.size())-1)(takes);
    enqueue(bank,placement,levels,take,powered,ground);
}

void CarAudioStream::legacyEngineTick(const CarEngineRecordings& bank,std::size_t source,bool powered,float envelope,const Placement& placement) {
    if(selected!=source){mute();selected=source;}
    // Stock conventional engine slots use unity for both RPM layer gains.
    enqueue(bank,placement,{envelope,1.f,1.f,false},-1,powered,{});
}

void CarAudioStream::enqueue(const CarEngineRecordings& bank,const Placement& placement,CarEngineSoundLevels levels,
                             int take,bool powered,GroundSoundTick ground) {
    const unsigned w=write.load(std::memory_order_relaxed);
    if (w - read.load(std::memory_order_acquire) >= queue.size()) {
        // A suspended stream may be several seconds behind. Discard the old
        // playback generation and resume from subsequent live simulation.
        generation.fetch_add(1, std::memory_order_release);
        return;
    }
    queue[w % queue.size()] = {&bank,levels,placement,generation.load(std::memory_order_relaxed),take,powered,ground};
    write.store(w+1,std::memory_order_release);
}

void CarAudioStream::consume(const Tick& next) {
    if (next.powered && !playingPowered) voices.start(*next.bank,true);
    if (!next.powered && playingPowered) voices.release(*next.bank);
    if (next.take>=0) voices.playShift(*next.bank,std::size_t(next.take));
    voices.placement=next.placement;
    if(current.ground.recording!=next.ground.recording)groundFrame=0;
    current=next;
    playingPowered=next.powered;
}

void CarAudioStream::mix(std::span<float> stereo, int rate) {
    if (rate<30) return;
    const auto newestGeneration=generation.load(std::memory_order_acquire);
    if (playingGeneration!=newestGeneration) {
        voices.stop();current={};playingPowered=false;remaining=0;fractionalFrames=0;
        playingGeneration=newestGeneration;
    }
    unsigned r=read.load(std::memory_order_relaxed);
    const unsigned w=write.load(std::memory_order_acquire);
    std::size_t at=0;
    while(at<stereo.size()/2) {
        if(!remaining) {
            while(r!=w && std::int32_t(queue[r%queue.size()].generation-playingGeneration)<0) ++r;
            if(r!=w && queue[r%queue.size()].generation==playingGeneration) {
                consume(queue[r++%queue.size()]);
                fractionalFrames+=rate;
                remaining=fractionalFrames/30;
                fractionalFrames%=30;
            }
        }
        const auto count=remaining ? std::min<std::size_t>(remaining,stereo.size()/2-at) : stereo.size()/2-at;
        auto output=stereo.subspan(at*2,count*2);
        if(current.bank)voices.mix(*current.bank,current.levels,output,rate);
        if(const auto* ground=current.ground.recording){
            const auto& p=current.placement.ground;
            const auto& clip=ground->clip;
            const float level=current.ground.level;
            const float volume=soundEnvelopeAt(ground->volume,level)*clip.volume*clip.gainAt(p.distance);
            const double hz=double(clip.rate)*clip.pitch*soundEnvelopeAt(ground->pitch,level)*p.doppler;
            bool active=true;
            mixMonoRegion(clip,groundFrame,active,true,std::min(hz,176400.)/rate,volume,p.pan,output);
        }
        if(remaining)remaining-=int(count);
        at+=count;
    }
    read.store(r,std::memory_order_release);
}
