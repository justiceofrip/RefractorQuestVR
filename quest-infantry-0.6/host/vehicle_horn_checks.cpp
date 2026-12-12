#include "vehicle_horn.h"
#include "obf2/session/remote_world.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
using View=VehicleHornBank::View;

std::vector<float> renderTrace(const VehicleHornBank& bank,int rate,std::size_t chunk) {
    VehicleHornAudio stream;
    const auto* cabin=bank.recording(View::Interior);
    const auto* outside=bank.recording(View::External);
    // Queue several input frames before one callback. A held R3 sampled again
    // at the same position must preserve its playback cursor.
    stream.publish(cabin,0,true,15,1,10000);
    stream.publish(outside,0,true,14,-1,10200); // Changing view while held does not retrigger.
    stream.publish(nullptr,0,false,0,0,10701);
    stream.publish(outside,1,true,3.f,-.4f,10813);
    stream.publish(outside,1,true,6.5f,.7f,10951);
    stream.publish(nullptr,1,false,0,0,11203);
    stream.publish(outside,1,false,15.f,.3f,11220);
    const std::size_t n=std::size_t(rate)*1400/1000;
    std::vector<float> output(2*n);
    for (std::size_t i=0;i<n;i+=chunk)
        stream.mix(std::span(output).subspan(2*i,2*std::min(n-i,chunk)),rate);
    require(std::none_of(output.begin()+2*(rate*1290/1000),output.end(),
                         [](float f){return f!=0;}),"External release did not terminate");
    return output;
}
}

int main(int argc,char** argv) try {
    if (argc!=4) throw std::runtime_error("vehicle_horn_checks Objects_server.zip Map_audio.zip output.f32");
    std::string error;
    obf2::FileSystem files;
    require(files.mountArchive(argv[1],"objects",&error),error.c_str());
    require(files.mountArchive(argv[2],"",&error),error.c_str());
    auto registry=obf2::session::buildRegistry(files);
    VehicleHornBank bank;
    bank.load(files,registry,VehicleSoundTweaks(files));
    const auto* first=bank.recording(View::Interior);
    const auto* outdoor=bank.recording(View::Outdoor);
    const auto* external=bank.recording(View::External);
    require(first && outdoor && external,"Stock horn roles missing");
    require(first->samples==outdoor->samples && first->samples==external->samples &&
            first->samples.size()==13634 && first->rate==44100 &&
            first->sustainRegion->start==0 && first->sustainRegion->end==10464,"Wrong recording or sustain marker");
    require(!first->spatial && !outdoor->spatial && external->spatial && first->volume==.6f &&
            outdoor->volume==.6f && external->volume==.9f && first->gainAt(100)==1.f &&
            std::abs(external->gainAt(6.5f)-.9f*.51187199f)<1e-6f,"PC view/range mismatch");
    int seats=0,passengers=0;
    for (const auto* pco:registry.all()) {
        if (pco->className!="PlayerControlObject") continue;
        RoundAsset asset{};
        asset.templateName=pco->name;
        asset.driver=loadDriverRig(registry,pco->name);
        if (!asset.driver) continue;
        if (bank.mount(asset,0)) ++seats;
        for (std::size_t i=1;i<=asset.driver->passengers.size();++i) {
            require(!bank.mount(asset,int(i)),"A passenger inherited the driver's horn");
            ++passengers;
        }
    }
    require(seats==6 && passengers>0,"Incorrect number of stock horn drivers");
    RoundAsset humvee{};
    humvee.templateName="USJEP_HMMWV";
    humvee.driver=loadDriverRig(registry,humvee.templateName);
    humvee.position={11,2,-10}; humvee.rotation={90,0,0};
    const auto mount=bank.mount(humvee,0);
    require(mount && obf2::length(*mount-obf2::transformPoint(humvee.transform(),{0,.110645f,2.30351f}))<.0001f,
            "Moving horn origin did not follow its authored mount");
    VehicleHornControl input;
    GroundDriverCommand driving;
    auto poll=[&](bool active,bool inhibit,bool track,float trigger,bool pedals) {
        return input.sample(active,inhibit,track,trigger,driving,pedals);
    };
    require(!poll(true,false,true,.8f,false) && !poll(true,false,true,.2f,false) &&
            !poll(true,false,true,.55f,false) && poll(true,false,true,.551f,false) &&
            poll(true,false,true,.41f,false) && !poll(true,false,true,.40f,false),
            "Ordinary trigger arming or hysteresis differs");
    driving.immersive=true;
    require(!poll(true,false,true,.8f,true) && poll(true,false,true,.8f,false),
            "Right trigger ownership disagrees with throttle mode");
    driving.horn=true;
    require(poll(true,false,false,.2f,true) && !poll(true,true,true,1.f,true) &&
            !poll(false,false,true,1.f,true),"Wheel horn, control chord or focus mismatch");
    auto reference=renderTrace(bank,48000,67200);
    for (const int rate:{48000,47999,44100}) {
        auto contiguous=renderTrace(bank,rate,rate*2);
        for (const int chunk:{13,257,1280}) require(contiguous==renderTrace(bank,rate,chunk),
                                                   "Callback size changed the horn timeline");
    }
    VehicleHornAudio live;
    std::array<float,64> samples{};
    live.publish(first,0,true,0,0,0);live.mix(samples,44100);live.mute();
    samples.fill(0.f);live.mix(samples,44100);
    require(std::none_of(samples.begin(),samples.end(),[](float f){return f!=0.f;}),"Mute left an active voice");
    live.publish(first,0,true,0,0,12);live.mix(samples,44100);
    require(std::any_of(samples.begin(),samples.end(),[](float f){return f!=0.f;}),"Voice failed to restart after mute");
    std::ofstream out(argv[3],std::ios::binary);
    out.write(reinterpret_cast<const char*>(reference.data()),reference.size()*sizeof(float));
    require(bool(out),"Could not write replay");
    std::cout<<"Drivers "<<seats<<", excluded passenger positions "<<passengers<<", stereo frames "
             <<reference.size()/2<<", PC release frames "<<first->samples.size()-first->sustainRegion->end<<"\n";
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<"\n";return 1; }
