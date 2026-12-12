#include "vehicle_countermeasures.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace {
using namespace obf2;
using game::ObjectTemplate;
const game::Property* field(const ObjectTemplate& object,const char* component,const char* property){
 const auto* group=object.component(component);
 if(!group)return nullptr;
 const auto it=group->properties.find(property);
 return it==group->properties.end()||it->second.empty()?nullptr:&it->second.back();
}
float number(const ObjectTemplate& object,const char* component,const char* key,float fallback=0){
 const auto* data=field(object,component,key);
 return data?data->asFloat().value_or(fallback):fallback;
}
Mat4 attachment(const game::ChildTemplate& child){
 const auto p=child.position,r=child.rotation;
 return translation({p.x,p.y,p.z})*rotationYawPitchRoll(r.x,r.y,r.z);
}
float lifetime(const ObjectTemplate& projectile){
 std::string source(projectile.text("timeToLive"));
 std::replace(source.begin(),source.end(),'/',' ');
 std::istringstream in(source);std::string distribution;float seconds=0;
 return in>>distribution>>seconds && distribution=="CRD_NONE"?seconds:0;
}
}
void VehicleCountermeasures::load(const game::Registry& source,Vec3f mapOrigin,float gameGravity){
 reset();registry=&source;rigs.clear();gravity=gameGravity;
 toRender=Mat4::identity();toRender.m[10]=-1;toRender=toRender*translation(mapOrigin*-1.f);
}
void VehicleCountermeasures::reset(){
 vehicles.clear();flying.clear();published.clear();now=0;wasHeld=false;serial=0;
}
const std::vector<VehicleCountermeasures::Launcher>& VehicleCountermeasures::definitions(std::string_view vehicle){
 auto [entry,first]=rigs.try_emplace(normalizeAssetPath(vehicle));
 auto& result=entry->second;
 if(!first)return result;
 const auto* root=registry->find(vehicle);
 if(!root||root->className!="PlayerControlObject")return result;
 std::vector<const ObjectTemplate*> path;
 auto visit=[&](auto&& visitNode,const ObjectTemplate& node,const Mat4& mounted,std::string_view seat,std::string_view movingParent)->void{
  if(std::find(path.begin(),path.end(),&node)!=path.end())return;
  if(node.className=="PlayerControlObject")seat=node.name;
  if(node.className=="RotationalBundle")movingParent=node.name;
  const auto* input=field(node,"fire","fireinput");
  if(node.className=="GenericFireArm"&&input&&normalizeAssetPath(input->value())=="piflarefire"){
   const auto* projectile=registry->find(node.text("projectileTemplate"));
   if(!projectile)return;
   Launcher def;def.seat=normalizeAssetPath(seat);def.movingParent=normalizeAssetPath(movingParent);
   def.capacity=int(number(node,"ammo","magsize"));def.burst=int(number(node,"fire","burstsize"));
   const float rpm=number(node,"fire","roundsperminute");
   const auto* mode=field(node,"fire","addfirerate");
   // The stock countermeasure definitions all select burst mode and unlimited reloads.
   if(!mode||mode->asInt()!=1||number(node,"ammo","nrofmags")!=-1||number(node,"ammo","autoreload")!=1
      ||def.capacity<=0||def.burst<=0||rpm<=0)return;
   def.interval=60.f/rpm;
   def.minReload=number(node,"ammo","minimumtimeuntilreload");
   def.reload=number(node,"ammo","reloadtime");
   def.unattendedReload=number(node,"ammo","reloadwithoutplayer")!=0;
   def.speed=node.number("velocity").value_or(0);
   def.gravityScale=projectile->number("gravityModifier").value_or(1);
   def.lifetime=lifetime(*projectile);
   const auto* port=field(node,"fire","addbarrelname");
   if(port){
    const auto portName=normalizeAssetPath(port->value());
    for(const auto& ch:node.children)if(normalizeAssetPath(ch.name)==portName)def.ports.push_back(mounted*attachment(ch));
   }else def.ports.push_back(mounted);
   if(def.ports.empty()||def.lifetime<=0)return;
   for(const auto& child:projectile->children){
    const auto* effect=registry->find(child.name);
    if(effect&&effect->className=="EffectBundle"){
     def.bundle=effect->name;def.effectMount=attachment(child);result.push_back(def);
    }
   }
   return;
  }
  path.push_back(&node);
  for(const auto& child:node.children)
   if(const auto* next=registry->find(child.name))visitNode(visitNode,*next,mounted*attachment(child),seat,movingParent);
  path.pop_back();
 };
 visit(visit,*root,Mat4::identity(),root->name,{});
 return result;
}
void VehicleCountermeasures::advance(float elapsed,const std::vector<RoundAsset>& assets,
 std::optional<std::size_t> occupiedAsset,int seatNumber,bool input,const Trace& trace,const PartPose& animatedPart){
 if(!registry||!std::isfinite(elapsed)||elapsed<0)return;
 const double start=now;now+=elapsed;
 const RoundAsset* active=occupiedAsset&&*occupiedAsset<assets.size()?&assets[*occupiedAsset]:nullptr;
 std::string seat;
 if(active&&active->driver){
  if(seatNumber==0)seat=normalizeAssetPath(active->templateName);
  else if(seatNumber>0&&std::size_t(seatNumber)<=active->driver->passengers.size())
   seat=active->driver->passengers[seatNumber-1].name;
 }
 const bool pressed=input&&!wasHeld;wasHeld=input;
 if(pressed&&!seat.empty()){
  const auto& defs=definitions(active->templateName);
  if(!defs.empty()){
   auto& vehicle=vehicles[active->spawner];
   if(vehicle.type!=active->templateName){
    vehicle={active->templateName,{}};
    for(const auto& def:defs){Cycle initial;initial.ammo=def.capacity;vehicle.cycles.push_back(initial);}
   }
  }
 }
 std::erase_if(vehicles,[&](const auto& state){
  return std::none_of(assets.begin(),assets.end(),[&](const RoundAsset& asset){
   return asset.spawner==state.first&&asset.templateName==state.second.type;
  });
 });
 for(const auto& asset:assets){
  auto vehicle=vehicles.find(asset.spawner);
  if(vehicle==vehicles.end())continue;
  const auto& defs=rigs.at(normalizeAssetPath(asset.templateName));
  for(size_t i=0;i<defs.size();++i){
   const auto& def=defs[i];auto& cycle=vehicle->second.cycles[i];
   const bool owner=active==&asset&&def.seat==seat;
   if(!cycle.ammo&&(owner||def.unattendedReload)){
    cycle.reloadLeft-=elapsed;
    if(cycle.reloadLeft<=0)cycle.ammo=def.capacity;
   }
   if(!owner){cycle.pending=0;continue;}
   if(pressed&&!cycle.pending&&cycle.ammo>0&&now>=cycle.next){
    cycle.pending=std::min(cycle.ammo,def.burst);cycle.next=now;
   }
   while(cycle.pending>0&&cycle.next<=now+1e-8){
    auto port=def.ports[cycle.port];
    if(animatedPart&&!def.movingParent.empty())port=animatedPart(asset.spawner,def.movingParent)*port;
    const auto muzzle=asset.transform()*port;
    const Vec3f origin=transformPoint(muzzle,{});
    const Vec3f direction=normalize(transformPoint(muzzle,{0,0,1})-origin);
    const double birth=std::max(start,cycle.next);
    flying.push_back({++serial,&def,muzzle,direction*def.speed,birth,birth});
    cycle.port=(cycle.port+1)%def.ports.size();cycle.next+=def.interval;--cycle.pending;
    if(--cycle.ammo==0)cycle.reloadLeft=def.minReload+def.reload-(now-birth);
   }
  }
 }
 published.clear();
 std::erase_if(flying,[&](Attachment& p){
  const auto& def=*p.launcher;
  const double age=now-p.born;
  if(age>=def.lifetime)return true;
  const float dt=float(now-p.updated);
  const Vec3f before=transformPoint(p.frame,{});
  const Vec3f acceleration{0,-gravity*def.gravityScale,0};
  const Vec3f next=before+p.velocity*dt+acceleration*(.5f*dt*dt);
  if(dt>0&&trace&&trace(before,next).hit)return true;
  p.velocity=p.velocity+acceleration*dt;
  p.frame.m[12]=next.x;p.frame.m[13]=next.y;p.frame.m[14]=next.z;p.updated=now;
  published.push_back({p.serial,def.bundle,toRender*p.frame*def.effectMount,float(age)});
  return false;
 });
}
