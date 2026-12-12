#pragma once
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include "bf2_world.h"
#include "map_particles.h"
#include "sprite_motion.h"
#include "vehicle_countermeasure_pose.h"
class MapVisual;

class WeaponVisual {
public:
    void initialize(const std::string& dataDirectory);
    void draw(const XrMatrix4x4f&,const XrPosef* left,const WeaponState&,
              const std::vector<ShotVisual>&,const Bf2World&);
    void destroy();
    void startHeldFlash(const WeaponDefinition&,std::int64_t displayTime);
    void clearHeldFlash();
    void startHeldSprites(const WeaponDefinition&,const obf2::Mat4& itemWorld,std::int64_t time,int quality);
    void updateHeldSprites(const obf2::Mat4* itemWorld,std::int64_t time);
    unsigned drawHeldSprites(const XrMatrix4x4f&,const XrPosef& eye,const MapEnvironment&,int quality);
    void clearCountermeasureSprites();
    void updateCountermeasureSprites(const std::vector<VehicleCountermeasurePose>& live,std::int64_t time,int quality,
                                    const std::vector<VehicleSpritePose>& exhaust={});
    unsigned drawCountermeasureSprites(const XrMatrix4x4f&,const XrPosef&,const MapEnvironment&,int quality,MapVisual* map=nullptr);
    unsigned drawHeldFlash(const XrMatrix4x4f& viewProjection,const obf2::Mat4& itemWorld,
                           std::int64_t displayTime)const;
private:
    struct Vertex{float x,y,z,r,g,b;};
    GLuint program=0,vao=0,vbo=0;GLint matrix=-1;
    std::vector<Vertex> vertices;
    void line(WorldPoint,WorldPoint,WorldPoint color);
    struct EffectRange {GLuint texture;unsigned first,count;};
    struct EffectMesh {GLuint vao=0,vbo=0,ibo=0;std::vector<EffectRange> ranges;};
    std::map<std::string,EffectMesh> effectMeshes;
    std::map<std::string,GLuint> effectTextures;
    GLuint loadEffectTexture(obf2::FileSystem&,const std::string& path,bool sprite);
    GLuint tracerProgram=0;
    GLint tracerMatrix=-1,tracerOrigin=-1,tracerForward=-1;
    void loadEffectMeshes(const std::string& dataDirectory);
    struct HeldFlash {std::string mesh;obf2::Mat4 local;std::int64_t expires;};
    std::vector<HeldFlash> heldFlashes;
    std::minstd_rand flashRandom;
    GLuint flashProgram=0;
    GLint flashMatrix=-1;
    struct SpriteBirth {std::int64_t time;obf2::Mat4 frame;float life,sizeOffset,angle,spin,speed;obf2::Vec3f offset,direction;int atlasStart;questmap::SpriteMotion motion{};};
    struct SpriteBurst {
        questmap::HeldSpriteLayer layer;obf2::Mat4 frame;std::int64_t start;int next=0;bool attached=true;
        std::int64_t lastUpdate=-1;
        std::vector<SpriteBirth> births;
    };
    struct Countermeasure {std::string bundle;std::vector<SpriteBurst> layers;};
    std::map<std::string,std::vector<questmap::HeldSpriteLayer>> counterTemplates;
    using EffectInstance=std::pair<bool,std::uint64_t>;
    std::map<EffectInstance,Countermeasure> countermeasures;
    std::int64_t counterTime=0;
    std::minstd_rand counterRandom;
    std::vector<SpriteBurst> bursts;
    void updateBurst(SpriteBurst&,const obf2::Mat4*,std::int64_t,std::minstd_rand&,bool projectileEffect);
    void collectSprites(const std::vector<SpriteBurst>&,const XrPosef&,std::int64_t,int,bool countermeasure);
    std::int64_t spriteTime=0;
    MapParticles spriteRenderer;
    std::vector<MapParticles::Sprite> spriteFrames;
    void drawTracers(const XrMatrix4x4f&,const std::vector<ShotVisual>&);
};
