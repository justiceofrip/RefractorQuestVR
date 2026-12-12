#pragma once
#include <array>
#include "obf2/core/math.h"
#include <map>
#include <string>
#include <vector>

struct SoldierAnimationFrame {
    unsigned first,second;
    float weight;
};
SoldierAnimationFrame soldierCycleFrame(float elapsedOrDistance,unsigned loopLength,float cycle);
SoldierAnimationFrame soldierOneShotFrame(float frame,unsigned count);
enum class ProneDirection : unsigned { Still,Forward,Backward,Left,Right };
ProneDirection soldierProneDirection(float speed,float side,float forward);
struct SoldierProneTransition {
    bool active=false;
    float frame=0,weight=1,elapsed=0;
    bool fadeFromProne=false;
    ProneDirection direction=ProneDirection::Still;
    unsigned blendStance=2;
};

struct MaterialContact {float fraction=2;int material=-1;};
inline constexpr float standingTrackingHeight=1.65f;
struct PlayerHitPose {
    unsigned kit=0;
    float yaw=0,age=0,walkDistance=0,walkSpeed=0;
};
struct SoldierHitProfile {
    struct Bone {std::string name;int material;float radius;};
    struct Segment {obf2::Vec3f start,end;};
    unsigned loopLength;
    std::vector<Bone> bones;
    std::vector<Segment> frames;
    unsigned stances=1;
    bool visuallyPosed=false;
    unsigned proneFrames=0;
    float proneFps=24,reverseFade=0;
    struct Clip {unsigned frames=0,offset=0;float fade=0;};
    std::array<Clip,5> proneClips{};
    unsigned extraFrames=0;
    std::array<float,3> cameraY{};
    std::array<float,3> sampleSpeeds{1.5f,1.5f,1.5f};
    // Alternating idle periods (seconds) and stride lengths (metres).
    std::array<float,6> cycles{2,3,2,3,2,3};
    float trackedStance(float eyeDelta)const;
    float boundRadius=0;
    MaterialContact trace(obf2::Vec3f from,obf2::Vec3f to,obf2::Vec3f feet,float yaw,
                      float idleSeconds,float walkDistance,float walkSpeed,float stance=0,
                      const SoldierProneTransition& transition={})const;
};
using SoldierHitProfiles=std::map<std::string,SoldierHitProfile>;
SoldierHitProfiles readSoldierHitProfiles(const std::string& filename);

class SoldierDamageMaterials {
public:
    void load(const std::string& settings);
    float multiplier(int projectile,int body)const;
    const auto& contactSounds()const{return sounds;}
    const auto& footstepSounds()const{return footsteps;}
private:
    std::map<std::pair<int,int>,float> pairs;
    std::map<std::pair<int,int>,std::string> sounds;
    std::map<int,std::array<std::string,4>> footsteps;
};
