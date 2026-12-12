#pragma once
#include <array>
#include "wave_region.h"
#include <random>
#include <map>
#include <string>
#include <vector>
#include "obf2/core/math.h"
#include "particle_template.h"
namespace obf2 {
class FileSystem;
namespace game { class Registry; class ObjectTemplate; }
}

// First native weapon adapter. Unsupported BF2 behavior is documented in
// WEAPON-STATUS.txt; this is not a replacement for the full engine weapon class.
struct PcmClip {
    std::vector<float> samples;
    int rate=0,channels=0,loopCount=1;
    float volume=1,pitch=1,referenceDistance=1,rolloff=1;
    bool spatial=false;
    std::string assetPath;
    std::optional<WaveRegion> sustainRegion;
    float gainAt(float distance)const;
};
PcmClip readPcmWave(obf2::FileSystem& files,const std::string& filename);
struct SoundPropagation {
    float threshold=5,factor=1;
    void load(obf2::FileSystem& files);
    int delayTicks(const PcmClip& clip,float metres)const;
};
enum class SoldierVoice { Injury, Death, Revive };
struct SoldierVoiceBank {
    std::vector<PcmClip> clips;
    obf2::Vec3f offset{};
};
struct PlayerFootstepCue {
    const PcmClip* clip=nullptr;
    obf2::Vec3f position{};
    float volume=1,pitch=1;
    int material=-1,slot=-1;
};

struct SoundTemplateTweak {
    float volume=1, pitch=1, minDistance=1, halfVolumeDistance=1;
};
SoldierVoiceBank loadVoiceBank(obf2::FileSystem&,const obf2::game::ObjectTemplate&,SoundTemplateTweak tweak={});
SoldierVoiceBank loadInjuryVoice(obf2::FileSystem&);
obf2::game::Registry readSoldierSoundRoles(obf2::FileSystem&,const obf2::game::ObjectTemplate&);
std::array<SoldierVoiceBank,2> loadSoldierVoices(obf2::FileSystem&,const obf2::game::ObjectTemplate&);
enum class WeaponSound { Fire, Reload, Empty, Deploy, SwitchFireRate, Count };
enum class BotWeaponSound { Fire, Reload, Deploy, Count };
using BotWeaponSounds=std::array<PcmClip,static_cast<size_t>(BotWeaponSound::Count)>;
BotWeaponSounds loadBotWeaponSounds(const obf2::game::Registry&,obf2::FileSystem&,const obf2::game::ObjectTemplate&);
enum class ItemKind { Gun, Knife, Grenade, Smoke, Rocket, Launcher, Claymore, Mine, C4, Medkit, Ammokit, Defibrillator, Wrench };
struct MuzzleLightDefinition {
    obf2::Vec3f colour{};
    float inner=0,outer=0,intensity=0;
    obf2::Vec3f itemPosition{};
};
struct FirstPersonFlash {
    std::string geometry;
    obf2::Mat4 attachment=obf2::Mat4::identity();
    float lifetime=0,sizeMin=1,sizeMax=1,rollMin=0,rollMax=0,rollSnap=0;
};
MuzzleLightDefinition muzzleLightFor(const obf2::game::Registry&,const obf2::game::ObjectTemplate&);
struct ActiveMuzzleLight {obf2::Vec3f point;MuzzleLightDefinition light;float life=0;};
struct DamageFalloff {
    float minimum=0, start=0, end=0;
    float at(float base,float distance)const;
};
struct TracerDefinition {
    std::string mesh;
    int interval=0;
    bool visible(unsigned shot)const{return !mesh.empty() && interval>0 && shot>0 && shot%interval==0;}
};
obf2::Vec3f shotDirection(obf2::Vec3f aim,float deviationDegrees,std::minstd_rand& random);
struct WeaponHudDefinition {
    bool showInfo=true, showAmmo=true, showClips=true, hasMag=true, hasFireRate=true;
};
enum class BotSoldierPose : unsigned { Standing,Crouching,Lying };
struct WeaponDefinition {
    WeaponHudDefinition hud;
    MuzzleLightDefinition muzzleLight;
    std::vector<FirstPersonFlash> firstPersonFlashes;
    std::vector<questmap::HeldSpriteLayer> firstPersonSprites;
    std::string name, projectile, icon, label, abilityIcon;
    ItemKind kind=ItemKind::Gun;
    float rpm=0, velocity=0, reloadSeconds=0, lifetime=0, damage=0;
    DamageFalloff falloff;
    TracerDefinition tracer;
    float pelletDeviation=0, baseDeviation=0, aiMinRange=0, aiMaxRange=0;
    BotSoldierPose aiFiringPose=BotSoldierPose::Standing;
    int capacity=0, magazines=0;
    // BF2 counts the loaded magazine in ammo.nrOfMags. A negative count is unlimited.
    int startingReserves() const { return magazines>0 ? magazines-1 : magazines; }
    int projectileMaterial=-1;
    int itemIndex=0,model=0,pellets=1,reloadAmount=0,maxPlaced=5,burstSize=3;
    float gravityModifier=0.f;
    float explosionRadius=0,explosionDamage=0,triggerRadius=0,triggerAngle=180,abilityStrength=0,abilityRadius=0;
    float firstReloadExtra=0,lastReloadExtra=0,launchDelay=0,armingTime=0;
    float reviveHealth=0,reviveAiRange=0;
    float abilityCost=0, abilityDrain=0, pickupStrength=0, minimumReloadDelay=0;
    bool supplyBag() const { return kind==ItemKind::Medkit || kind==ItemKind::Ammokit; }
    bool replenishingAmmo=false;
    bool autoReload=false;
    std::vector<int> fireModes{0}; // Native values: 0 single, 1 burst, 2 automatic.
    obf2::Vec3f muzzle{}; // BF2 weapon coordinates, +Z forward.
    std::array<PcmClip,static_cast<size_t>(WeaponSound::Count)> sounds;
};
WeaponDefinition loadM16Definition(const obf2::game::Registry&, obf2::FileSystem&);
WeaponDefinition loadItemDefinition(const obf2::game::Registry&,obf2::FileSystem&,const std::string& name,bool loadSounds=true);
struct EngagementRange {float minimum=-1,maximum=-1;BotSoldierPose firingPose=BotSoldierPose::Standing;};
std::map<std::string,EngagementRange> loadInfantryEngagements(obf2::FileSystem&);

struct MaterialImpact {obf2::Vec3f point;int projectile,surface;bool soldier=false;};
struct WeaponFrame {
    bool shot=false, empty=false, reloadStarted=false, reloadFinished=false;
    unsigned shotCount=0;
    std::vector<MaterialImpact> impacts;
    bool gunProjectileCreated=false;
};
class WeaponState {
public:
    WeaponDefinition definition;
    int ammo=0, spareMagazines=0;
    float reloadRemaining=0, cooldown=0;
    unsigned shots=0, reloads=0;
    unsigned fireMode=0;
    bool autoReloadEnabled=false; // Player preference, separate from forced gadget reload.
    float reserveFraction=0; // Fractional supply toward the next magazine or loose round.
    void reset();
    void cancelInput();
    void releaseTrigger();
    void holster();
    bool cycleFireMode();
    bool replenishReserves(float percent);
    bool manualRefill(bool singleRound);
    bool manualRefill(bool singleRound,int expectedAmmo,int expectedReserves);
    WeaponFrame advance(float elapsed, bool triggerHeld, bool reloadPressed, bool canUse=true,
                        bool manualOwnsReload=false,bool manualBlocksFire=false);
private:
    bool commitRefill(int amount);
    bool triggerWasHeld=false;
    bool releaseRequired=false;
    unsigned burst=0;
    float minimumReloadRemaining=0;
};
