#include "menu_music.h"
#include "game_mix.h"
#include "obf2/vfs/filesystem.h"
#include <chrono>
#include <thread>

static void checkMenuMusic(const char* directory,const char* script,const char* output){
    MenuMusic music;
    music.load(directory);
    std::ifstream commands(script);
    std::ofstream audio(output,std::ios::binary);
    std::string action;
    int rate=48000;
    music.setFocused(true);
    while(commands>>action){
        if(action=="screen"){
            std::string name;commands>>name;music.select(name);
        }else if(action=="volume"){
            float gain;commands>>gain;music.setVolume(gain);
        }else if(action=="focus"){
            int focused;commands>>focused;music.setFocused(focused!=0);
        }else if(action=="rate"){
            commands>>rate;
        }else if(action=="silent"){
            std::array<float,512> buffer{};
            require(!music.mix(buffer,rate) && std::all_of(buffer.begin(),buffer.end(),[](float f){return f==0;}),
                    "Music leaked into gameplay or a suspended session");
        }else if(action=="effects"){
            // The menu button and map loop share the effects control while music
            // retains its own gain. All cursors advance during a live mute.
            obf2::FileSystem files;std::string error;
            require(files.mountArchive(std::filesystem::path(directory)/"Map_audio.zip","",&error),"Effects replay archive");
            MapAmbience ambience;
            ambience.tracks.push_back(readVorbisClip(files,"common/sound/levelambients/gulf_of_oman/calm_river.ogg"));
            ambience.regions.push_back({"river",0,{},1.f,0.f,.5f});
            MapAmbientPlayer ambientPlayer;ambientPlayer.configure(&ambience);ambientPlayer.listener({});
            std::array<float,512*2> preroll{};
            size_t frames=size_t(std::llround(44100.0*rate/ambience.tracks.front().rate));
            while(frames){
                const auto count=std::min(frames,preroll.size()/2);
                ambientPlayer.mix(rate,std::span(preroll).first(count*2));frames-=count;
            }
            GameVoices voices;MenuSounds cues;cues.load(directory);std::minstd_rand random{1};
            cues.play("buttonpress",voices,random);
            for(float gain:{1.f,0.f,.375f,1.f}){
                std::array<float,512*2> buffer{};
                require(mixGameOutput(buffer,rate,voices,music,&ambientPlayer,gain)==512,
                        "Music interrupted during effects adjustment");
                audio.write(reinterpret_cast<const char*>(buffer.data()),sizeof(buffer));
            }
        }else if(action=="read" || action=="skip"){
            size_t remaining;commands>>remaining;
            auto last=std::chrono::steady_clock::now();
            while(remaining){
                std::array<float,2*2048> buffer{};
                const auto count=music.mix(std::span(buffer).first(2*std::min<size_t>(2048,remaining)),rate);
                if(count){
                    if(action=="read")audio.write(reinterpret_cast<const char*>(buffer.data()),2*count*sizeof(float));
                    remaining-=count;last=std::chrono::steady_clock::now();
                }else{
                    if(std::chrono::steady_clock::now()-last>std::chrono::seconds(10))throw std::runtime_error("No streamed music frames");
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        }else throw std::runtime_error("Unknown music replay command "+action);
    }
    require(commands.eof() && audio.good(),"Music replay I/O failed");
}
