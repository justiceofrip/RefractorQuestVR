#include "vehicle_cabin.h"
#include "game_mix.h"
#include "obf2/session/remote_world.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

static void require(bool condition,const char* message){
 if(!condition)throw std::runtime_error(message);
}
int main(int argc,char** argv)try{
 if(argc<2||argc>3)throw std::runtime_error("vehicle_cabin_checks DATA [OUTPUT_F32_STEREO]");
 std::filesystem::path data(argv[1]);std::string error;obf2::FileSystem files;
 if(!files.mountArchive(data/"Objects_server.zip","objects",&error)||!files.mountArchive(data/"Map_audio.zip","",&error))throw std::runtime_error(error);
 const auto registry=obf2::session::buildRegistry(files);
 VehicleCabinBank bank;bank.load(files,registry,VehicleSoundTweaks(files));
 std::vector<RoundAsset> assets{{0,0,0,"USJEP_HMMWV",{}, {},loadDriverRig(registry,"USJEP_HMMWV")}};
 const auto& vehicle=assets.front();
 require(vehicle.driver.has_value(),"Original Humvee driver rig missing");
 const auto driver=bank.trackFor(vehicle,0);
 require(driver!=0,"Missing Humvee driver cabin");
 const auto& track=bank.tracks.at(driver-1);
 const auto& clip=bank.recordings.at(track.recording);
 require(clip.channels==2&&clip.rate==22050&&std::abs(track.pitch-1.2f)<1e-6f,"Humvee stereo asset or authored pitch");
 require(track.gain(0)==0&&std::abs(track.gain(30.f)-.16f)<1.e-6f,"PC cabin speed endpoints");
 const float halfSpeed=.1f+30.f*(.003f+.756f)*.5f;
 require(std::abs(track.gain(halfSpeed)-.08f)<1e-6f&&std::abs(track.gain(-halfSpeed)-.08f)<1e-6f,"Original velocity magnitude and linear envelope");
 for(const auto* name:{"jep_vodnik","jep_vodnik_codriver","jep_vodnik_rearpassenger"}){
  const auto& cabin=bank.tracks.at(bank.seats.at(name)-1);
  require(std::abs(cabin.volume-.16f)<1e-6f && std::abs(cabin.pitch-1.2f)<1e-6f,
          "Vodnik occupied seat differs from original mix");
 }
 int codriver=-1,empty=0;
 for(size_t i=0;i<vehicle.driver->passengers.size();++i){
  auto id=bank.trackFor(vehicle,int(i)+1);
  if(id){
   require(bank.tracks[id-1].recording==track.recording&&vehicle.driver->passengers[i].name=="usjep_hmmwv_codriver","Original crew seat ambient ownership");
   codriver=int(i)+1;
  }else ++empty;
 }
 require(codriver>0&&empty>0,"Missing original crew references");
 VehicleCabinPlayer player;
 auto block=[&](int frames){std::vector<float> out(frames*2);player.mix(bank,48000,out);return out;};
 auto silent=[](const auto& sample){return std::all_of(sample.begin(),sample.end(),[](float n){return n==0;});};
 require(silent(block(200)),"Unoccupied cabin audible");
 player.publish(bank,assets,0,0,std::nullopt);require(silent(block(50)),"Missing hull speed produced running cabin");
 player.mute();player.publish(bank,assets,0,0,halfSpeed);
 const size_t length=clip.samples.size()/2;
 const int frames=int(double(length)*48000/(clip.rate*track.pitch))+384;
 const auto out=block(frames);
 if(argc==3){
  std::ofstream capture(argv[2],std::ios::binary);
  capture.write(reinterpret_cast<const char*>(out.data()),out.size()*sizeof(float));
  if(!capture)throw std::runtime_error("Could not save cabin readback");
 }
 double maximum=0,stereoDifference=0;
 const double step=double(clip.rate)*track.pitch/48000;
 for(int i=0;i<frames;++i){
  const double cursor=std::fmod(i*step,double(length));
  size_t a=size_t(cursor),b=(a+1)%length;
  for(int c=0;c<2;++c){
   const float reference=std::lerp(clip.samples[a*2+c],clip.samples[b*2+c],float(cursor-a))*.08f;
   maximum=std::max(maximum,double(std::abs(out[2*i+c]-reference)));
  }
  stereoDifference+=std::abs(out[2*i]-out[2*i+1]);
 }
 require(maximum<.00002&&stereoDifference>1.,"Native stereo samples, pitch, or loop seam differ");
 player.publish(bank,assets,0,codriver,halfSpeed);auto restart=block(512);
 require(std::equal(restart.begin(),restart.end(),out.begin()),"Changed seat did not start its own ambient voice");
 for(size_t i=0;i<vehicle.driver->passengers.size();++i){
  if(int(i)+1==codriver)continue;
  player.publish(bank,assets,0,int(i)+1,halfSpeed);require(silent(block(256)),"Empty PCO slot heard the driver's sound");
 }
 player.publish(bank,assets,0,0,halfSpeed);player.mute();require(silent(block(512)),"Leaving the Humvee did not silence cabin");
 GameVoices voices;MenuMusic music;
 auto mixed=[&](float effectsGain){
  std::vector<float> buf(4096);
  mixGameOutput(buf,48000,voices,music,nullptr,effectsGain,&player,&bank);
  return buf;
 };
 player.publish(bank,assets,0,0,halfSpeed);const auto full=mixed(1);
 require(std::equal(full.begin(),full.end(),out.begin()),"Callback path changed native cabin samples");
 player.mute();player.publish(bank,assets,0,0,halfSpeed);const auto half=mixed(.5f);
 for(size_t i=0;i<full.size();++i)require(std::abs(half[i]-.5f*full[i])<.000001f,"Effects slider did not apply to cockpit");
 require(silent(mixed(0)),"Effects mute left the cockpit audible");
 std::cout<<"CABIN PASS seats "<<bank.seats.size()<<" distinct recordings "<<bank.recordings.size()
          <<" Humvee driver/codriver "<<0<<"/"<<codriver<<" other seats "<<empty
          <<" input frames "<<length<<" stereo output frames "<<frames<<" max absolute deviation "<<maximum
          <<" channel difference "<<stereoDifference<<'\n';
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
