#include "vehicle_surface_ray.h"
#include "vehicle_rotation.h"
#include "projectile_world.h"
#include "vehicle_face_contact.h"
#include "obf2/game/scene.h"
#include "obf2/vfs/filesystem.h"
#include "obf2/conscript/interpreter.h"
#include <array>
#include <map>
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

using namespace obf2;
namespace {
float axis(Vec3f p,int i){return i==0?p.x:i==1?p.y:p.z;}
Vec3f minimum(Vec3f a,Vec3f b){return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)};}
Vec3f maximum(Vec3f a,Vec3f b){return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)};}
bool box(Vec3f from,Vec3f motion,Vec3f lo,Vec3f hi,float limit){
    float entry=0,exit=limit;
    for(int i=0;i<3;++i){
        const float p=axis(from,i),d=axis(motion,i),a=axis(lo,i),b=axis(hi,i);
        if(std::abs(d)<1e-9f){if(p<a||p>b)return false;continue;}
        float t0=(a-p)/d,t1=(b-p)/d;if(t0>t1)std::swap(t0,t1);
        entry=std::max(entry,t0);exit=std::min(exit,t1);if(entry>exit)return false;
    }return true;
}
}
void TerrainMaterials::load(FileSystem& files,const level::Level& level,const std::string& folder){
    TerrainMaterials next;
    bool primary=false;
    std::string materialPath;
    con::Interpreter parser(files,[&](const con::Command& c){
        if(c.lowerPath=="heightmapcluster.addheightmap"){
            primary=c.argInt(1).value_or(-1)==0 && c.argInt(2).value_or(-1)==0;
        }else if(primary && c.lowerPath=="heightmap.setmaterialscale"){
            next.scale=c.argInt(0).value_or(0);
        }else if(primary && c.lowerPath=="heightmap.loadmaterialdata"){
            materialPath=c.argStr(0);
        }
    });
    if(!parser.runFile("Levels/"+folder+"/Heightdata.con"))throw std::runtime_error("Missing terrain definition for "+folder);
    if(!materialPath.empty()){
        auto bytes=files.read(materialPath);
        if(!bytes || bytes->empty() || next.scale<=0)throw std::runtime_error("Missing or invalid terrain materials: "+materialPath);
        const auto stride=std::llround(std::sqrt(double(bytes->size())));
        const int64_t extent=int64_t(level.primary.size-1)*next.scale;
        if(stride*stride!=int64_t(bytes->size()) || extent<=0 || stride<extent || stride>extent+next.scale ||
           stride>std::numeric_limits<int>::max())throw std::runtime_error("Incorrect terrain material grid: "+materialPath);
        next.stride=int(stride);next.extent=int(extent);next.half=level.halfExtent();
        next.spacingX=level.primary.scale.x;next.spacingZ=level.primary.scale.z;
        next.cells=std::move(*bytes);
    }
    *this=std::move(next);
}
int TerrainMaterials::at(Vec3f p)const{
    if(cells.empty())return -1;
    int x=std::clamp(int(std::floor((double(p.x)/spacingX+half)*scale)),0,extent-1);
    int z=std::clamp(int(std::floor((double(p.z)/spacingZ+half)*scale)),0,extent-1);
    return int(cells[size_t(z)*stride+x]);
}
std::set<int> TerrainMaterials::ids()const{
    std::array<bool,256> present{};
    for(int z=0;z<extent;++z)for(int x=0;x<extent;++x)present[int(cells[size_t(z)*stride+x])]=true;
    std::set<int> result;
    for(int i=0;i<256;++i)if(present[i])result.insert(i);
    return result;
}
void ProjectileWorld::build(server::CollisionLibrary& library,const game::Registry& registry,
                            const std::vector<level::StaticObject>& placed,const level::Level* terrain,TerrainMaterials materials,mesh::ColType layerType){
    triangles.clear();nodes.clear();vehicleParts.clear();vehicleShapes.clear();
    ground=std::move(materials);
    using ShapeKey=std::pair<const mesh::CollisionLayer*, const game::ObjectTemplate*>;
    std::map<ShapeKey,unsigned> shapeIndices;
    const auto addLayer=[&](const mesh::CollisionLayer& layer,const Mat4& m,const game::ObjectTemplate* owner){
        std::map<int,int> mappings;
        if(owner)if(const auto* entries=owner->propertyHistory("mapMaterial"))
            for(const auto& entry:*entries)if(entry.asInt(0) && entry.asInt(2))mappings[*entry.asInt(0)]=*entry.asInt(2);
        const auto material=[&](int local){const auto it=mappings.find(local);return it==mappings.end()?-1:it->second;};
        const auto vertex=[&](unsigned i){const auto v=layer.vertices.at(i);return Vec3f{v.x,v.y,v.z};};
        // SimpleObject retains and transposes the archived basis, including scaled overgrowth.
        int part=staticSurface;
        const bool vehicleShape=owner && layerType==mesh::ColType::Vehicle;
        if(vehicleShape){
            const auto [it,inserted]=shapeIndices.try_emplace({&layer,owner},unsigned(vehicleShapes.size()));
            if(inserted){
                auto& shape=vehicleShapes.emplace_back();shape.reserve(layer.faces.size());
                for(const auto& face:layer.faces){
                    const auto a=vertex(face.a),b=vertex(face.b),c=vertex(face.c);
                    const double bx=double(b.x)-a.x,by=double(b.y)-a.y,bz=double(b.z)-a.z;
                    const double cx=double(c.x)-a.x,cy=double(c.y)-a.y,cz=double(c.z)-a.z;
                    const double nx=cy*bz-cz*by,ny=cz*bx-cx*bz,nz=cx*by-cy*bx;
                    const double len=std::sqrt(nx*nx+ny*ny+nz*nz);
                    const auto normal=len>0.?Vec3f{float(nx/len),float(ny/len),float(nz/len)}:Vec3f{};
                    shape.push_back({a,b,c,normal,material(face.material)});
                }
            }
            part=int(vehicleParts.size());vehicleParts.push_back({m,it->second});
        }
        for(unsigned i=0;i<layer.faces.size();++i){
            const auto& face=layer.faces[i];
            triangles.push_back({transformPoint(m,vertex(face.a)),transformPoint(m,vertex(face.b)),transformPoint(m,vertex(face.c)),
                                 part,vehicleShape?int(i):material(face.material)});
        }
    };
    // Tree/part transforms follow OpenBattlefield2 collision_objects.cpp (MIT).
    // Request the selected collision consumer's geometry.
    std::function<void(const game::ObjectTemplate&,const mesh::CollisionMesh&,Mat4,const game::ObjectTemplate*,int)> children;
    children=[&](const auto& parent,const auto& mesh,Mat4 matrix,const game::ObjectTemplate* materialOwner,int depth){
        if(depth>16)return; // Corrupt/cyclic content guard, not a game constant.
        for(const auto& child:parent.children){
            const auto* object=registry.find(child.name);if(!object)continue;
            const auto transform=matrix*game::childTransform(child);
            if(const auto* own=library.meshOf(*object)){
                const auto* owner=object;
                if(const auto* layer=own->validLayer(0,0,layerType))addLayer(*layer,transform,owner);
                children(*object,*own,transform,owner,depth+1);continue;
            }
            int part=0;if(const auto* p=object->property("collisionPart"))part=p->asInt().value_or(0);
            if(part>0)if(const auto* layer=mesh.validLayer(part,0,layerType))addLayer(*layer,transform,materialOwner);
            children(*object,mesh,transform,materialOwner,depth+1);
        }
    };
    for(const auto& placedObject:placed){
        const auto* root=registry.find(placedObject.templateName);if(!root)continue;
        const auto* mesh=library.meshOf(*root);if(!mesh)continue;
        Mat4 m=placedObject.hasTransform?placedObject.transform:translation(placedObject.position);
        if(!placedObject.hasTransform && placedObject.hasRotation){
            const auto r=placedObject.rotation;
            const auto basis=layerType==mesh::ColType::Vehicle?vehicleRotation(r.x,r.y,r.z):rotationYawPitchRoll(r.x,r.y,r.z);
            m=m*basis;
        }
        const auto* materialOwner=root;
        if(const auto* layer=mesh->validLayer(0,0,layerType))addLayer(*layer,m,materialOwner);
        children(*root,*mesh,m,materialOwner,1);
    }
    // Same diagonal as Level::groundContactAt: h00-h10-h01 and h11-h01-h10.
    if(terrain){
        const int n=terrain->primary.size;const float half=(n-1)*.5f;
        auto p=[&](int x,int z){return Vec3f{(x-half)*terrain->primary.scale.x,terrain->heightAt(x,z),(z-half)*terrain->primary.scale.z};};
        for(int z=0;z<n-1;++z)for(int x=0;x<n-1;++x){
            triangles.push_back({p(x,z),p(x+1,z),p(x,z+1),terrainSurface});
            triangles.push_back({p(x+1,z+1),p(x,z+1),p(x+1,z),terrainSurface});
        }
    }
    if(!triangles.empty())split(0,triangles.size());
}
int ProjectileWorld::split(int first,int count){
    const float inf=std::numeric_limits<float>::infinity();Node n{{inf,inf,inf},{-inf,-inf,-inf},first,count};
    for(int i=first;i<first+count;++i){const auto& t=triangles[i];n.lo=minimum(n.lo,minimum(t.a,minimum(t.b,t.c)));n.hi=maximum(n.hi,maximum(t.a,maximum(t.b,t.c)));}
    const int at=nodes.size();nodes.push_back(n);
    if(count<=8)return at; // BVH implementation choice only.
    auto span=n.hi-n.lo;const int a=span.x>span.y?(span.x>span.z?0:2):(span.y>span.z?1:2);
    const int middle=first+count/2;
    std::nth_element(triangles.begin()+first,triangles.begin()+middle,triangles.begin()+first+count,
        [a](const auto& x,const auto& y){return axis(x.a+x.b+x.c,a)<axis(y.a+y.b+y.c,a);});
    int left=split(first,middle-first),right=split(middle,first+count-middle);
    nodes[at].left=left;nodes[at].right=right;nodes[at].count=0;return at;
}
ProjectileHit ProjectileWorld::trace(Vec3f from,Vec3f to)const{
    return trace(from,to,true);
}
ProjectileHit ProjectileWorld::trace(Vec3f from,Vec3f to,bool includeTerrain,bool frontFacesOnly)const{
    auto result=traceDisplacement(from,to-from,includeTerrain,frontFacesOnly);
    if(!result.hit)result.point=to;
    return result;
}
ProjectileHit ProjectileWorld::traceDisplacement(Vec3f from,Vec3f motion,bool includeTerrain,bool frontFacesOnly)const{
    ProjectileHit result;result.point=from+motion;if(nodes.empty())return result;
    int stack[64],size=0;stack[size++]=0;
    while(size){
        const auto& n=nodes[stack[--size]];
        if(!box(from,motion,n.lo,n.hi,result.fraction))continue;
        if(n.count==0){stack[size++]=n.left;stack[size++]=n.right;continue;}
        for(int i=n.start;i<n.start+n.count;++i){
            const auto& t=triangles[i];
            if(t.surface==terrainSurface && !includeTerrain)continue;
            const auto* face=t.surface>=0?&vehicleShapes[vehicleParts[t.surface].shape][t.faceOrMaterial]:nullptr;
            if(frontFacesOnly && face){
                const auto& basis=vehicleParts[t.surface].matrix;
                const Vec3f position{basis.m[12],basis.m[13],basis.m[14]};
                const auto start=vehicleSurfaceInverseDirection(basis,from-position);
                const auto end=start+vehicleSurfaceInverseDirection(basis,motion);
                VehicleFaceContact contact;
                if(!VehicleFaceContact::intersect(face->a,face->b,face->c,face->normal,start,end,contact) ||
                   contact.fraction>result.fraction)continue;
                result.hit=true;result.fraction=contact.fraction;result.normal=vehicleSurfaceDirection(basis,face->normal);
                result.point=vehicleSurfaceDirection(basis,contact.point)+position;result.terrain=false;result.material=face->material;result.penetration=contact.depth;
                continue;
            }
            const auto ab=t.b-t.a,ac=t.c-t.a,h=cross(motion,ac);
            const float determinant=dot(ab,h);if(std::abs(determinant)<1e-8f || (frontFacesOnly && determinant>0))continue;
            const float inverse=1/determinant;const auto s=from-t.a;
            const float u=dot(s,h)*inverse;if(u<0||u>1)continue;
            const auto q=cross(s,ab);const float v=dot(motion,q)*inverse;if(v<0||u+v>1)continue;
            const float fraction=dot(ac,q)*inverse;if(fraction<0||fraction>result.fraction)continue;
            result.hit=true;result.fraction=fraction;result.point=from+motion*fraction;result.normal=normalize(cross(ab,ac));
            result.terrain=t.surface==terrainSurface;result.material=face?face->material:t.faceOrMaterial;result.penetration=-1.f;
            if(dot(result.normal,motion)>0)result.normal=result.normal*-1.f;
        }
    }
    if(result.terrain)result.material=ground.at(result.point);
    return result;
}
