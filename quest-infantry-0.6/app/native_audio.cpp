#include "native_audio.h"
#include "game_mix.h"
#include <algorithm>
#include <cmath>
#include <android/log.h>
bool NativeAudio::start(const MapAmbience* ambient,const VehicleCabinBank* bank,std::size_t spawners,const HelicopterSoundBank* rotorBank,const FixedWingSoundBank* jetBank){
    if(stream && !streamLost.load(std::memory_order_acquire) &&
       ambient==ambientPlayer.source()&&bank==cabinBank&&cars.capacity()==spawners&&
       rotorBank==rotorBankRef&&jetBank==jetBankRef){muteAmbience();silence();return true;}
    stop();silence();
    streamLost.store(false,std::memory_order_release);
    ambientPlayer.configure(ambient);cabinBank=bank;rotorBankRef=rotorBank;jetBankRef=jetBank;carSpawners=spawners;
    cars.configure(spawners);helicopters.configure(rotorBank);jets.configure(jetBank);
    muteAmbience();
    AAudioStreamBuilder* builder=nullptr;
    if(AAudio_createStreamBuilder(&builder)!=AAUDIO_OK)return false;
    AAudioStreamBuilder_setDirection(builder,AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder,AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder,2);
    AAudioStreamBuilder_setSampleRate(builder,48000);
    AAudioStreamBuilder_setPerformanceMode(builder,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder,AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setUsage(builder,AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setDataCallback(builder,callback,this);
    AAudioStreamBuilder_setErrorCallback(builder,errorCallback,this);
    const auto result=AAudioStreamBuilder_openStream(builder,&stream);AAudioStreamBuilder_delete(builder);
    if(result!=AAUDIO_OK){stream=nullptr;return false;}
    sampleRate=AAudioStream_getSampleRate(stream);
    if(AAudioStream_getFormat(stream)!=AAUDIO_FORMAT_PCM_FLOAT||AAudioStream_getChannelCount(stream)!=2){stop();return false;}
    if(AAudioStream_requestStart(stream)!=AAUDIO_OK){stop();return false;}
    __android_log_print(ANDROID_LOG_INFO,"BF2Quest","AUDIO original BF2 samples ready rate=%d stereo",sampleRate);return true;
}
void NativeAudio::recoverIfDisconnected(){
    if(!streamLost.load(std::memory_order_acquire))return;
    const auto* ambient=ambientPlayer.source();
    const auto* bank=cabinBank;
    const auto spawners=carSpawners;
    const auto* rotor=rotorBankRef;
    const auto* jet=jetBankRef;
    start(ambient,bank,spawners,rotor,jet);
}
void NativeAudio::errorCallback(AAudioStream*,void* context,aaudio_result_t error){
    if(error==AAUDIO_ERROR_DISCONNECTED){
        static_cast<NativeAudio*>(context)->streamLost.store(true,std::memory_order_release);
    }
}
void NativeAudio::listener(obf2::Vec3f position,obf2::Vec3f right){
    ambientPlayer.listener(position,right);
}
void NativeAudio::muteAmbience(){
    jets.mute();helicopters.mute();cars.mute();cabin.mute();
    ambientPlayer.mute();
}
void NativeAudio::stop(){
    if(stream){AAudioStream_requestStop(stream);AAudioStream_close(stream);stream=nullptr;}
    voices.reset();
    horn.mute();jets.configure(nullptr);helicopters.configure(nullptr);cars.configure(0);cabin.mute();cabinBank=nullptr;rotorBankRef=nullptr;jetBankRef=nullptr;carSpawners=0;ambientPlayer.configure(nullptr);
}
aaudio_data_callback_result_t NativeAudio::callback(AAudioStream*,void* context,void* output,int32_t count){
    auto& self=*static_cast<NativeAudio*>(context);auto* out=static_cast<float*>(output);
    mixGameOutput({out,size_t(count)*2},self.sampleRate,self.voices,self.music,&self.ambientPlayer,
                  self.effectsVolume.load(std::memory_order_relaxed),&self.cabin,self.cabinBank,&self.cars,&self.horn,&self.helicopters,&self.jets);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
