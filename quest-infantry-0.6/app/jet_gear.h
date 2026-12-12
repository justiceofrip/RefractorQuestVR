#pragma once
#include "jet_body.h"
#include "jet_gear_tree.h"
#include "obf2/core/path.h"
#include "obf2/game/scene.h"
#include "obf2/server/collision_objects.h"
#include <array>
#include <optional>
#include <vector>

struct JetSpringSpec {
    std::string name;
    int collisionPart, geometryPart, material;
    obf2::Vec3f restCenter;
    obf2::Mat4 parentToHull;
    obf2::Vec3f localRest;
    std::array<obf2::Vec3f,3> probes;
    float strength,damping,grip;
    int joint=-1;
};

struct JetGroundSpec {
    JetBodySpec hull;
    std::vector<JetSpringSpec> springs;
    std::vector<JetGearJoint> joints;
    std::vector<obf2::Vec3f> hullVertices;
    std::vector<int> hullMaterials;
    obf2::Vec3f collisionOffset{};
};

// Spring vertices use the hull axes. Only the wheel center inherits its parent
// attachment transforms. The deployed Su-34 nose gear has a nonzero pitch.
inline std::optional<JetGroundSpec> loadJetGroundSpec(const obf2::game::Registry& registry,
        obf2::server::CollisionLibrary& library,const obf2::game::ObjectTemplate& root) {
    using namespace obf2;
    const auto* mesh=library.meshOf(root);
    if(!mesh)return {};
    auto layer=[&](std::size_t part)->const mesh::CollisionLayer* {
        if(part>=mesh->parts.size())return nullptr;
        for(size_t i=0;i<mesh->parts[part].geometries.size();++i)
            if(const auto* result=mesh->validLayer(part,i,mesh::ColType::Vehicle))return result;
        return nullptr;
    };
    const auto* shape=layer(0);
    const auto mass=root.number("mass"), drag=root.number("drag");
    if(!shape || !mass || !drag || *mass<=0)return {};
    auto vectorValue=[&](const char* key,Vec3f fallback) {
        if(const auto* prop=root.property(key))
            if(const auto v=prop->asVec3())return Vec3f{v->x,v->y,v->z};
        return fallback;
    };
    const auto& bounds=shape->bounds;
    JetGroundSpec spec{
        {{{bounds.min.x,bounds.min.y,bounds.min.z},{bounds.max.x,bounds.max.y,bounds.max.z}},
         *mass,*drag,root.number("gravityModifier").value_or(1.f),
         vectorValue("dragModifier",{1,1,1}),vectorValue("inertiaModifier",{1,1,1}),
         vectorValue("centerOfMassOffset",{})},{}};
    auto collect=[&](auto&& self,const game::ObjectTemplate& object,const Mat4& local,unsigned depth)->bool {
        if(depth>16)return false;
        for(const auto& mount:object.children) {
            const auto* item=registry.find(mount.name);
            if(!item)continue;
            const auto kind=normalizeAssetPath(item->className);
            const auto basis=local*game::childTransform(mount);
            if(kind=="landinggear" || kind=="rotationalbundle") {
                if(!self(self,*item,basis,depth+1))return false;
            } else if(kind=="spring") {
                const auto col=item->number("collisionPart");
                if(!col || *col<0)return false;
                const auto* wheel=layer(static_cast<size_t>(*col));
                const auto strength=item->number("setStrength"), damping=item->number("setDamping");
                const auto grip=item->number("grip").value_or(2.f);
                if(!wheel || wheel->vertices.size()!=3 || wheel->faces.size()!=1 || !strength || !damping)
                    return false;
                JetSpringSpec spring{normalizeAssetPath(item->name),int(*col),
                    int(item->number("geometryPart").value_or(-1)),-1,transformPoint(basis,{}),local,
                    {mount.position.x,mount.position.y,mount.position.z},{},
                    *strength,*damping,grip};
                if(const auto* entries=root.propertyHistory("mapMaterial"))
                    for(const auto& prop:*entries)
                        if(prop.asInt(0)==int(wheel->faces[0].material))
                            spring.material=prop.asInt(2).value_or(-1);
                if(spring.material<0)return false;
                for(size_t i=0;i<spring.probes.size();++i) {
                    const auto& p=wheel->vertices[i];
                    spring.probes[i]={p.x,p.y,p.z};
                }
                spec.springs.push_back(std::move(spring));
            }
        }
        return true;
    };
    if(!collect(collect,root,Mat4::identity(),0) || spec.springs.empty())return {};
    spec.collisionOffset=vectorValue("centerOfCollisionOffset",{});
    if(shape->vertexMaterials.size()!=shape->vertices.size())return {};
    for(size_t i=0;i<shape->vertices.size();++i){
        const auto local=shape->vertexMaterials[i];
        int mat=-1;
        if(const auto* entries=root.propertyHistory("mapMaterial"))
            for(const auto& prop:*entries)
                if(prop.asInt(0)==int(local))mat=prop.asInt(2).value_or(-1);
        if(mat<0)return {};
        spec.hullMaterials.push_back(mat);
        const auto v=shape->vertices[i];
        spec.hullVertices.push_back({v.x,v.y,v.z});
    }
    spec.joints=loadJetGearJoints(registry,root);
    for(auto& spring:spec.springs){
        const auto it=std::find_if(spec.joints.begin(),spec.joints.end(),[&](const auto& joint){return joint.name==spring.name;});
        if(it==spec.joints.end())return {};
        spring.joint=int(it-spec.joints.begin());
    }
    return spec;
}
