#pragma once
#include <aaudio/AAudio.h>
#include <array>
#include <atomic>
#include "weapon_state.h"
#include "map_ambience.h"
#include "game_voices.h"
#include "menu_sounds.h"
#include "vehicle_cabin.h"
#include "vehicle_horn.h"
#include "world_car_audio.h"
#include "helicopter_sound.h"
#include "fixed_wing_audio.h"
#include "menu_music.h"
#include <memory>

// SPSC events from render thread; allocation-free mixing on AAudio callback.
class NativeAudio {
public:
    ~NativeAudio(){stop();}
    MenuMusic music;
    WorldCarAudio cars;
    HelicopterAudio helicopters;
    FixedWingAudio jets;
    VehicleHornAudio horn;
    void setEffectsVolume(float value){
        if(std::isfinite(value))effectsVolume.store(std::clamp(value,0.f,1.f),std::memory_order_relaxed);
    }
    bool start(const MapAmbience* ambient=nullptr,const VehicleCabinBank* bank=nullptr,std::size_t spawners=0,const HelicopterSoundBank* rotorBank=nullptr,const FixedWingSoundBank* jetBank=nullptr);
    void cockpit(const std::vector<RoundAsset>& assets,std::optional<std::size_t> occupied,int seat,std::optional<float> speed){
        if(cabinBank)cabin.publish(*cabinBank,assets,occupied,seat,speed);
    }
    void listener(obf2::Vec3f position,obf2::Vec3f right);
    void muteAmbience();
    // The caller owns immutable clips until after stop(). Equipment lives in
    // stable map nodes, so switching a kit cannot invalidate an active voice.
    void play(const PcmClip& clip,float gain=1,float pan=0,int delayTicks=0,unsigned handlingSource=0,float pitch=1){
        voices.play(clip,GameVoices::Group::World,gain,pan,delayTicks,handlingSource,pitch);
    }
    void playHeld(const PcmClip& clip){voices.play(clip,GameVoices::Group::HeldItem);}
    void playMenu(const MenuSounds& bank,const std::string& id,std::minstd_rand& random){if(stream)bank.play(id,voices,random);}
    void suspend(){music.setFocused(false);muteAmbience();silence();voices.cancel(GameVoices::Group::Menu);}
    void stopHeld(){voices.cancel(GameVoices::Group::HeldItem);}
    void silence(){helicopters.mute();horn.mute();cars.mute();cabin.mute();stopHeld();voices.cancel(GameVoices::Group::World);}
    void recoverIfDisconnected();
    void stop();
private:
    static aaudio_data_callback_result_t callback(AAudioStream*,void*,void*,int32_t);
    static void errorCallback(AAudioStream*,void*,aaudio_result_t);
    AAudioStream* stream=nullptr;
    GameVoices voices;
    VehicleCabinPlayer cabin;
    const VehicleCabinBank* cabinBank=nullptr;
    const HelicopterSoundBank* rotorBankRef=nullptr;
    const FixedWingSoundBank* jetBankRef=nullptr;
    std::size_t carSpawners=0;
    std::atomic<bool> streamLost{false};
    std::atomic<float> effectsVolume{1.f};
    int sampleRate=48000;
    MapAmbientPlayer ambientPlayer;
};
