#include "vehicle_horn.h"
#include "mono_region_voice.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>

void VehicleHornBank::load(obf2::FileSystem& files, const obf2::game::Registry& registry,const VehicleSoundTweaks& tweaks) {
    VehicleHornBank next;
    const auto* horn=registry.find("Car_horn");
    if (horn && horn->className=="GenericFireArm") {
        const auto key=obf2::normalizeAssetPath(horn->name);
        const std::array<std::string,3> names{"s_"+key+"_fire1p","s_"+key+"_fire1p_outdoor","s_"+key+"_fire3p"};
        for (const auto& child:horn->children) {
            const auto found=std::find(names.begin(),names.end(),obf2::normalizeAssetPath(child.name));
            if (found==names.end()) continue;
            const auto* sound=registry.find(child.name);
            if (!sound || sound->className!="Sound" || sound->number("loopCount")!=0.f ||
                sound->number("stopType")!=2.f || sound->number("pan").value_or(.5f)!=.5f ||
                !files.exists(obf2::normalizeAssetPath(sound->text("soundFilename")))) continue;
            auto bank=loadVoiceBank(files,*sound,tweaks.forSound(sound->name));
            if (bank.clips.size()==1 && bank.clips[0].channels==1 && bank.clips[0].sustainRegion)
                next.clips[found-names.begin()]=std::move(bank.clips[0]);
        }
        for (const auto* pco:registry.all()) {
            if (pco->className!="PlayerControlObject") continue;
            for (const auto& child:pco->children) {
                if (obf2::normalizeAssetPath(child.name)!=key) continue;
                next.seats.emplace(obf2::normalizeAssetPath(pco->name),
                                   obf2::Vec3f{child.position.x,child.position.y,child.position.z});
                break;
            }
        }
    }
    *this=std::move(next);
}

const PcmClip* VehicleHornBank::recording(View view) const {
    const auto& clip=clips[std::size_t(view)];
    return clip ? &*clip : nullptr;
}

std::optional<obf2::Vec3f> VehicleHornBank::mount(const RoundAsset& asset,int seat) const {
    if (!asset.driver || seat<0 || std::size_t(seat)>asset.driver->passengers.size()) return {};
    const auto& rig=*asset.driver;
    const auto& name=seat ? rig.passengers[seat-1].name : asset.templateName;
    const auto found=seats.find(obf2::normalizeAssetPath(name));
    if (found==seats.end()) return {};
    const auto& placement=seat ? rig.passengers[seat-1].exit.seatInHull : rig.exit.seatInHull;
    return obf2::transformPoint(asset.transform()*placement,found->second);
}

void VehicleHornAudio::publish(const PcmClip* clip,std::size_t vehicle,bool held,float distance,
                               float pan,std::uint64_t milliseconds) {
    held=clip && held;
    // DefaultSoundComp selects the role once at the native Play event.
    if (held && posted.held && posted.vehicle==vehicle) clip=posted.clip;
    if (!held && !posted.held && (!posted.clip || milliseconds>=releaseUntil)) return;
    Event next=posted;
    if (held) { next.clip=clip; next.vehicle=vehicle; }
    if (clip && next.vehicle==vehicle && next.clip->spatial) {
        next.distance=distance;
        next.pan=pan;
    } else if (!next.clip->spatial) {
        next.distance=next.pan=0.f;
    }
    next.held=held;
    next.milliseconds=milliseconds;
    if (posted.held==held && posted.clip==next.clip && posted.vehicle==next.vehicle &&
        posted.distance==next.distance && posted.pan==next.pan) return;
    if (!held && posted.held) {
        const auto& last=*posted.clip;
        const auto frames=last.samples.size()-last.sustainRegion->end;
        releaseUntil=milliseconds+std::uint64_t(std::ceil(1000.*frames/(last.rate*last.pitch)));
    }
    const auto w=written.load(std::memory_order_relaxed);
    if (w-read.load(std::memory_order_acquire)>=queue.size()) { mute(); return; }
    next.generation=generation.load(std::memory_order_relaxed);
    queue[w%queue.size()]=next;
    written.store(w+1,std::memory_order_release);
    posted=next;
}

void VehicleHornAudio::drive(const VehicleHornBank& bank,const RoundAsset* vehicle,int seat,
                             bool inhibited,bool tracked,float trigger,const GroundDriverCommand& driving,
                             bool triggerPedals,std::uint64_t milliseconds) {
    if (!vehicle || !bank.mount(*vehicle,seat)) {
        control={};
        driverSpawner.reset();
        publish(nullptr,0,false,0,0,milliseconds);
        return;
    }
    if (driverSpawner!=vehicle->spawner) { control={}; driverSpawner=vehicle->spawner; }
    const bool down=control.sample(true,inhibited,tracked,trigger,driving,triggerPedals);
    // Both of the stock local roles have the identical 2D recording and mix.
    const auto* sound=bank.recording(VehicleHornBank::View::Interior);
    publish(sound,vehicle->spawner,down,0,0,milliseconds);
}

void VehicleHornAudio::mute() {
    driverSpawner.reset();
    control={};
    if (posted.clip) generation.fetch_add(1,std::memory_order_release);
    posted={};
}

void VehicleHornAudio::consume(const Event& event) {
    if (event.held) {
        if (!holding || playing.clip!=event.clip || playing.vehicle!=event.vehicle) {
            sourceFrame=0;
            enabled=true;
        }
        playing=event;
    } else if (playing.clip && event.clip==playing.clip && event.vehicle==playing.vehicle) {
        if (holding) sourceFrame=double(playing.clip->sustainRegion->end);
        playing=event;
    }
    holding=event.held;
}

void VehicleHornAudio::render(std::span<float> stereo,int rate) {
    if (!enabled || !playing.clip) return;
    const auto& clip=*playing.clip;
    mixMonoRegion(clip,sourceFrame,enabled,holding,double(clip.rate)*clip.pitch/rate,
                  clip.volume*clip.gainAt(playing.distance),playing.pan,stereo);
}

void VehicleHornAudio::mix(std::span<float> stereo,int rate) {
    if (rate<=0) return;
    const auto newest=generation.load(std::memory_order_acquire);
    if (newest!=playingGeneration) {
        playing={};
        clockRunning=enabled=holding=false;
        playingGeneration=newest;
    }
    const auto w=written.load(std::memory_order_acquire);
    auto r=read.load(std::memory_order_relaxed);
    std::size_t pos=0,frames=stereo.size()/2;
    while (r!=w) {
        const auto& event=queue[r%queue.size()];
        if (event.generation!=playingGeneration) {
            if (std::int32_t(event.generation-playingGeneration)>0) break;
            ++r;
            continue;
        }
        if (!clockRunning) { clockMs=double(event.milliseconds); clockRunning=true; }
        const double until=(double(event.milliseconds)-clockMs)*rate/1000.;
        if (until>.00001) {
            const auto count=std::min(double(frames-pos),std::ceil(until-.00001));
            const auto n=std::size_t(count);
            render(stereo.subspan(2*pos,2*n),rate);
            clockMs+=1000.*double(n)/rate;
            pos+=n;
            if (pos==frames) break;
        }
        consume(event);
        ++r;
    }
    render(stereo.subspan(2*pos),rate);
    if (clockRunning) clockMs+=1000.*double(frames-pos)/rate;
    if (!enabled && r==w) clockRunning=false;
    read.store(r,std::memory_order_release);
}
