#pragma once
#include "ground_engine_telemetry.h"
#include "obf2/server/soldier_audio_surface.h"
#include <functional>
#include "jet_surface_pose.h"
#include "rotor_phase.h"
#include "wing_control.h"
#include "level_choice.h"
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include "weapon_state.h"
#include "equipment.h"
#include "encounter.h"
#include "objective.h"
#include "original_hud.h"
#include "round_asset.h"
#include "map_ambience.h"
#include "vehicle_cabin.h"
#include "helicopter_sound.h"
#include "fixed_wing_audio.h"
#include "vehicle_horn.h"
#include "car_engine_recordings.h"
#include "projectile_world.h"
#include "vehicle_countermeasure_pose.h"
#include "combat_systems.h"
#include "general_options.h"

struct AircraftStickFrame {float x=0,y=0,speed=300.f;bool boost=false,utility=false;};
struct WorldPoint { float x = 0, y = 0, z = 0; };
struct SoldierLighting {
    obf2::Vec3f sky,ambient,sun,direction,center;
    float size=0,bias=0;
    std::vector<std::byte> groundMap;
};
struct ShotVisual {WorldPoint from,to,normal;float life=0;bool impact=false;bool enemy=false;const TracerDefinition* tracer=nullptr;};
struct SupplyBag {
    obf2::Vec3f position{}, velocity{}; // BF2 world space.
    ItemKind kind=ItemKind::Medkit;
    int model=0;
    float radius=0, strength=0, armRemaining=0, life=0, yaw=0;
    bool resting=false, ownerCanCollect=false;
};

// Android/VR adapter. The engine keeps BF2's +Z-forward coordinates; the
// renderer uses OpenXR's -Z-forward coordinates relative to the scene origin.
class Bf2World {
public:
    Bf2World();
    ~Bf2World();
    Bf2World(const Bf2World&) = delete;
    Bf2World& operator=(const Bf2World&) = delete;
    using LoadProgress=std::function<void(double,const char*)>;
    void load(const std::string& dataDirectory, WorldPoint origin,LoadProgress progress={},const LevelChoice& map=karkand);
    void reset();
    void beginRound();
    const ConquestRound& round()const;
    const std::vector<RoundAsset>& roundAssets()const;
    bool inVehicle()const;
    std::optional<std::size_t> occupiedVehicleIndex()const;
    int occupiedSeat()const; // Zero is the driver, -1 is on foot.
    bool selectVehicleSeat(int index);
    bool personalWeaponSeat()const;
    bool aimedVehicleSeat()const;
    bool freeLookSeat()const;
    int vehicleWeaponGroup()const;
    bool nextVehicleWeapon();
    bool fireVehicleWeapon(bool triggerHeld,WorldPoint aimOrigin,WorldPoint aimDirection);
    float occupiedVehicleHealthFraction()const;
    int playerTeam()const;
    void setPlayerTeam(int team);
    void applyGeneralOptions(const GeneralOptions& options);
    bool parachuteOpen()const;
    void setAutoParachute(bool enabled);
    const std::vector<refractor::ExplosionEvent>& recentExplosions()const;
    const std::vector<refractor::SmokeCloud>& smokeClouds()const;
    void advanceCountermeasures(float elapsed,bool input);
    const std::vector<VehicleCountermeasurePose>& countermeasurePoses()const;
    std::int64_t countermeasureTimeNs()const;
    const std::vector<VehicleSpritePose>& jetBoostSprites()const;
    // Returns the camera in BF2 axes relative to the renderer's map origin.
    obf2::Mat4 vehicleCamera()const;
    bool useVehicle(float& exitHeading);
    void advanceGroundDrive(float elapsed,float steering,float throttle,bool suppressInput,
                            GroundDriveObserver observer=nullptr,void* observerContext=nullptr,
                            GroundDriveSources sources=GroundDriveSources::Occupied);
    std::optional<obf2::Vec3f> occupiedVehicleVelocity() const;
    std::optional<obf2::Vec3f> audioListenerVelocity() const;
    std::optional<GroundEngineTelemetry> occupiedGroundEngine() const;
    void sampleGunnerCamera(float seconds,const std::array<float,2>& countsPerSecond);
    void advanceAircraftDrive(float elapsed, float throttleStick, bool suppressInput,
                              JetPilotAxes pilot={}, const AircraftStickFrame* rightStick=nullptr,
                              AircraftSoundObserver observer=nullptr,void* context=nullptr);
    const JetSurfacePoses& jetSurfacePoses() const;
    const RotorFrames& rotorFrames() const;
    unsigned assetRevision()const;
    bool awaitingSpawn()const;
    void pause();
    void advance(float elapsed, float forward, float strafe, float xrHeading,
                 bool jumpPressed, bool sprintHeld,float trackedEyeDelta=0);
    std::vector<PlayerFootstepCue> takePlayerFootsteps();
    struct BotFootstepCue {PlayerFootstepCue sound;size_t actor;unsigned life,tick;};
    std::vector<BotFootstepCue> takeBotFootsteps();
    WorldPoint renderedFeet() const;
    std::optional<obf2::server::SoldierAudioSurface> localFootstepSurface() const;
    float roomFollowSpeed(float trackedEyeDelta) const;
    WeaponFrame advanceWeapon(float elapsed,bool triggerHeld,bool reloadPressed,
                             WorldPoint hand,WorldPoint muzzle,WorldPoint direction,
                             bool manualOwnsReload=false,bool manualBlocksFire=false,
                             const WorldPoint* lightPosition=nullptr);
    void pauseWeapon();
    const WeaponState& weapon() const;
    const PcmClip& botWeaponSound(const BotWeaponCue&)const;
    const SoldierVoiceBank& soldierVoice(const SoldierVoiceEvent&)const;
    const SoldierVoiceBank* impactSound(const MaterialImpact&)const;
    const MapAmbience& mapAmbience()const;
    const VehicleCabinBank& vehicleCabin()const;
    const VehicleHornBank& vehicleHorns()const;
    const HelicopterSoundBank& helicopterSounds()const;
    const FixedWingSoundBank& fixedWingSounds()const;
    std::optional<CarEngineSoundPose> occupiedCarSoundPose()const;
    std::optional<CarEngineSoundPose> carSoundPose(std::size_t assetIndex)const;
    std::size_t spawnerCount()const;
    std::string armyName(int team)const;
    unsigned controlPointFlag(int team)const;
    const SoldierLighting& soldierLighting()const;
    const SoundPropagation& soundPropagation()const;
    obf2::Vec3f toGame(WorldPoint point)const;
    ProjectileHit traceProjectile(obf2::Vec3f from,obf2::Vec3f to)const;
    Equipment& equipment();
    bool selectKit(unsigned index);
    // Accept only original owned points with a safe spawn inside prepared geometry.
    bool commitSuicide(OriginalHud::Deployment choice);
    bool deploy(const OriginalHud::Deployment& choice,std::string& reason);
    float spawnHeading()const;
    unsigned deploymentSerial()const;
    const std::vector<ShotVisual>& shotVisuals() const;
    const std::vector<ActiveMuzzleLight>& muzzleLights()const;
    const std::vector<SupplyBag>& supplyBags() const;
    float abilityCharge() const;
    void logState() const;
    void startEncounter();
    EncounterFrame advanceEncounter(float elapsed,WorldPoint head,std::optional<float> bodyYaw={});
    const Encounter& encounter() const;
    const CaptureObjective& objective() const;
    OriginalHud& originalHud();
    void updateHud(float elapsed,WorldPoint head,float yawDegrees);
    WorldPoint toRender(obf2::Vec3f point) const;
    void runOfflineChecks();
#if !defined(__ANDROID__) || defined(BF2_ROUND_CHECK_STDOUT)
    std::pair<bool,bool> localGaitFlagsForChecks() const;
    struct BotGroundCheck {
        obf2::server::SoldierAudioSurface lastSurface;
        unsigned ticks;
        bool grounded,swimming,staticMatch;
        float terrainHeight;
        obf2::Vec3f velocity;
        std::string soldier;
    };
    std::optional<BotGroundCheck> botGroundForChecks(size_t index)const;
    bool swimmingMotionForChecks(obf2::Vec3f& position,obf2::Vec3f& velocity,std::string& soldier)const;
    using WingCapture=std::function<void(const RoundAsset&,float,const JetSurfacePoses&)>;
    using StickCapture=std::function<void(const RoundAsset&,const AircraftStickFrame&,const JetSurfacePoses&)>;
    std::size_t boardGroundCarForChecks(std::string_view model,std::string_view spawner={},int captureTeam=0);
    std::size_t boardHumveeForChecks(){return boardGroundCarForChecks("usjep_hmmwv");}
    void runBoatDriveChecks(std::string_view spawner={},int captureTeam=0);
    void runVodnikDriveChecks();
    void runLightBuggyChecks(bool us);
    void runJetFlightChecks(const std::string& recording = {},bool inspectBoost=false);
    using FlightViewCapture=std::function<void(const char* phase)>;
    void recordHelicopterSeatViews(const char* phase,const FlightViewCapture& capture);
    void runCapturedHelicopterChecks(bool inspectCrew=false,const FlightViewCapture& capture={},const char* wheelAtlas=nullptr);
    void runBaseHelicopterChecks(bool inspectCrew=false,const FlightViewCapture& capture={});
    void runSmokeFlightChecks(bool inspectCrew=false,const FlightViewCapture& capture={});
    void runSonghuaFlightChecks(bool inspectCrew=false,const FlightViewCapture& capture={},const char* wheelAtlas=nullptr);
    void verifyHelicopterLanding(std::size_t index,unsigned wheels,const char* label,float hoverBand,
                                 int settledFrom,int minimumSettledTicks,bool inspectCrew,const FlightViewCapture& capture,float verticalGain=2.8f,int routeTicks=1450,const char* wheelAtlas=nullptr);
    void runHelicopterFlightChecks(bool inspectCrew,AircraftSoundObserver observer=nullptr,void* context=nullptr,
                                   const FlightViewCapture& capture={});
    void runHumveeRolloverChecks();
    void runVegetationDriveChecks() const;
    void runVehicleChildContactChecks() const;
    void runVehicleHeightmapChecks() const;
    void runGroundDriveChecks(GroundDriveObserver observer=nullptr,void* context=nullptr);
    std::size_t boardAircraftForAudioCheck(std::string_view model);
    std::size_t boardHelicopterForAudioCheck(){return boardAircraftForAudioCheck("usthe_uh60");}
    void runVehicleChecks(const WingCapture& capture={},const StickCapture& stickCapture={},
                          const std::function<void()>& checkSeatWheel={});
#endif
private:
    void preparePractice();
    EncounterFrame stepEncounter(float elapsed,WorldPoint head);
    void verifyJetSortie(std::size_t asset, const obf2::Mat4& parked, const std::string& recording, int liftoff);
    struct State;
    std::unique_ptr<State> state_;
};
