#include "map_ambience.h"
#include "obf2/conscript/interpreter.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <stdexcept>

// Original upstream decoder, revision 033efa1bcb750136ac98e997d53833b758e0089b.
// https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb/stb_vorbis.c"

PcmClip readVorbisClip(obf2::FileSystem& files,const std::string& path){
    auto bytes=files.read(path);
    if(!bytes || bytes->empty() || bytes->size()>INT_MAX)throw std::runtime_error("Missing ambient sound: "+path);
    int error=0;
    std::unique_ptr<stb_vorbis,decltype(&stb_vorbis_close)> reader(stb_vorbis_open_memory(
        reinterpret_cast<const unsigned char*>(bytes->data()),int(bytes->size()),&error,nullptr),stb_vorbis_close);
    if(!reader)throw std::runtime_error("Invalid Vorbis recording: "+path);
    const auto info=stb_vorbis_get_info(reader.get());
    const auto frames=stb_vorbis_stream_length_in_samples(reader.get());
    if(info.channels<1 || info.channels>2 || !info.sample_rate || !frames ||
       uint64_t(frames)*info.channels>INT_MAX)throw std::runtime_error("Invalid ambient channels or length: "+path);
    PcmClip clip;
    clip.assetPath=path;clip.channels=info.channels;clip.rate=int(info.sample_rate);
    clip.samples.resize(size_t(frames)*info.channels);
    const int decoded=stb_vorbis_get_samples_float_interleaved(reader.get(),clip.channels,clip.samples.data(),int(clip.samples.size()));
    if(decoded!=int(frames))throw std::runtime_error("Incomplete ambient recording: "+path);
    // BF2's Ogg stream submits signed 16-bit PCM to OpenAL before resampling.
    for(float& sample:clip.samples){
        const float quantized=std::nearbyint(sample*32768.f);
        sample=std::clamp(quantized,-32768.f,32767.f)/32768.f;
    }
    return clip;
}
void MapAmbience::load(obf2::FileSystem& files,const std::string& level){
    MapAmbience result;
    obf2::game::Registry definitions;
    obf2::con::Interpreter settings(files,[&](const obf2::con::Command& c){
        if(c.lowerPath!="sound.setproperty")return;
        const auto key=c.argStr(0);
        if(key!="ambient-fade-time" && key!="ambient-forced-fade-time")return;
        const double seconds=c.argFloat(1).value_or(-1);
        if(!(seconds>=0 && seconds<=double(INT_MAX)/30))throw std::runtime_error("Invalid ambient fade duration");
        const int ticks=int(seconds*30.0);
        if(key=="ambient-fade-time")result.fadeTicks=ticks;
        else result.fallbackFadeTicks=ticks;
    });
    settings.runFile("Settings/Sound.con");
    std::vector<std::string> names;
    obf2::con::Interpreter parser(files,[&](const obf2::con::Command& c){
        if(c.lowerPath=="sound.addtrigger")names.emplace_back(c.argStr(0));
        else definitions.feed(c);
    });
    parser.runFile("Levels/"+level+"/AmbientObjects.con");
    std::map<std::string,size_t> recordings;
    for(const auto& name:names){
        const auto* sound=definitions.find(name);
        if(!sound || sound->className!="Sound")throw std::runtime_error("Missing ambient template: "+name);
        const auto path=obf2::normalizeAssetPath(sound->text("soundFilename"));
        const auto [it,added]=recordings.try_emplace(path,result.tracks.size());
        if(added)result.tracks.push_back(readVorbisClip(files,path));
        obf2::Vec3f center{};
        if(auto* p=sound->property("position")){
            const auto v=p->asVec3().value();
            center={v.x,v.y,v.z};
        }
        const auto minDistance=sound->number("minDistance").value_or(1);
        const auto verticalRadius=std::max(0.f,sound->number("soundRadius").value_or(0));
        auto gain=sound->number("volume").value_or(1);
        const auto loops=sound->number("loopCount");
        if(!(minDistance>0 && gain>=0) || (loops!=0 && loops!=1) || sound->number("is3dSound")!=0 ||
           sound->number("pitch").value_or(1)!=1 || sound->number("pan").value_or(.5f)!=.5f)
            throw std::runtime_error("Unimplemented ambient trigger properties: "+name);
        const auto stopType=sound->number("stopType").value_or(0);
        if(loops==1 && stopType!=0 && stopType!=1)
            throw std::runtime_error("Unimplemented finite ambient stop type: "+name);
        result.regions.push_back({name,it->second,center,minDistance,verticalRadius,gain,loops==1,loops==1 && stopType==1});
    }
    *this=std::move(result);
}

bool MapAmbience::Region::contains(obf2::Vec3f point) const {
    const auto delta=point-center;
    const double distanceSquared=double(delta.x)*delta.x+double(delta.y)*delta.y+double(delta.z)*delta.z;
    return distanceSquared<double(minDistance)*minDistance &&
           (verticalRadius==0 || std::abs(delta.y)<=verticalRadius);
}

const MapAmbience::Region* MapAmbience::select(obf2::Vec3f listener) const {
    // BF2's normal sound.addTrigger path searches registered triggers in reverse.
    for(auto region=regions.rbegin();region!=regions.rend();++region)
        if(region->contains(listener))return &*region;
    return nullptr;
}

void MapAmbience::gains(obf2::Vec3f listener,std::span<float> levels)const{
    std::fill(levels.begin(),levels.end(),0.f);
    if(const auto* region=select(listener))levels[region->track]=region->volume;
}

static void mixRecording(const PcmClip& clip,double& cursor,float gain,int outputRate,
                         std::span<float> stereo,float pitch,bool oneShot,float rightGain=-1.f){
    const size_t frames=clip.samples.size()/clip.channels;
    const double step=double(clip.rate)*pitch/outputRate;
    for(size_t i=0;i+1<stereo.size();i+=2){
        if(oneShot && cursor>=frames)break;
        const size_t a=size_t(cursor);
        const size_t b=a+1<frames?a+1:(oneShot?a:0);
        const float weight=float(cursor-a);
        for(int c=0;c<2;++c){
            const int channel=std::min(c,clip.channels-1);
            const float from=clip.samples[a*clip.channels+channel],to=clip.samples[b*clip.channels+channel];
            stereo[i+c]+=(from+(to-from)*weight)*(c && rightGain>=0.f?rightGain:gain);
        }
        cursor+=step;
        if(!oneShot && cursor>=frames)cursor=std::fmod(cursor,double(frames));
    }
}

void mixAmbientLoop(const PcmClip& clip,double& cursor,float gain,int outputRate,std::span<float> stereo,float pitch){
    mixRecording(clip,cursor,gain,outputRate,stereo,pitch,false);
}

void MapAmbientPlayer::reset(){
    current={};incoming={};pending=NoVoice;
    if(bank)for(size_t i=0;i<bank->placed.size();++i){
        placedVoices[i].cursor=0;
        placedVoices[i].pitch={};
        placedVoices[i].pitch.variant=bank->placed[i].initialVariation;
    }
    finishing.clear();
    age=duration=untilTick=0;
}
void MapAmbientPlayer::configure(const MapAmbience* source){
    bank=source;
    placedVoices=bank?std::make_unique<PlacedVoice[]>(bank->placed.size()):nullptr;
    // At most one voice can leave the ambient manager per 30 Hz update.
    // Reserve for the longest finite tail before entering the audio callback.
    size_t capacity=0;
    if(bank){
        for(const auto& region:bank->regions){
            if(!region.finishOnRelease)continue;
            const auto& clip=bank->tracks[region.track];
            const size_t frames=clip.samples.size()/clip.channels;
            capacity=std::max(capacity,1+size_t(std::ceil(double(frames)*30/clip.rate)));
        }
    }
    finishing.reserve(capacity);
    command.store(NoVoice,std::memory_order_relaxed);
    lastEpoch=0;
    reset();
}
void MapAmbientPlayer::listener(obf2::Vec3f position,obf2::Vec3f right){
    if(!bank)return;
    for(size_t i=0;i<bank->placed.size();++i){
        const auto& source=bank->placed[i];
        const auto& clip=bank->effects[source.track];
        const auto delta=source.position-position;
        const float distance=obf2::length(delta);
        const float pan=distance>0?std::clamp(obf2::dot(delta,right)/distance,-1.f,1.f):0.f;
        const float gain=clip.volume*clip.gainAt(distance);
        const float l=gain*std::sqrt(.5f*(1-pan)),r=gain*std::sqrt(.5f*(1+pan));
        const auto levels=(uint64_t(std::bit_cast<uint32_t>(l))<<32)|std::bit_cast<uint32_t>(r);
        placedVoices[i].levels.store(levels,std::memory_order_release);
    }
    const auto* region=bank->select(position);
    const uint32_t id=region?uint32_t(region-bank->regions.data())+1u:0u;
    const auto previous=command.load(std::memory_order_relaxed);
    command.store((previous&0xffffffff00000000ull)|id,std::memory_order_release);
}
void MapAmbientPlayer::mute(){
    const auto previous=command.load(std::memory_order_relaxed);
    if(uint32_t(previous)==NoVoice)return;
    // Preserve a suspension across a publish that arrives before the next callback.
    command.store(((previous>>32)+1u)<<32|NoVoice,std::memory_order_release);
}
void MapAmbientPlayer::begin(uint32_t target){
    if(target==current.region)return;
    // The PC manager compares file handles. Neighboring triggers sharing a
    // loop keep the original voice, including its current playback position.
    if(target && current.region!=NoVoice && current.region &&
       bank->regions[target-1].track==bank->regions[current.region-1].track)return;
    incoming={target,0};
    age=0;
    duration=target?bank->fadeTicks:bank->fallbackFadeTicks;
}
void MapAmbientPlayer::advance(uint32_t target){
    if(incoming.region!=NoVoice && ++age>=duration){
        if(current.region!=NoVoice && current.region && bank->regions[current.region-1].finishOnRelease){
            const auto& clip=bank->tracks[bank->regions[current.region-1].track];
            if(current.cursor<clip.samples.size()/clip.channels)finishing.push_back(current);
        }
        current=incoming;
        incoming={};
        if(pending!=NoVoice)begin(pending);
        pending=NoVoice;
    }
    if(incoming.region==NoVoice)begin(target);
    else if(incoming.region!=target)pending=target;
}
bool MapAmbientPlayer::render(Voice& voice,float gain,int rate,std::span<float> stereo){
    if(voice.region==NoVoice || voice.region==0)return false;
    const auto& region=bank->regions[voice.region-1];
    // A newly started voice advances while its first gain step is zero.
    const auto& clip=bank->tracks[region.track];
    mixRecording(clip,voice.cursor,region.volume*gain,rate,stereo,1.f,region.oneShot);
    return !region.oneShot || voice.cursor<clip.samples.size()/clip.channels;
}
void MapAmbientPlayer::mix(int rate,std::span<float> stereo){
    if(!bank || rate<=0)return;
    const uint64_t selected=command.load(std::memory_order_acquire);
    const uint32_t epoch=uint32_t(selected>>32),target=uint32_t(selected);
    if(epoch!=lastEpoch){
        lastEpoch=epoch;
        reset();
    }
    if(target==NoVoice)return;
    while(stereo.size()>=2){
        if(untilTick<=0){
            advance(target);
            for(size_t i=0;i<bank->placed.size();++i){
                const auto& source=bank->placed[i];
                if(source.pitch){
                    const auto& clip=bank->effects[source.track];
                    placedVoices[i].pitch.advance(*source.pitch,clip.pitch,clip.samples.size()/clip.channels);
                }
            }
            untilTick+=rate;
        }
        // The stock audio controller runs at 30 Hz independently of XR frame rate.
        const size_t frames=std::min(stereo.size()/2,size_t((untilTick+29)/30));
        const auto block=stereo.first(frames*2);
        for(size_t i=0;i<bank->placed.size();++i){
            const auto& source=bank->placed[i];
            const auto& clip=bank->effects[source.track];
            auto& voice=placedVoices[i];
            const auto levels=voice.levels.load(std::memory_order_acquire);
            const float l=std::bit_cast<float>(uint32_t(levels>>32)),r=std::bit_cast<float>(uint32_t(levels));
            mixRecording(clip,voice.cursor,l,rate,block,source.pitch?voice.pitch.pitch:clip.pitch,false,r);
        }
        const float progress=duration>0?float(age)/float(duration):1.f;
        const bool fading=incoming.region!=NoVoice && duration>0;
        const float outgoingGain=fading?1.f-progress:1.f;
        std::erase_if(finishing,[&](Voice& tail){
            // Re-entering the same trigger attaches its new envelope to every
            // surviving stream of that sound instance.
            float gain=1.f;
            if(tail.region==current.region)gain=outgoingGain;
            if(tail.region==incoming.region)gain=progress;
            return !render(tail,gain,rate,block);
        });
        render(current,outgoingGain,rate,block);
        render(incoming,progress,rate,block);
        untilTick-=int(frames)*30;
        stereo=stereo.subspan(frames*2);
    }
}
