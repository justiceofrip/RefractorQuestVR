#pragma once
#include "map_asset.h"
#include "mesh_particle.h"
#include "standard_sprite_motion.h"
#include "map_environment.h"
#include <openxr/openxr.h>
#include <xr_linear.h>
#include <vector>
#include <stdexcept>

class MapParticles {
public:
 void initialize(std::vector<questmap::Emitter> source,const std::vector<GLuint>& textures,XrVector3f origin);
 unsigned draw(const XrMatrix4x4f& vp,const XrPosef& camera,float seconds,int quality,const MapEnvironment& env);
 void setMeshes(std::vector<questmap::ParticleMeshSurface>,std::vector<questmap::MeshLayer>,const std::vector<GLuint>& textures);
 void setStandards(std::vector<questmap::PlacedStandardEmitter>);
 void setStandardForces(obf2::Vec3f,std::vector<questmap::StandardSpriteForces>);
 void setStandardDirections(std::vector<questmap::StandardSpriteDirection>);
 void setBoxes(std::vector<questmap::PlacedBoxEmitter>);
 void setPlanes(std::vector<questmap::StationaryPlane> layers,const std::vector<GLuint>& textures);
 void setLighting(const questmap::ParticleSceneLighting& scene,std::vector<questmap::ParticleLayerLighting> layers,GLuint hemisphere);
 struct Sprite {obf2::Vec3f p,colour;float size,angle,alpha,distance;int frame;const questmap::Emitter* emitter;
                float alphaTest=.0039f;int nextFrame=0;float frameBlend=0;bool testTextureAlpha=false;obf2::Vec3f velocity{};questmap::ParticleLayerLighting light{};const questmap::StationaryPlane* plane=nullptr;
                const questmap::ParticleMeshSurface* mesh=nullptr;std::array<obf2::Vec3f,3> meshAxes{};};
 unsigned renderSprites(std::vector<Sprite>& sprites,const XrMatrix4x4f& vp,const XrPosef& camera,const MapEnvironment& env,int lightQuality=0);
 obf2::Vec3f qualityEmitter()const{
  // Choose a street-level wreck for the test; rooftop/glow-only emitters
  // may face away from an observation point on the far side of the wall.
  for(auto& e:source)if(e.quality>=2&&e.additive&&e.size<=1.1f)return e.position;
  for(auto& e:source)if(e.quality>=2)return e.position;
  throw std::runtime_error("No quality-dependent emitter in level");
 }
 void destroy();
private:
 std::vector<questmap::Emitter> source;
 std::vector<questmap::PlacedBoxEmitter> boxes;
 std::vector<questmap::PlacedStandardEmitter> standards;
 std::vector<questmap::StandardSpriteForces> standardForces;
 std::vector<questmap::StandardSpriteDirection> standardDirections;
 std::vector<std::vector<questmap::StandardSpriteTrack>> standardTracks;
 obf2::Vec3f globalWind{};
 std::vector<questmap::StationaryPlane> planes;
 struct MeshTrack {int sequence=-1,steps=0;questmap::MeshParticleState state;};
 std::vector<std::vector<MeshTrack>> meshTracks;
 std::vector<questmap::MeshLayer> meshLayers;
 std::vector<questmap::ParticleMeshSurface> meshGeometry;
 void collectMeshes(float seconds,int quality,obf2::Vec3f eye,obf2::Vec3f forward,const MapEnvironment& env);
 std::vector<Sprite> visible;
 questmap::ParticleSceneLighting sceneLight{};
 std::vector<questmap::ParticleLayerLighting> layerLight;
 GLuint hemisphere=0,hemiSampler=0;
 GLint lightMode=-1,lightSun=-1,lightShadow=-1,hemiInfo=-1,renderOrigin=-1;
 GLuint buffer=0,vao=0,program=0;
 GLint matrix=-1,fogColour=-1,fogRange=-1;
 GLint cutoff=-1,rawAlpha=-1,additivePass=-1;
 XrVector3f origin{};
};
