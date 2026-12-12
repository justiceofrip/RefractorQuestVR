#pragma once
#include "footstep_sound.h"
#include "soldier_hit.h"
#include "vehicle_sound_tweaks.h"
#include "obf2/anim/system.h"

class PlayerFootsteps {
public:
    struct ActiveLoop {
        const obf2::anim::Bundle* bundle;
        float time=0,rate=1,fade=0;
        bool requested=false;
    };
    struct Clock {
        std::vector<ActiveLoop> loops;
        const obf2::anim::System* previous=nullptr;
        FootstepSoundState state;
        std::map<const SoldierVoiceBank*,int> lastClip;
    };
    std::optional<PlayerFootstepCue> tickBot(Clock&,std::string_view soldier,obf2::Vec3f position,
        obf2::Vec3f velocity,float yaw,unsigned pose,bool grounded,int material,float dt,float runSpeed);
    void loadRecordings(obf2::FileSystem&,const obf2::game::Registry&,const VehicleSoundTweaks&,
                        const SoldierDamageMaterials&);
    void addItem(obf2::FileSystem&,const obf2::game::ObjectTemplate&);
    void addSoldier(obf2::FileSystem&,const obf2::game::ObjectTemplate&,const VehicleSoundTweaks&);
    void reset();
    std::optional<PlayerFootstepCue> tick(std::string_view item,obf2::Vec3f position,obf2::Vec3f velocity,
                                          float yaw,unsigned pose,bool sprint,bool grounded,int material,float dt,float runSpeed);
private:
    struct Gait {
        obf2::anim::System graph;
        std::map<std::string,float> durations;
    };
    struct Recording {
        SoldierVoiceBank bank;
        FootstepEnvelope volume,pitch;
    };
    std::map<std::string,std::array<Recording,3>> swimmer;
    std::map<std::string,Gait> gaits;
    std::map<std::string,Recording> recordings;
    std::map<int,std::array<Recording*,4>> surfaces;
    Clock local;
    std::map<std::string,Gait> soldierGaits;
    void loadGait(obf2::FileSystem&,const std::string& id,const std::string& script,std::map<std::string,Gait>&);
    std::optional<PlayerFootstepCue> advance(Clock&,const Gait*,bool thirdPerson,std::string_view,
        obf2::Vec3f,obf2::Vec3f,float,unsigned,bool,bool,int,float,float);
    float crouchStrideScale=1.7f,proneStrideScale=3.f;
    std::uint32_t random=1;
    unsigned draw();
};
