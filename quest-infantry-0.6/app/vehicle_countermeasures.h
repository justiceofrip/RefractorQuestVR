#pragma once
#include "projectile_world.h"
#include "round_asset.h"
#include "vehicle_countermeasure_pose.h"
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace obf2::game { class Registry; }

// Publishes only cosmetic attachments of stock PIFlareFire projectiles.
class VehicleCountermeasures {
public:
 using Trace=std::function<ProjectileHit(obf2::Vec3f from,obf2::Vec3f to)>;
 // Delta for the nearest animated parent in hull coordinates, using its stock template name.
 using PartPose=std::function<obf2::Mat4(std::size_t spawner,std::string_view part)>;
 void load(const obf2::game::Registry& registry,obf2::Vec3f mapOrigin,float gameGravity);
 void reset();
 void advance(float elapsed,const std::vector<RoundAsset>& assets,std::optional<std::size_t> occupiedAsset,
              int seatNumber,bool piFlareFire,const Trace& trace,const PartPose& animatedPart={});
 const std::vector<VehicleCountermeasurePose>& poses()const{return published;}
 std::int64_t timeNs()const{return std::llround(now*1e9);}
private:
 struct Launcher {
  std::string seat,bundle,movingParent;
  std::vector<obf2::Mat4> ports;
  obf2::Mat4 effectMount;
  int capacity=0,burst=0;
  float interval=0,minReload=0,reload=0,speed=0,gravityScale=1,lifetime=0;
  bool unattendedReload=false;
 };
 struct Cycle {int ammo=0,pending=0;std::size_t port=0;double next=0,reloadLeft=0;};
 struct Vehicle {std::string type;std::vector<Cycle> cycles;};
 struct Attachment {
  std::uint64_t serial;
  const Launcher* launcher;
  obf2::Mat4 frame;
  obf2::Vec3f velocity;
  double born,updated;
 };
 const std::vector<Launcher>& definitions(std::string_view vehicle);
 const obf2::game::Registry* registry=nullptr;
 std::map<std::string,std::vector<Launcher>> rigs;
 std::map<std::size_t,Vehicle> vehicles;
 std::vector<Attachment> flying;
 std::vector<VehicleCountermeasurePose> published;
 obf2::Mat4 toRender=obf2::Mat4::identity();
 float gravity=0;
 double now=0;
 bool wasHeld=false;
 std::uint64_t serial=0;
};
