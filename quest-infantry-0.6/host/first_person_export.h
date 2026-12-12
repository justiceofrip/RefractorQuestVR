#pragma once
#include "obf2/anim/system.h"
#include "obf2/mesh/skinning.h"
#include "obf2/game/scene.h"
#include <algorithm>
#include <array>
#include <map>

// Keep material-local inverse binds and native joint indices. The renderer can
// share the same arms across every item and upload just one pose for both eyes.
static void appendItemAttachments(mesh::RenderMesh& root,FileSystem& files,const game::Registry& registry,const std::string& name){
    const auto tree=game::flattenObject(registry,name);
    if(!tree)throw std::runtime_error("Missing item template "+name);
    for(const auto& part:tree->parts){
        if(part.depth==0||part.className!="SimpleObject"||part.geometryName.empty()||part.geometryPart>=0)continue;
        auto path=game::resolveGeometryPath(files,part.file,part.geometryName,&registry);
        auto piece=game::loadMesh(files,path,0,0,false);
        if(!piece)throw std::runtime_error("Missing item attachment "+part.templateName);
        mesh::compactVertices(*piece);
        piece->vertexPart.assign(piece->vertices.size(),0);
        game::applyPartTransforms(*piece,{{0,part.transform}});
        mesh::appendSkinned(root,*piece);
        root.vertexPart.insert(root.vertexPart.end(),piece->vertices.size(),0);
    }
}

class FirstPersonExport {
    FileSystem& files;
    const game::Registry& definitions;
    mesh::Skeleton skeleton;
    int firstPart;
    std::ofstream data, materials, audit;
    unsigned materialCount=0;
    static mesh::Mat4 identity(){
        mesh::Mat4 m{};m.m[0]=m.m[5]=m.m[10]=m.m[15]=1;return m;
    }
    mesh::RenderMesh geometry(const game::ObjectTemplate& obj){
        auto path=game::resolveGeometryPath(files,obj.file,std::string(obj.text("geometry")),&definitions);
        auto m=game::loadMesh(files,path,0,0,false);
        if(!m)throw std::runtime_error("Missing first-person geometry "+path);
        mesh::compactVertices(*m);return std::move(*m);
    }
    void writeMesh(const mesh::RenderMesh& m,bool arms){
        put(data,uint32_t(m.ranges.size()));
        for(const auto& r:m.ranges){
            if(r.maps.empty()||!r.indexCount)throw std::runtime_error("Empty first-person material");
            materials<<materialCount<<'\t'<<r.alphaMode<<'\t'<<r.technique<<'\t'<<r.maps.front()<<'\n';
            put(data,materialCount++);
            mesh::Rig rig;
            if(arms)rig=m.rigs.at(r.rig);
            else{
                auto parts=1+*std::max_element(m.vertexPart.begin(),m.vertexPart.end());
                if(firstPart+parts>int(skeleton.bones.size()))throw std::runtime_error("Missing part bone");
                for(int part=0;part<parts;++part)rig.bones.push_back({uint32_t(firstPart+part),identity()});
            }
            if(rig.bones.empty()||rig.bones.size()>26)throw std::runtime_error("Invalid first-person palette");
            put(data,uint32_t(rig.bones.size()));
            for(auto& b:rig.bones){put(data,b.id);put(data,b.transform);}
            std::map<uint32_t,uint32_t> remap;std::vector<uint32_t> source,indices;
            for(unsigned i=0;i<r.indexCount;i++){
                auto original=m.indices.at(r.indexStart+i);
                auto [it,added]=remap.emplace(original,uint32_t(source.size()));
                if(added)source.push_back(original);
                indices.push_back(it->second);
            }
            put(data,uint32_t(source.size()));put(data,uint32_t(indices.size()));
            for(auto index:source){
                auto v=m.vertices.at(index);mesh::SkinBinding skin;
                if(arms)skin=m.skin.at(index);
                else skin.boneA=skin.boneB=m.vertexPart.at(index);
                if(skin.weight==1)skin.boneB=skin.boneA;
                if(skin.weight==0)skin.boneA=skin.boneB;
                if(skin.boneA>=rig.bones.size()||skin.boneB>=rig.bones.size())throw std::runtime_error("Invalid first-person binding");
                float packed[]={v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,
                    v.uv[0],v.uv[1],float(skin.boneA),float(skin.boneB),skin.weight};
                put(data,packed);
            }
            data.write(reinterpret_cast<const char*>(indices.data()),indices.size()*4);
        }
    }
    mesh::BoneAnimation readClip(const std::string& path){
        std::string error;auto bytes=files.read(path);
        auto clip=bytes?mesh::loadBoneAnimation(*bytes,&error):std::nullopt;
        if(!clip||!clip->frameCount)throw std::runtime_error("Missing clip "+path+" "+error);
        return std::move(*clip);
    }
public:
    FirstPersonExport(FileSystem& fs,const game::Registry& registry,const std::filesystem::path& out,unsigned count,const std::array<std::string,2>& bodies):
        files(fs),definitions(registry),data(out/"firstperson.raw",std::ios::binary),materials(out/"firstperson-materials.tsv"),audit(out/"firstperson-clips.tsv"){
        const auto* soldier=registry.find(bodies[0]);
        if(!soldier)throw std::runtime_error("Missing original soldier: "+bodies[0]);
        auto ske=files.read(std::string(soldier->text("skeleton1p")));
        if(!ske)throw std::runtime_error("Missing original hand skeleton");
        skeleton=mesh::loadSkeleton(*ske).value();firstPart=skeleton.find("mesh1");
        if(firstPart<0)throw std::runtime_error("Missing first-person item root");
        put(data,uint32_t(skeleton.bones.size()));put(data,uint32_t(firstPart));put(data,uint32_t(skeleton.find("Camerabone")));put(data,count);
        for(const auto& name:bodies){
            const auto* body=registry.find(name);if(!body)throw std::runtime_error("Missing original soldier: "+name);
            writeMesh(geometry(*body),true);
        }
    }
    void item(const game::ObjectTemplate& obj,unsigned model){
        auto m=geometry(obj);appendItemAttachments(m,files,definitions,obj.name);
        if(m.vertexPart.size()!=m.vertices.size())throw std::runtime_error("Invalid bundled mesh "+obj.name);
        put(data,model);writeMesh(m,false);
        std::string error;auto graph=anim::System::load(files,std::string(obj.text("animationSystem1P")),&error);
        if(!graph)throw std::runtime_error("Missing graph "+obj.name+" "+error);
        const auto& bundles=graph->bundles();
        const auto ready=bundles.contains("still")?"still":"normal_still";
        const auto& standPath=bundles.at(ready).animations.at(0);
        auto stand=readClip(standPath);auto readyPose=mesh::poseSkeleton(skeleton,&stand,0);
        auto anchor=readyPose.at(skeleton.find("Camerabone"));
        const auto& wrist=readyPose.at(skeleton.find("R_wrist"));
        const auto& knuckle=readyPose.at(skeleton.find("R_index_1"));
        for(int k=0;k<3;k++)anchor.m[12+k]=(wrist.m[12+k]+knuckle.m[12+k])*.5f;
        std::array<std::string,6> keys{ready,"deploy","fire","reload","reload_2","reload_3"};
        for(const auto& key:keys){
            auto b=bundles.find(key);
            if(b==bundles.end()||b->second.animations.empty()){put(data,uint32_t(0));continue;}
            const auto& path=b->second.animations.front();auto clip=readClip(path);
            put(data,clip.frameCount);
            audit<<obj.name<<'\t'<<key<<'\t'<<clip.frameCount<<'\t'<<path<<'\n';
            for(unsigned f=0;f<clip.frameCount;f++){
                auto pose=mesh::poseSkeleton(skeleton,&clip,f);
                for(const auto& bone:pose){
                    // Convert the joint from original camera space into the held
                    // palm frame with the original camera axes, then switch to OpenXR -Z.
                    mesh::Mat4 local=identity();
                    for(int col=0;col<4;col++)for(int row=0;row<3;row++){
                        float value=0;
                        for(int k=0;k<3;k++)value+=anchor.m[row*4+k]*(bone.m[col*4+k]-(col==3?anchor.m[12+k]:0.f));
                        local.m[col*4+row]=row==2?-value:value;
                    }
                    put(data,local);
                }
            }
        }
        if(!data||!materials||!audit)throw std::runtime_error("First-person export failed");
    }
};
