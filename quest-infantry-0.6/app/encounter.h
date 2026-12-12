#pragma once
#include <functional>
#include "round_scores.h"
#include "weapon_state.h"
#include "soldier_hit.h"
#include <vector>
#include "obf2/core/math.h"

// Deliberately small, deterministic local encounter. These are practice rules,
// not an implementation of BF2's AI, material damage or network authority.
enum class EncounterPhase { Practice, Countdown, Fighting, Won, Dead, Intermission, Secure };
enum class EnemyBehavior { Patrol, Investigate, Approach, Attack };
struct Enemy {
    obf2::Vec3f feet{};
    int team=1,kit=0;
    int rescueTarget=-1;
    bool assisting=false;
    float rescueThink=0,paddleWindup=0,paddleCharge=1;
    bool deathCharged=false;
    int goal=0;
    unsigned lifeId=0;
    float health=100, yaw=0, age=0, deadTime=0, cooldown=0, windup=0;
    obf2::Vec3f aim{};
    unsigned shots=0;
    EnemyBehavior behavior=EnemyBehavior::Patrol;
    BotSoldierPose pose=BotSoldierPose::Standing;
    SoldierProneTransition postureChange;
    obf2::Vec3f horizontalVelocity{};
    unsigned animationStance()const{
        return postureChange.active?postureChange.blendStance:unsigned(pose);
    }
    std::vector<obf2::Vec3f> path;
    size_t waypoint=0;
    float requestedMoveSpeed=0;
    float think=0,memory=0,speed=0,walkDistance=0,strideDistance=0,walkBlend=0;
    obf2::Vec3f lastSeen{};
    unsigned patrol=0;
};
struct EnemyHit {int index=-1;float fraction=1;obf2::Vec3f point{};int material=-1;};
struct EnemyShot {obf2::Vec3f from,to;bool damaged=false;int team=1,kit=0,weaponSlot=0;};
struct BotWeaponCue {BotWeaponSound type;int team,kit,slot;obf2::Vec3f position;unsigned handlingSource=0;};
struct BotTracer {obf2::Vec3f from,to;int team,kit,slot;};
struct SoldierVoiceEvent {SoldierVoice type;int team,kit;obf2::Vec3f feet;bool local;};
struct EncounterFrame {std::vector<EnemyShot> shots;bool died=false,won=false,waveStarted=false,revived=false,playerHit=false;std::vector<BotTracer> tracers;std::vector<SoldierVoiceEvent> voices;std::vector<BotWeaponCue> weaponCues;std::vector<MaterialImpact> impacts;};
struct BotGroundMotion {
    float radius,height;
    std::function<void(size_t,Enemy&,float)> advance;
};
using Visibility = std::function<bool(obf2::Vec3f,obf2::Vec3f)>;
using ObstructionTrace = std::function<MaterialContact(obf2::Vec3f,obf2::Vec3f)>;
using RoutePlanner=std::function<std::vector<obf2::Vec3f>(obf2::Vec3f,obf2::Vec3f)>;
using MotionResolver=std::function<bool(obf2::Vec3f,obf2::Vec3f,obf2::Vec3f&)>;
using SpawnSelector=std::function<std::vector<obf2::Vec3f>(obf2::Vec3f,unsigned,unsigned)>;
float capsuleFraction(obf2::Vec3f from,obf2::Vec3f to,obf2::Vec3f feet,float radius,float height);
class Encounter {
public:
    void configure(const std::vector<obf2::Vec3f>& positions,float maxHealth=100,float enemyDamage=15,unsigned waves=1);
    void navigation(RoutePlanner planner,MotionResolver motion,SpawnSelector spawns);
    void requireObjective(bool required){objectiveRequired=required;}
    void objectiveCaptured(){if(state==EncounterPhase::Secure){state=EncounterPhase::Won;stateTime=0;}}
    void reset();
    using BotKitWeapons=std::array<std::array<std::array<WeaponDefinition,2>,7>,3>;
    using KitHitProfiles=std::array<std::array<const SoldierHitProfile*,7>,3>;
    void setSoldierCollision(KitHitProfiles profiles,const SoldierDamageMaterials& materials);
    void setBotPoseSpeeds(float standing,float crouching,float prone){poseSpeedScale={1,crouching/standing,prone/standing};}
    void startConquest(const std::vector<Enemy>& roster,const BotKitWeapons& weapons);
    void deployConquestPlayer();
    bool respawnActor(size_t index,obf2::Vec3f position);
    void accountDeath(size_t index);
    bool voluntaryDeath(obf2::Vec3f feet={});
    bool hurtPlayer(float amount,size_t attacker,obf2::Vec3f feet);
    RoundScores& scores(){return roundScores;}
    const RoundScores& scores()const{return roundScores;}
    struct DownEvent {size_t attacker,victim;obf2::Vec3f feet;};
    std::vector<DownEvent> takeDownEvents();
    std::vector<SoldierVoiceEvent> takeVoices(){std::vector<SoldierVoiceEvent> pending;pending.swap(voices);return pending;}
    bool hurtBot(size_t index,float amount,size_t attacker);
    bool replenishBot(size_t index,ItemKind kind,float strength);
    bool reviveBot(size_t index,size_t medic,float restoredHealth);
    bool revivePlayer(size_t medic,float restoredHealth);
    EnemyHit tracePaddles(obf2::Vec3f from,obf2::Vec3f to,float wallFraction)const;
    bool advanceMedics(float dt,obf2::Vec3f localBody,float localTimeLeft,float manDownTime,
                       const struct WeaponDefinition& paddles,float restoreRate,float runSpeed,
                       const Visibility& clear,const std::function<std::vector<obf2::Vec3f>(
                           obf2::Vec3f,obf2::Vec3f,float)>& route,const BotGroundMotion* ground=nullptr);
    EncounterFrame advanceConquest(float dt,obf2::Vec3f feet,float height,bool playerPresent,
                                   const Visibility& clear,const std::function<std::vector<obf2::Vec3f>(obf2::Vec3f,int)>& plan,float runSpeed,
                                   const std::function<std::pair<int,obf2::Vec3f>(const Enemy&)>& goal,
                                   const ObstructionTrace& wall,
                                   const PlayerHitPose& localPose={},const BotGroundMotion* ground=nullptr);
    void start();
    bool respawn();
    EncounterFrame advance(float elapsed,obf2::Vec3f playerFeet,float playerHeight,const Visibility& clear);
    EnemyHit trace(obf2::Vec3f from,obf2::Vec3f to,float wallFraction=1) const;
    bool damage(int enemy,float amount);
    bool heal(float amount);
    void pause();
    const std::vector<Enemy>& enemies() const{return actors;}
    EncounterPhase phase() const{return state;}
    float health() const{return playerHealth;}
    float maximumHealth() const{return maxHealth;}
    float timer() const{return stateTime;}
    float hitFlash() const{return hurt;}
    unsigned kills() const{return killed;}
    unsigned totalKills() const{return totalKilled;}
    unsigned wave() const{return currentWave;}
    unsigned waves() const{return waveLimit;}
    unsigned generation() const{return spawnGeneration;}
    unsigned damageEvents() const{return received;}
    bool alive() const{return state!=EncounterPhase::Dead;}
private:
    KitHitProfiles hitProfiles{};
    std::array<float,3> poseSpeedScale{1,1,1};
    const SoldierDamageMaterials* damageMaterials=nullptr;
    MaterialContact traceActor(size_t index,obf2::Vec3f from,obf2::Vec3f to)const;
    struct BotCombat {
        std::array<WeaponState,2> weapons;
        int target=-2, selected=0;
        bool trigger=false;
        void reset();
    };
    struct BotProjectile {
        obf2::Vec3f origin,position,velocity;
        float remaining;
        size_t shooter;
        int team,slot;
        bool tracer;
    };
    std::vector<BotCombat> combatants;
    std::vector<BotProjectile> fired;
    std::minstd_rand shotRandom;
    void fireBot(size_t index,float dt,obf2::Vec3f player,float height,bool present,
                 const Visibility& clear,EncounterFrame& frame,bool wasStationary);
    void advanceBotProjectiles(float dt,obf2::Vec3f player,float height,bool present,
                              const ObstructionTrace& wall,EncounterFrame& frame,
                              const PlayerHitPose& localPose);
    std::vector<Enemy> actors;
    RoundScores roundScores;
    std::vector<DownEvent> downs;
    std::vector<SoldierVoiceEvent> voices;
    obf2::Vec3f lastPlayerDown{};
    std::vector<obf2::Vec3f> initialSpawns;
    RoutePlanner planner;
    MotionResolver motion;
    SpawnSelector spawns;
    void spawn(const std::vector<obf2::Vec3f>& positions);
    void moveEnemy(size_t index,float dt,obf2::Vec3f playerFeet,bool visible);
    EncounterPhase state=EncounterPhase::Practice;
    float maxHealth=100,shotDamage=15,playerHealth=100,stateTime=0,hurt=0;
    unsigned killed=0,received=0;
    unsigned currentWave=1,waveLimit=1,totalKilled=0,spawnGeneration=0;
    bool objectiveRequired=false,conquest=false;
};
