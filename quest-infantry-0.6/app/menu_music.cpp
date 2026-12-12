#include "menu_music.h"
#include "obf2/vfs/filesystem.h"
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#include "third_party/stb/stb_vorbis.c"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <fstream>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace {
struct Track {std::vector<std::byte> bytes;int rate;};
using Decoder=std::unique_ptr<stb_vorbis,decltype(&stb_vorbis_close)>;
Decoder openTrack(const std::vector<std::byte>& data){
    int error=0;
    return Decoder(stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(data.data()),
                                          static_cast<int>(data.size()),&error,nullptr),stb_vorbis_close);
}
void readVolume(std::istream& input,float& volume){
    std::string line;
    while(std::getline(input,line)){
        std::istringstream fields(line);
        std::string key;float v;
        if(fields>>key>>v && key=="AudioSettings.setMusicVolume" && std::isfinite(v) && v>=0 && v<=1)volume=v;
    }
}
}

struct MenuMusic::State {
    static constexpr size_t frames=1024;
    struct Block {
        uint64_t selection;
        int rate;
        // The extra sample is the next block's first sample for interpolation.
        std::array<float,2*(frames+1)> pcm;
    };
    std::array<Block,16> blocks;
    std::vector<Track> tracks;
    std::map<std::string,unsigned,std::less<>> screens;
    std::atomic<unsigned> head{0},tail{0};
    std::atomic<uint64_t> selected{0};
    std::atomic<float> volume{0};
    std::atomic<bool> focused{false},done{false};
    std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    uint64_t playing=0; // audio callback only
    double position=0;
    ~State(){
        {std::lock_guard lock(mutex);done=true;}
        wake.notify_one();
        if(worker.joinable())worker.join();
    }

    void decode(){
        Decoder decoder(nullptr,stb_vorbis_close);
        uint64_t previous=0;
        std::array<float,2> first{};
        while(!done.load()){
            auto request=selected.load();
            const auto id=static_cast<unsigned>(request);
            if(id && !focused.load()){
                std::unique_lock lock(mutex);
                wake.wait(lock,[&]{return done.load() || selected.load()!=request || focused.load();});
                continue;
            }
            if(request!=previous){
                previous=request;
                decoder.reset();
                if(id){
                    decoder=openTrack(tracks[id-1].bytes);
                    if(decoder && stb_vorbis_get_samples_float_interleaved(decoder.get(),2,first.data(),2)!=1)decoder.reset();
                }
            }
            const unsigned available=head.load(std::memory_order_relaxed);
            if(!decoder || available-tail.load(std::memory_order_acquire)>=blocks.size()){
                std::unique_lock lock(mutex);
                auto changed=[&]{return done.load() || selected.load()!=request;};
                if(!decoder)wake.wait(lock,changed);
                else wake.wait_for(lock,std::chrono::milliseconds(6),changed);
                continue;
            }
            auto& block=blocks[available%blocks.size()];
            block.selection=request;block.rate=tracks[id-1].rate;
            std::copy(first.begin(),first.end(),block.pcm.begin());
            size_t filled=0;
            bool retried=false;
            while(filled<frames){
                const auto n=stb_vorbis_get_samples_float_interleaved(decoder.get(),2,block.pcm.data()+2*(1+filled),
                                                                      int(2*(frames-filled)));
                if(n>0){filled+=n;retried=false;continue;}
                if(retried || !stb_vorbis_seek_start(decoder.get())){decoder.reset();break;}
                retried=true;
            }
            if(filled!=frames)continue;
            std::copy_n(block.pcm.data()+2*frames,2,first.begin());
            head.store(available+1,std::memory_order_release);
        }
    }
};

MenuMusic::MenuMusic()=default;
MenuMusic::~MenuMusic()=default;
void MenuMusic::load(const std::filesystem::path& directory){
    auto s=std::make_unique<State>();
    std::string error;obf2::FileSystem files;
    if(!files.mountArchive(directory/"Map_audio.zip","",&error))throw std::runtime_error(error);
    auto index=files.loadText("menu/musictracks.txt"),defaults=files.loadText("menu/musicdefaults.con");
    if(!index || !defaults)throw std::runtime_error("Missing imported BF2 music descriptors");
    std::istringstream rows(*index),initial(*defaults);
    float gain=0;
    readVolume(initial,gain);
    std::string activeProfile="0001";
    if(std::ifstream global(directory/"menu-profile/Profiles/Global.con");global){
        std::string line;
        while(std::getline(global,line)){
            if(line.find("setDefaultUser")!=std::string::npos){
                auto q0=line.find('"'),q1=q0==std::string::npos?q0:line.find('"',q0+1);
                if(q0!=std::string::npos && q1!=std::string::npos && q1>q0+1)activeProfile=line.substr(q0+1,q1-q0-1);
            }
        }
    }
    std::ifstream profile(directory/"menu-profile/Profiles"/activeProfile/"Audio.con");
    readVolume(profile,gain);s->volume=gain;
    std::string key,path;
    std::map<std::string,unsigned> ids;
    while(rows>>key>>path){
        auto [it,added]=ids.try_emplace(path,unsigned(s->tracks.size()+1));
        if(added){
            auto data=files.read(path);
            if(!data || data->empty() || data->size()>std::numeric_limits<int>::max())throw std::runtime_error("Missing music "+path);
            auto decoder=openTrack(*data);
            if(!decoder || !stb_vorbis_stream_length_in_samples(decoder.get()))throw std::runtime_error("Invalid music "+path);
            auto info=stb_vorbis_get_info(decoder.get());
            if(info.channels<1 || info.channels>2 || !info.sample_rate)throw std::runtime_error("Unsupported music format "+path);
            s->tracks.push_back({std::move(*data),static_cast<int>(info.sample_rate)});
        }
        s->screens.emplace(key,it->second);
    }
    s->worker=std::thread([p=s.get()]{p->decode();});
    state=std::move(s);
}
void MenuMusic::select(std::string_view screen){
    if(!state)return;
    auto it=state->screens.find(screen);
    const unsigned id=it==state->screens.end()?0:it->second;
    auto old=state->selected.load();
    if(static_cast<unsigned>(old)==id)return;
    {std::lock_guard lock(state->mutex);state->selected.store((((old>>32)+1)<<32)|id);}
    state->wake.notify_one();
}
void MenuMusic::setVolume(float value){if(state && std::isfinite(value))state->volume.store(std::clamp(value,0.f,1.f));}
void MenuMusic::setFocused(bool value){
    if(!state || state->focused.load()==value)return;
    {std::lock_guard lock(state->mutex);state->focused.store(value);}
    state->wake.notify_one();
}
size_t MenuMusic::mix(std::span<float> stereo,int outputRate){
    if(!state || outputRate<=0 || !state->focused.load())return 0;
    const auto selection=state->selected.load();
    if(selection!=state->playing){state->playing=selection;state->position=0;}
    const auto gain=state->volume.load();
    size_t out=0;
    auto r=state->tail.load(std::memory_order_relaxed);
    const auto last=state->head.load(std::memory_order_acquire);
    while(r!=last && out<stereo.size()/2){
        const auto& block=state->blocks[r%state->blocks.size()];
        if(block.selection==selection){
            while(state->position<State::frames && out<stereo.size()/2){
                auto sample=static_cast<size_t>(state->position);
                float fraction=static_cast<float>(state->position-sample);
                for(int c=0;c<2;c++)
                    stereo[out*2+c]+=gain*std::lerp(block.pcm[2*sample+c],block.pcm[2*(sample+1)+c],fraction);
                state->position+=double(block.rate)/outputRate;
                ++out;
            }
            if(state->position<State::frames)break;
            state->position-=State::frames;
        }else state->position=0;
        state->tail.store(++r,std::memory_order_release);
    }
    return out;
}
