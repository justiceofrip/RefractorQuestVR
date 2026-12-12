#pragma once
#include "game_voices.h"
#include "map_ambience.h"
#include "menu_music.h"
#include "vehicle_cabin.h"
#include "vehicle_horn.h"
#include "world_car_audio.h"
#include "helicopter_sound.h"
#include "fixed_wing_audio.h"

// Shared by the AAudio callback and the desktop stereo readback.
inline size_t mixGameOutput(std::span<float> stereo,int rate,GameVoices& voices,MenuMusic& music,
                          MapAmbientPlayer* ambience,float effectsVolume,
                          VehicleCabinPlayer* cabin=nullptr,const VehicleCabinBank* bank=nullptr,WorldCarAudio* cars=nullptr,
                          VehicleHornAudio* horn=nullptr,HelicopterAudio* helicopters=nullptr,FixedWingAudio* jets=nullptr){
    std::fill(stereo.begin(),stereo.end(),0.f);
    voices.mix(stereo,rate);
    if(ambience)ambience->mix(rate,stereo);
    if(cabin&&bank)cabin->mix(*bank,rate,stereo);
    if(cars)cars->mix(stereo,rate);
    if(horn)horn->mix(stereo,rate);
    if(helicopters)helicopters->mix(stereo,rate);
    if(jets)jets->mix(stereo,rate);
    if(effectsVolume!=1.f)for(auto& sample:stereo)sample*=effectsVolume;
    size_t musicFrames=music.mix(stereo,rate);
    for(auto& sample:stereo)sample=std::clamp(sample,-1.f,1.f);
    return musicFrames;
}
