#pragma once
#include "jet_surface_pose.h"
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include <istream>
#include <map>
#include <optional>
#include "round_asset.h"
#include "map_asset.h"
#include "aircraft_rotor.h"
#include "map_particles.h"
#include "map_water.h"
#include "map_growth.h"
#include "map_shadows.h"
#include "weapon_state.h"
#include "map_environment.h"
#include "video_options.h"

class MapVisual {
public:
 struct Stats {uint32_t draws=0,culled=0;uint64_t triangles=0,rotorTriangles=0;uint32_t lods[3]{};};
 void load(std::istream& in,uint32_t textureCount,uint32_t modelCount,XrVector3f origin,uint32_t version);
 void draw(const XrMatrix4x4f& vp,XrVector3f eye,const MapEnvironment&,bool cull=true,
           const JetSurfacePoses* jetPoses=nullptr);
 void syncRoundAssets(const std::vector<RoundAsset>& assets,unsigned revision,
                      std::optional<size_t> occupiedIndex=std::nullopt,const RotorFrames* simulation=nullptr,int seat=0);
 size_t activeAssetCount()const{return objects.size()-staticCount;}
 void options(const VideoOptions&);
 void destroy();
 unsigned drawDynamicEffects(std::vector<MapParticles::Sprite>& sprites,const XrMatrix4x4f& vp,const XrPosef& camera,const MapEnvironment& fog,int quality){return particles.renderSprites(sprites,vp,camera,fog,quality);}
 unsigned drawEffects(const XrMatrix4x4f& vp,const XrPosef& camera,float time,const MapEnvironment& fog){return particles.draw(vp,camera,time,video.effects,fog);}
 void setMuzzleLights(const std::vector<ActiveMuzzleLight>& lights,XrVector3f eye);
 bool needsShadows()const{return video.shadows>0;}
 XrMatrix4x4f beginShadows(XrVector3f eye){return shadows.begin(video.shadows,eye,env.direction);}
 void finishShadows(){shadows.end();shadowReady=true;}
 void clearShadows(){shadowReady=false;}
 obf2::Vec3f qualityEmitter()const{return particles.qualityEmitter();}
 XrVector3f growthProbe()const{return growth.samplePosition();}
 unsigned drawGrowth(const XrMatrix4x4f& vp,XrVector3f eye,const MapEnvironment& fog){return growth.draw(vp,eye,waterTime,video.distance,fog);}
 void setAnimationTime(float seconds);
 Stats stats;
 size_t instanceCount()const{return objects.size();}
private:
 struct Model {GLuint vao=0,vbo=0,ibo=0,trackUvBuffer=0;std::vector<questmap::Range> parts;std::vector<int32_t> movingParts;bool lightUv=false;obf2::Vec3f center,extent;};
 struct Object {questmap::Instance data;obf2::Vec3f center,extent;std::optional<size_t> spawner;std::optional<questmap::TrackUvPalette> trackUvs;};
 Object placedObject(const questmap::Instance&)const;
 size_t staticCount=0;
 struct RotorAttachment {std::string engine;questmap::RotorModels spec;};
 struct VehicleVisual {std::array<int32_t,3> exterior;int32_t driverView=-1;std::vector<RotorAttachment> rotors;};
 struct PlacedRotor {
  const RotorAttachment* attachment=nullptr;
  obf2::Mat4 mount;
  AircraftRotor motion;
  Object object;
  bool powered=false, simulated=false;
 };
 std::map<std::pair<size_t,std::string>,PlacedRotor> rotors;
 double rotorTime=0;
 void placeRotor(PlacedRotor&)const;
 std::map<std::string,VehicleVisual> assetModels;
 std::optional<unsigned> assetRevision;
 std::optional<size_t> occupiedAsset;
 int occupiedSeat=-1;
 struct Texture {GLuint id=0;int levels=1;};
 int lightCount=0;std::array<float,16> lightPositions{},lightColours{};
 MapGrowth growth;MapWater water;float waterTime=0;
 MapParticles particles;SoldierShadows shadows;bool shadowReady=false;
 questmap::Environment env;XrVector3f spawn{};VideoOptions video;
 std::vector<Model> models;std::vector<Object> objects;std::vector<Texture> textures;
 GLuint white=0,black=0,groundLight=0,groundSizes=0,samplers[4]{};
 float maxAniso=1;
 struct Locations {GLint vp,model,origin,eye,mode,cutout,normalUv,hasDetail,hasLight,atlas,roadMix,lighting,terrain,fogColor,fogRange,farTiling,groundGrid,transparent,shadowMatrix,shadowQuality,lightCount,lightPosition,lightColour,waterPhase,trackUv;};
 struct Program {GLuint id=0;Locations at{};};
 std::array<Program,questmap::FarTerrain+1> programs{};
 int grid=0;
};
