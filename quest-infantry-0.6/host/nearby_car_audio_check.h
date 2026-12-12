#pragma once
#include "bf2_world.h"
#include "world_car_audio.h"
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

inline void checkStockCarDoppler(const CarEngineRecordings& original) {
    // Playback cursor slopes measured against a simultaneous unspatialized
    // reference with the game's bundled BF2OpenAL Generic Software provider.
    struct Sample { float position, source, listener, transverse, observed; };
    const Sample reference[]{
        {10,0,0,0,1}, {10,-35,0,0,1.11365f}, {10,35,0,0,.90747f},
        {10,0,35,0,1.10192f}, {10,0,-35,0,.89796f}, {10,35,35,0,1},
        {10,0,0,35,1}, {-10,-35,0,0,.90747f}, {10,-90,75,0,1.65136f},
        {10,90,-75,0,.61914f}, {10,90,75,0,.96534f}, {0,70,0,0,1},
        {100,-35,0,0,1.11352f}
    };
    CarEngineRecordings bank;
    auto& idle=bank.layers[CarEngineRecordings::Idle];
    idle=original.layers[CarEngineRecordings::Idle];
    idle.position={};
    for(const auto& sample:reference) {
        const CarEngineSoundPose pose{&bank,obf2::translation({sample.position,0,0})};
        const auto placement=CarAudioStream::place(pose,{}, {0,0,1},
            {sample.source,sample.transverse,0},obf2::Vec3f{sample.listener,0,0});
        if(std::abs(placement[0].doppler-sample.observed)>.0007f)
            throw std::runtime_error("Vehicle Doppler disagrees with the stock playback cursor");
    }
    auto& clip=idle.takes.at(0);
    if(!clip.spatial || clip.rate!=22050)throw std::runtime_error("Expected the original mono 3D Humvee idle source");
    const CarEngineSoundPose pose{&bank,obf2::translation({10,0,0})};
    const auto velocity=obf2::Vec3f{-295,0,0};
    const auto listener=obf2::Vec3f{295,0,0};
    const auto placement=CarAudioStream::place(pose,{}, {0,0,1},velocity,listener);
    const double nativeDoppler=(343.3+295)/(343.3-295);
    // Audit the recorded idle waveform through the actual stereo mixer on each
    // side of the provider's final frequency ceiling and as a nonspatial voice.
    idle.volume.clear();idle.pitch.clear();
    for(bool spatial:{true,false})for(float pitch:{.5f,1.f,2.f}){
        clip.spatial=spatial;clip.pitch=pitch;
        CarEngineVoiceMix mix;mix.placement=placement;mix.start(bank,true);
        std::array<float,4096> samples{};
        mix.mix(bank,{},samples,48000);
        const double rate=std::min(176400.,clip.rate*double(pitch)*(spatial?nativeDoppler:1.))/48000.;
        const float gain=clip.volume*clip.gainAt(placement[0].distance);
        double energy=0.;
        for(std::size_t i=0;i<samples.size()/2;++i){
            const double phase=i*rate;
            const auto frame=static_cast<std::size_t>(phase);
            const float first=clip.samples.at(frame),second=clip.samples.at(frame+1);
            const double expected=(first+(second-first)*(phase-frame))*gain*(spatial ? .7071067811865475 : 1.);
            if(std::abs(samples[2*i]-expected)>1e-4 || samples[2*i]!=samples[2*i+1])
                throw std::runtime_error("Vehicle recording phase differs from the stock Doppler rate");
            energy+=expected*expected;
        }
        if(energy==0.)throw std::runtime_error("Doppler stereo replay was silent");
    }
    if(CarAudioStream::place(pose,{}, {0,0,1},{300,0,0},obf2::Vec3f{})[0].doppler!=1.f ||
       CarAudioStream::place(pose,{}, {0,0,1},velocity,std::nullopt)[0].doppler!=1.f)
        throw std::runtime_error("Invalid source or unavailable listener introduced a pitch change");
    std::cout<<"CAR DOPPLER 13 stock OpenAL cursor comparisons, 12288 stereo waveform frames.\n";
}


inline void checkDrivenGroundSound(Bf2World& world) {
    float heading=0;
    if(!world.useVehicle(heading) || world.occupiedSeat()!=0)
        throw std::runtime_error("Unable to return to the Humvee for the tire recording check");
    struct Capture {
        Bf2World& world;
        CarAudioStream vehicle, engineOnly;
        std::minstd_rand mixedRandom{6}, engineRandom{6};
        int ticks=0, audible=0;
        double energy=0, error=0, frame=0;
        const CarGroundRecording* last=nullptr;
        std::set<std::string> paths;
    } r{world};
    auto observe=[](void* context,const GroundDriveAudioTick& clock) {
        auto& r=*static_cast<Capture*>(context);
        const auto pose=r.world.occupiedCarSoundPose().value();
        const auto ear=obf2::transformPoint(pose.worldFromHull,{});
        const auto placement=CarAudioStream::place(pose,ear,{1,0,0});
        auto engineOnly=clock;
        engineOnly.ground={};
        r.vehicle.tick(*pose.bank,clock,placement,r.mixedRandom);
        r.engineOnly.tick(*pose.bank,engineOnly,placement,r.engineRandom);
        std::array<float,3200> mixed{},engine{};
        r.vehicle.mix(mixed,48000);
        r.engineOnly.mix(engine,48000);
        if(clock.ground.recording!=r.last)r.frame=0;
        r.last=clock.ground.recording;
        ++r.ticks;
        if(!r.last){
            if(mixed!=engine)throw std::runtime_error("Muted tire recording leaked onto the engine bus");
            return;
        }
        const auto& clip=r.last->clip;
        r.paths.insert(clip.assetPath);
        static const std::map<std::string,std::pair<float,float>> native{
            {"tyres_dirt_gravel.wav",{.57f,1.f}},{"tyres_grass.wav",{.57f,.845f}},
            {"tyres_asphalt.wav",{.6225f,1.f}},{"tyres_mud_wet.wav",{.54f,1.f}}};
        auto expected=native.at(clip.assetPath.substr(clip.assetPath.find_last_of('/')+1));
        if(std::abs(clip.volume-expected.first)>1.e-6f || std::abs(clip.pitch-expected.second)>1.e-6f ||
           std::abs(clip.referenceDistance-3.9f)>1.e-6f ||
           std::abs(clip.gainAt(7.f)-clip.volume*.51187199f)>1.e-6f)
            throw std::runtime_error("Tire sound differs from the PC template's final sound backend parameters");
        const double rate=double(clip.pitch)*clip.rate/48000.;
        const float gain=clip.volume*soundEnvelopeAt(r.last->volume,clock.ground.level);
        for(std::size_t i=0;i<mixed.size();i+=2) {
            if(r.frame>=clip.samples.size())r.frame=std::fmod(r.frame,double(clip.samples.size()));
            auto index=std::size_t(r.frame),next=(index+1)%clip.samples.size();
            const double mono=std::lerp(clip.samples[index],clip.samples[next],float(r.frame-index))*gain*.7071067811865475;
            r.error=std::max({r.error,std::abs(mixed[i]-engine[i]-mono),std::abs(mixed[i+1]-engine[i+1]-mono)});
            r.energy+=mono*mono;
            r.frame+=rate;
        }
        ++r.audible;
    };
    for(int t=0;t<180;++t)
        world.advanceGroundDrive(1.f/30.f,0,t<150?1.f:0.f,false,observe,&r);
    if(r.ticks!=180 || r.audible<10 || r.energy<.00001 || r.error>1.e-5)
        throw std::runtime_error("Driven tire PCM or material selection failed: ticks="+std::to_string(r.ticks)+
            " audible="+std::to_string(r.audible)+" energy="+std::to_string(r.energy)+" error="+std::to_string(r.error));
    std::cout<<"TIRE PCM "<<r.audible<<" audible simulation ticks on:";
    for(const auto& path:r.paths)std::cout<<" "<<path;
    std::cout<<", maximum stereo sample error "<<r.error<<".\n";
}

inline void checkNearbyCarAudio(Bf2World& world) {
    // This replay boards the stock Humvee through its map placement and leaves
    // the local player in its driver seat after the ordinary ground checks.
    world.runGroundDriveChecks();
    const auto source=world.occupiedVehicleIndex().value();
    checkStockCarDoppler(*world.occupiedCarSoundPose()->bank);
    struct Replay {
        Bf2World& world;
        std::size_t index;
        WorldCarAudio nearBus,farBus;
        CarAudioStream expected;
        std::minstd_rand nearRandom{19},farRandom{19},referenceRandom{19};
        std::set<std::size_t> observed;
        int primary=0;
        obf2::Vec3f listener{};
    } r{world,source};
    r.nearBus.configure(world.spawnerCount());r.farBus.configure(world.spawnerCount());
    const auto tap=[](void* ctx,const GroundDriveAudioTick& tick){
        auto& r=*static_cast<Replay*>(ctx);
        const auto pose=r.world.carSoundPose(tick.assetIndex);
        if(!pose)return;
        if(tick.spawner!=r.world.roundAssets().at(tick.assetIndex).spawner)
            throw std::runtime_error("Sound source does not match its original spawner");
        r.observed.insert(tick.spawner);
        const auto listenerVelocity=r.world.audioListenerVelocity();
        if(!listenerVelocity)throw std::runtime_error("Missing velocity for the deployed audio listener");
        r.nearBus.tick(*pose,tick,r.listener,{1,0,0},r.nearRandom,listenerVelocity);
        r.farBus.tick(*pose,tick,r.listener+obf2::Vec3f{90,0,0},{1,0,0},r.farRandom,listenerVelocity);
        if(tick.assetIndex==r.index) {
            ++r.primary;
            r.expected.tick(*pose->bank,tick,CarAudioStream::place(*pose,r.listener,{1,0,0},tick.velocity,listenerVelocity),r.referenceRandom);
        } else if(tick.engine.powered) throw std::runtime_error("Unoccupied fixture unexpectedly has an active driver");
    };
    auto step=[&](){
        r.listener=world.toGame(world.renderedFeet())+obf2::Vec3f{0,1.65f,0};
        world.advanceGroundDrive(1.f/30.f,0,0,true,tap,&r,GroundDriveSources::All);
        std::array<float,3200> near{},far{},expected{};
        r.nearBus.mix(near,48000);r.farBus.mix(far,48000);r.expected.mix(expected,48000);
        if(near!=expected)throw std::runtime_error("Parked vehicles contributed sound or changed another source's phase");
        double a=0,b=0;
        for(std::size_t i=0;i<near.size();++i){a+=near[i]*near[i];b+=far[i]*far[i];}
        return std::pair(a,b);
    };
    for(int i=0;i<100;++i)step();
    // Feed two copies of a measured stock driver's tick into independently
    // placed fixtures to verify that simultaneous sources add in sample space.
    auto first=world.occupiedCarSoundPose().value(),second=first;
    second.worldFromHull=obf2::translation({12,0,-8})*first.worldFromHull;
    const auto measured=world.occupiedGroundEngine().value();
    const auto velocity=world.occupiedVehicleVelocity().value();
    WorldCarAudio pair;
    pair.configure(2);
    std::array<CarAudioStream,2> single;
    std::minstd_rand pairRandom{17},singlesRandom{17};
    for (int t=0;t<36;++t) {
        const auto poses=std::array{first,second};
        for(std::size_t i=0;i<poses.size();++i) {
            GroundDriveAudioTick clock{i,measured,velocity,double(t)/30.,source};
            // The fixture stops only one source while the other keeps playing.
            if(i==0 && t>=28)clock.engine.powered=false;
            pair.tick(poses[i],clock,r.listener,{1,0,0},pairRandom);
            single[i].tick(*poses[i].bank,clock,CarAudioStream::place(poses[i],r.listener,{1,0,0}),singlesRandom);
        }
        std::array<float,3200> mixed{},expected{};
        pair.mix(mixed,48000);
        for(auto& s:single)s.mix(expected,48000);
        if(mixed!=expected)throw std::runtime_error("Simultaneous source voices or release envelopes interfered");
    }
    float heading=0;
    if(!world.useVehicle(heading)||world.inVehicle())throw std::runtime_error("Unable to leave the active Humvee");
    const auto before=r.primary;
    int audible=0;double nearEnergy=0,farEnergy=0,last=0;
    for(int i=0;i<120;++i){
        const auto [n,f]=step();
        audible+=n>0;
        nearEnergy+=n;farEnergy+=f;last=n;
    }
    if(r.primary!=before+120 || !audible || audible>=120 || last>0 || !(nearEnergy>farEnergy && farEnergy>0))
        throw std::runtime_error("Missing exterior release, attenuation or return to silence");
    std::cout<<"NEARBY ENGINE "<<r.observed.size()<<" original sources, "<<r.primary-before
             <<" on-foot ticks, "<<audible<<" audible. Exterior near/far energy "
             <<nearEnergy<<"/"<<farEnergy<<".\n";
    checkDrivenGroundSound(world);
}
