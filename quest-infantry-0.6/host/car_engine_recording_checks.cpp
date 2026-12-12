#include "car_engine_recordings.h"
#include "game_voices.h"
#include "car_audio_stream.h"
#include "obf2/session/remote_world.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

// One unit-amplitude sample sent through the regular vehicle stream allows
// direct comparisons against the PC provider, including coincident sources.
void checkStereoDirections(const char* reference) {
    CarEngineRecordings bank;
    auto& clip=bank.layers[CarEngineRecordings::Idle].takes.emplace_back();
    clip.spatial=true;
    clip.channels=1;
    clip.samples={1.f,1.f};
    clip.rate=48000;
    clip.volume=clip.pitch=1.f;
    clip.referenceDistance=1000.f;
    std::ifstream input(reference);
    std::string row;
    std::getline(input,row);
    std::size_t count=0;
    double worst=0.;
    while(std::getline(input,row)){
        std::replace(row.begin(),row.end(),',',' ');
        std::istringstream values(row);
        obf2::Vec3f source;
        float expectedLeft,expectedRight;
        require(bool(values>>source.x>>source.y>>source.z>>expectedLeft>>expectedRight),"Invalid PC stereo fixture");
        CarEngineVoiceMix voices;
        voices.placement=CarAudioStream::place({&bank,obf2::translation(source)},{},{1,0,0});
        voices.start(bank,true);
        std::array<float,2> output{};
        voices.mix(bank,{},output,48000);
        worst=std::max({worst,double(std::abs(output[0]-expectedLeft)),double(std::abs(output[1]-expectedRight))});
        GameVoices transient;
        transient.play(clip,GameVoices::Group::World,1,voices.placement[CarEngineRecordings::Idle].pan);
        output={};
        transient.mix(output,48000);
        worst=std::max({worst,double(std::abs(output[0]-expectedLeft)),double(std::abs(output[1]-expectedRight))});
        ++count;
    }
    require(count>1000 && worst<.00002,"Stereo vehicle source gain differs from PC");
    std::cout<<count<<" PC stereo directions for vehicle and transient voices. Maximum channel difference "<<worst<<"\n";
}

int main(int argc, char** argv) try {
    if(argc==3 && std::string_view(argv[1])=="--pc-stereo"){
        checkStereoDirections(argv[2]);return 0;
    }
    if (argc!=5) throw std::runtime_error("car_engine_recording_checks Objects_server.zip Map_audio.zip retail-control.csv output.f32");
    std::string error;
    obf2::FileSystem files;
    require(files.mountArchive(argv[1],"objects",&error),error.c_str());
    require(files.mountArchive(argv[2],"",&error),error.c_str());
    const auto registry=obf2::session::buildRegistry(files);
    const auto* engine=registry.find("USJEP_HMMWV_Engine");
    require(engine,"Humvee engine missing");
    auto bank=CarEngineRecordings::load(files,registry,*engine,VehicleSoundTweaks(files));
    require(bank.has_value(),"Humvee engine sound bank unavailable");
    const auto* vodnikEngine=registry.find("JEP_VODNIK_Engine");
    require(vodnikEngine,"Vodnik engine missing");
    const auto vodnik=CarEngineRecordings::load(files,registry,*vodnikEngine,VehicleSoundTweaks(files));
    require(vodnik.has_value(),"Vodnik original engine sound bank unavailable");
    auto assertBackend=[](const CarEngineRecordings& recordings,std::array<float,4> volumes,
                          std::array<float,4> pitches,float shiftHalf){
        for(std::size_t i=0;i<4;++i){
            const float reference=i==3?2.04f:4.8f, half=i==3?shiftHalf:10.15f;
            for(const auto& clip:recordings.layers[i].takes) {
                require(std::abs(clip.volume-volumes[i])<1.e-6f && std::abs(clip.pitch-pitches[i])<1.e-6f &&
                    std::abs(clip.referenceDistance-reference)<1.e-6f &&
                    std::abs(clip.gainAt(half)-volumes[i]*.51187199f)<1.e-6f,
                    "Original vehicle engine sound backend values differ");
            }
        }
    };
    assertBackend(*bank,{.68f,.59f,.84f,.7f},{1.5f,.8f,1.1f,1.4f},3.045f);
    assertBackend(*vodnik,{.45f,.51f,.82f,.7f},{1.2f,.6f,.6f,1.4f},2.9f);
    const auto& layers=bank->layers; const auto& idle=layers[0].takes.at(0);
    require(idle.sustainRegion && idle.sustainRegion->start==47848 && idle.sustainRegion->end==92921,
            "Humvee authored idle region mismatch");
    require(idle.samples.size()==127047 && layers[1].takes.at(0).samples.size()==32255 &&
            layers[2].takes.at(0).samples.size()==45544,"Unexpected Humvee source frame count");
    require(layers[3].takes.size()==5 && layers[3].takes[0].assetPath==layers[3].takes[1].assetPath,
            "Original shift variation weights were lost");
    CarEngineVoiceMix mix; CarEngineSoundControl control;CarSoundRandom rng{21477};
    mix.start(*bank,true);
    std::ifstream csv(argv[3]);std::ofstream out(argv[4],std::ios::binary);
    std::string line;std::getline(csv,line);
    std::array<float,3200> audio{};
    std::size_t ticks=0,shift=0;
    while(std::getline(csv,line)){
        std::replace(line.begin(),line.end(),',',' ');std::istringstream row(line);
        int which,tick,active,gear,owner,cue;float time,rpm,clutch,speed,original,unloaded,loaded;
        require(bool(row>>which>>tick>>time>>rpm>>active>>clutch>>gear>>speed>>owner>>original>>unloaded>>loaded>>cue),"Invalid numeric comparison");
        if(which>0)break;
        auto levels=control.advance({rpm,clutch,speed,time,gear,owner,active!=0},rng);
        if(levels.playShift)mix.playShift(*bank,shift++%5);
        for(std::size_t i=0;i<4;++i) {
            mix.placement[i].distance=(tick<70 ? 1.f : 3.5f+float(i)*1.7f);
            mix.placement[i].pan = tick<70 ? 0.f : -.35f+float(i)*.2f;
        }
        audio.fill(0.f);mix.mix(*bank,levels,audio,48000);out.write(reinterpret_cast<const char*>(audio.data()),sizeof(audio));++ticks;
    }
    // Explicit idle region playback test at a constant control, independent
    // of whether the car wheel state happens to make the idle take audible.
    mix.stop();mix.start(*bank,false);
    for(auto& placement:mix.placement)placement={};
    for(int tick=0;tick<135;++tick){
        if(tick==80)mix.release(*bank);
        audio.fill(0.f);mix.mix(*bank,{0.f,1.f,0.f,false},audio,48000);
        out.write(reinterpret_cast<const char*>(audio.data()),sizeof(audio));
    }
    // Offer simulation steps in catch-up batches, then consume arbitrary
    // callback sizes. Compare every sample with a one-tick-at-a-time mix.
    for(int rate:{48000,47999}) {
        CarAudioStream queued;CarEngineVoiceMix direct;
        CarEngineSoundControl referenceControl;CarSoundRandom referenceRandom;
        std::minstd_rand sourceTakes{57}, referenceTakes{57};
        CarAudioStream::Placement places{};
        places[1].pan=-.4f;places[2].pan=.25f;
        bool previouslyPowered=false;
        int fractions=0;
        std::vector<float> samples,reference;
        for(int group=0;group<24;++group){
            reference.clear();
            for(int child=0;child<3;++child) {
                const int tick=group*3+child;
                const bool powered=tick<43 || tick>=50;
                const CarEngineSoundInput input{float(tick%15)/16.f,.72f,float(tick%8),tick/30.f,
                                               tick<10?0:tick<17?1:2+(tick/14)%2,-2,tick%9!=0};
                queued.tick(*bank,42,powered,input,places,sourceTakes);
                if(powered&&!previouslyPowered){ referenceControl={};direct.start(*bank,true); }
                if(!powered&&previouslyPowered)direct.release(*bank);
                const auto levels=powered ? referenceControl.advance(input,referenceRandom) : CarEngineSoundLevels{};
                if(levels.playShift)direct.playShift(*bank,std::uniform_int_distribution<int>(0,4)(referenceTakes));
                previouslyPowered=powered;
                fractions+=rate;const int frames=fractions/30;fractions%=30;
                const auto first=reference.size();reference.resize(first+2*frames);
                direct.placement=places;
                direct.mix(*bank,levels,std::span<float>(reference).subspan(first),rate);
            }
            samples.assign(reference.size(),0.f);
            std::size_t pos=0;
            while(pos<samples.size()){
                const auto count=std::min<std::size_t>(samples.size()-pos,2*(113+(pos%33)));
                queued.mix(std::span<float>(samples).subspan(pos,count),rate);pos+=count;
            }
            require(samples==reference,"Callback split dropped, duplicated or reordered a fixed engine-sound tick");
        }
        // A focus change discards queued starts and audible state.
        queued.tick(*bank,42,true,{.5f,1.f,2.f,5.f,3,-2,true},places,sourceTakes);
        queued.mute();samples.assign(64,0.f);queued.mix(samples,rate);
        require(std::all_of(samples.begin(),samples.end(),[](float v){return v==0.f;}),"Canceled engine leaked into menu");
    }
    require(ticks==240&&bool(out),"Source/output incomplete");
    std::cout<<ticks<<" moving ticks, "<<shift<<" shift cues; 80 steady idle ticks and 55 release ticks\n";
} catch(const std::exception& error) {std::cerr<<error.what()<<"\n";return 1;}
