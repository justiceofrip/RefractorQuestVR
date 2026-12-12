#include "infantry_nav.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <limits>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

using namespace obf2;
namespace {
Vec3f nearestOnTriangle(Vec3f p,Vec3f a,Vec3f b,Vec3f c){
    const Vec3f ab=b-a,ac=c-a,ap=p-a;
    const float d1=dot(ab,ap),d2=dot(ac,ap);
    if(d1<=0 && d2<=0)return a;
    const Vec3f bp=p-b;const float d3=dot(ab,bp),d4=dot(ac,bp);
    if(d3>=0 && d4<=d3)return b;
    const float vc=d1*d4-d3*d2;
    if(vc<=0 && d1>=0 && d3<=0)return a+ab*(d1/(d1-d3));
    const Vec3f cp=p-c;const float d5=dot(ab,cp),d6=dot(ac,cp);
    if(d6>=0 && d5<=d6)return c;
    const float vb=d5*d2-d1*d6;
    if(vb<=0 && d2>=0 && d6<=0)return a+ac*(d2/(d2-d6));
    const float va=d3*d6-d5*d4;
    if(va<=0 && d4>=d3 && d5>=d6)return b+(c-b)*((d4-d3)/((d4-d3)+(d5-d6)));
    const float denom=1.f/(va+vb+vc);
    return a+ab*(vb*denom)+ac*(vc*denom);
}
}
namespace {
constexpr float binSize=16.f;
int bin(float x){return int(std::floor(x/binSize));}
}
void InfantryNav::indexFaces(){
    spatial.clear();
    for(size_t i=0;i<faces.size();++i){
        const auto& f=faces[i].vertices;
        auto a=vertices[f[0]],b=vertices[f[1]],c=vertices[f[2]];
        for(int z=bin(std::min({a.z,b.z,c.z}));z<=bin(std::max({a.z,b.z,c.z}));++z)
            for(int x=bin(std::min({a.x,b.x,c.x}));x<=bin(std::max({a.x,b.x,c.x}));++x)
                spatial[{x,z}].push_back(int(i));
    }
}
int InfantryNav::nearest(Vec3f p,Vec3f& onMesh)const{
    float best=std::numeric_limits<float>::infinity();
    int result=-1;
    auto consider=[&](int i){
        const auto& v=faces[i].vertices;
        Vec3f at=nearestOnTriangle(p,vertices[v[0]],vertices[v[1]],vertices[v[2]]);
        const auto delta=at-p;
        float d=dot(delta,delta);
        if(d<best || (d==best && i<result)){best=d;onMesh=at;result=i;}
    };
    int x=bin(p.x),z=bin(p.z);
    for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
        auto it=spatial.find({x+dx,z+dz});
        if(it!=spatial.end())for(int i:it->second)consider(i);
    }
    // Outside the nine searched bins any triangle is at least one bin away.
    if(best>=binSize*binSize)for(size_t i=0;i<faces.size();++i)consider(int(i));
    return result;
}
void InfantryNav::load(FileSystem& files,const level::GameplayObjects& gameplay,const std::string& levelName,
                       const std::vector<level::StaticObject>& objects,const game::Registry& registry,
                       const server::CollisionWorld& collision,const RoundRules& settings,const obf2::level::Level& terrain,const obf2::server::PhysicsConstants& body){

    const std::string base="Levels/"+levelName+"/";
    auto mesh=files.read(base+"GTSData/output/Infantry.vbf");
    auto orders=files.read(base+"gamemodes/sp1/16/ai/StrategicAreas.ai");
    if(!mesh || mesh->size()<12 || !orders)throw std::runtime_error("Original infantry navigation missing");
    auto word=[&](size_t offset){uint32_t v;std::memcpy(&v,mesh->data()+offset,4);return v;};
    // VBF starts with the number of mesh blocks. Each block has its own
    // vertex/triangle indices and one material byte per triangle.
    const uint32_t blocks=word(0);
    if(!blocks||blocks>1024)throw std::runtime_error("Invalid infantry mesh count");
    size_t offset=4;vertices.clear();faces.clear();fields.clear();
    std::vector<uint32_t> faceBlocks;
    for(uint32_t block=0;block<blocks;++block){
        if(offset+8>mesh->size())throw std::runtime_error("Short infantry navigation header");
        const unsigned nv=word(offset),nf=word(offset+4);offset+=8;
        const uint64_t bytes=12ull*nv+13ull*nf;
        if(!nv||!nf||bytes>mesh->size()-offset)throw std::runtime_error("Invalid infantry block size");
        const unsigned base=unsigned(vertices.size());
        for(unsigned i=0;i<nv;++i){
            float p[3];std::memcpy(p,mesh->data()+offset+12*i,12);
            if(!std::isfinite(p[0]+p[1]+p[2]))throw std::runtime_error("Invalid navigation vertex");
            vertices.push_back({p[0],p[1],p[2]});
        }
        for(unsigned i=0;i<nf;++i){
            auto& f=faces.emplace_back();
            faceBlocks.push_back(block);
            for(unsigned j=0;j<3;++j){
                unsigned index=word(offset+12ull*nv+12ull*i+4*j);
                if(index>=nv)throw std::runtime_error("Invalid infantry face");
                f.vertices[j]=base+index;f.center=f.center+vertices[base+index]*(1.f/3);
            }
        }
        offset+=bytes;
    }
    if(offset!=mesh->size())throw std::runtime_error("Trailing infantry mesh data");
    struct Link {int face,edge;};
    std::unordered_map<uint64_t,Link> shared;
    for(size_t i=0;i<faces.size();++i){
        auto& f=faces[i];
        for(int j=0;j<3;++j){
            unsigned a=f.vertices[j],b=f.vertices[(j+1)%3];
            const auto key=(uint64_t(std::min(a,b))<<32)|std::max(a,b);
            auto [it,newEdge]=shared.emplace(key,Link{int(i),j});
            if(newEdge)continue;
            auto [other,edge]=it->second;
            if(faces[other].neighbour[edge]>=0)throw std::runtime_error("Ambiguous infantry edge");
            f.neighbour[j]=other;faces[other].neighbour[edge]=int(i);
        }
    }
    // VBF blocks have private vertex indices. Join only opposite, coincident
    // boundary edges from two distinct blocks. Keep stacked floors and islands separate.
    using Point=std::array<float,3>;
    using Edge=std::pair<Point,Point>;
    auto point=[&](unsigned vertex){auto v=vertices[vertex];return Point{v.x,v.y,v.z};};
    std::map<Edge,std::vector<Link>> seams;
    if(blocks>1){
        for(const auto& [_,link]:shared){
            auto& f=faces[link.face];
            if(f.neighbour[link.edge]>=0)continue;
            Point a=point(f.vertices[link.edge]),b=point(f.vertices[(link.edge+1)%3]);
            if(a!=b)seams[std::minmax(a,b)].push_back(link);
        }
        for(const auto& [_,links]:seams){
            if(links.size()!=2)continue;
            const auto a=links[0],b=links[1];
            if(faceBlocks[a.face]==faceBlocks[b.face])continue;
            auto& fa=faces[a.face];auto& fb=faces[b.face];
            if(point(fa.vertices[a.edge])!=point(fb.vertices[(b.edge+1)%3]))continue;
            fa.neighbour[a.edge]=b.face;fb.neighbour[b.edge]=a.face;
        }
    }
    // Destroyable gates have walkable VBF triangles even while the boards are intact.
    // Their map templates supply the closed volume in the placed object's local space.
    for(const auto& placed:objects){
        const auto* object=registry.find(placed.templateName);
        if(!object || !object->number("usedByAi").value_or(0) ||
           object->number("initiallyWalkable").value_or(1)!=0)continue;
        const auto* lowProperty=object->property("minCorner");
        const auto* highProperty=object->property("maxCorner");
        if(!lowProperty || !highProperty)continue;
        const auto low=lowProperty->asVec3(),high=highProperty->asVec3();
        if(!low || !high)continue;
        Mat4 pose=placed.hasTransform?placed.transform:translation(placed.position);
        if(!placed.hasTransform && placed.hasRotation)
            pose=pose*rotationYawPitchRoll(placed.rotation.x,placed.rotation.y,placed.rotation.z);
        const auto origin=transformPoint(pose,{});
        const auto x=transformDirection(pose,{1,0,0}),y=transformDirection(pose,{0,1,0}),z=transformDirection(pose,{0,0,1});
        auto local=[&](Vec3f p){
            const auto d=p-origin;
            return Vec3f{dot(d,x)/dot(x,x),dot(d,y)/dot(y,y),dot(d,z)/dot(z,z)};
        };
        auto closedSegment=[&](Vec3f a,Vec3f b){
            a=local(a);b=local(b);
            float enter=0,leave=1;
            auto axis=[&](float start,float end,float min,float max){
                float delta=end-start;
                if(delta==0)return start>=min && start<=max;
                float u=(min-start)/delta,v=(max-start)/delta;
                if(u>v)std::swap(u,v);
                enter=std::max(enter,u);leave=std::min(leave,v);
                return enter<=leave;
            };
            return axis(a.x,b.x,low->x,high->x) && axis(a.y,b.y,low->y,high->y) && axis(a.z,b.z,low->z,high->z);
        };
        for(size_t i=0;i<faces.size();++i){
            auto& face=faces[i];
            for(unsigned j=0;j<3;++j){
                int neighbour=face.neighbour[j];
                if(neighbour<=int(i))continue;
                auto edge=(vertices[face.vertices[j]]+vertices[face.vertices[(j+1)%3]])*.5f;
                auto& next=faces[neighbour];
                if(!closedSegment(face.center,edge) && !closedSegment(edge,next.center))continue;
                for(auto& back:next.neighbour)if(back==int(i))back=-1;
                face.neighbour[j]=-1;
            }
        }
    }
    auto lower=[](std::string value){
        std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return std::tolower(c);});
        return value;
    };
    std::unordered_map<int,std::string> areaForPoint;
    std::unordered_map<std::string,Vec3f> targets;
    std::istringstream script(std::string(reinterpret_cast<const char*>(orders->data()),orders->size()));
    std::string line,area;
    while(std::getline(script,line)){
        std::istringstream row(line);std::string command;row>>command;
        std::transform(command.begin(),command.end(),command.begin(),[](unsigned char c){return std::tolower(c);});
        if(command=="aistrategicarea.createfromcontrolpoint"){
            std::string name;int id;
            if(row>>name>>id)areaForPoint[id]=lower(name);
        }
        if(command=="aistrategicarea.setactive"){row>>area;area=lower(area);}
        if(command=="aistrategicarea.setorderposition"){
            std::string type;Vec3f target;char s1,s2;
            if(row>>type>>target.x>>s1>>target.y>>s2>>target.z && s1=='/' && s2=='/' && lower(type)=="infantry")targets[area]=target;
        }
    }
    indexFaces();
    const float walkableNormal=std::cos(settings.navSlope*std::acos(-1.f)/180.f);
    std::vector<server::MeshContact> hits;
    auto floorPoint=[&](Vec3f point){
        const float floor=terrain.groundHeightAt(point);
        float support=0;
        const bool onMesh=collision.groundHeight(point+Vec3f{0,settings.navRadius,0},settings.navAllowedHeightDiff,walkableNormal,&support);
        // The local order surface is preserved on bridges and stacked floors.
        const float y=onMesh?std::max(floor,support):floor;
        if(std::abs(y-point.y)<=settings.navAllowedHeightDiff)point.y=y;
        return point;
    };
    const auto heights=server::soldierSphereHeights(body);
    auto crossesWall=[&](Vec3f from,Vec3f to){
        const auto delta=to-from;
        for(float h:heights){
            hits.clear();
            collision.sphereContacts(from+Vec3f{0,h,0},delta,body.radius,hits);
            collision.sphereContacts(to+Vec3f{0,h,0},delta*(-1.f),body.radius,hits);
            for(const auto& hit:hits)
                if(hit.staticSurface && hit.depth<0 && hit.normal.y<walkableNormal)return true;
        }
        return false;
    };
    std::vector<Vec3f> floors;
    floors.reserve(faces.size());
    for(const auto& face:faces)floors.push_back(floorPoint(face.center));
    std::vector<unsigned char> obstructed(faces.size());
    for(size_t i=0;i<faces.size();++i){
        auto& face=faces[i];
        for(unsigned j=0;j<3;++j){
            int neighbour=face.neighbour[j];
            if(neighbour<=int(i))continue;
            const auto portal=floorPoint((vertices[face.vertices[j]]+vertices[face.vertices[(j+1)%3]])*.5f);
            auto& next=faces[neighbour];
            if(!crossesWall(floors[i],portal) && !crossesWall(portal,floors[neighbour]))continue;
            const auto back=std::find(next.neighbour.begin(),next.neighbour.end(),int(i));
            obstructed[i]|=1u<<j;
            obstructed[neighbour]|=1u<<unsigned(back-next.neighbour.begin());
        }
    }
    auto buildFields=[&](bool clearanceOnly,std::vector<Field>& result){
        for(const auto& cp:gameplay.controlPoints){
            if(cp.unableToChangeTeam)continue;
            auto areaName=areaForPoint.find(cp.id);
            auto target=targets.find(areaName!=areaForPoint.end()?areaName->second:lower(cp.nameKey));
            if(target==targets.end())throw std::runtime_error("Infantry order missing at "+cp.nameKey);
            Field field{cp.id,{},std::vector<int>(faces.size(),-1)};
            int goal=nearest(target->second,field.endpoint);
            auto offset=field.endpoint-cp.position;
            if(goal<0)throw std::runtime_error("Infantry order has no navigation mesh at "+cp.nameKey);
            using Entry=std::pair<float,int>;
            std::vector<float> dist(faces.size(),std::numeric_limits<float>::infinity());
            std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
            dist[goal]=0;field.exitEdge[goal]=3;queue.push({0,goal});
            while(!queue.empty()){
                auto [cost,i]=queue.top();queue.pop();if(cost!=dist[i])continue;
                for(unsigned edge=0;edge<3;++edge){
                    const int j=faces[i].neighbour[edge];
                    if(j<0 || (clearanceOnly && (obstructed[i]&(1u<<edge))))continue;
                    const float via=cost+length(faces[j].center-faces[i].center);
                    if(via>=dist[j])continue;
                    auto& neighbours=faces[j].neighbour;
                    field.exitEdge[j]=int(std::find(neighbours.begin(),neighbours.end(),i)-neighbours.begin());
                    dist[j]=via;queue.push({via,j});
                }
            }
            // An infantry order can be a staging position outside its flag trigger.
            // Continue across connected native faces until the squad can actually capture.
            if(offset.x*offset.x+offset.z*offset.z>cp.radius*cp.radius){
                int captureFace=-1;
                Vec3f capturePoint{};
                float nearestDistance=std::numeric_limits<float>::infinity();
                for(size_t i=0;i<faces.size();i++){
                    if(field.exitEdge[i]<0)continue;
                    const auto& v=faces[i].vertices;
                    auto at=nearestOnTriangle(cp.position,vertices[v[0]],vertices[v[1]],vertices[v[2]]);
                    auto delta=at-cp.position;
                    const float distance=dot(delta,delta);
                    if(delta.x*delta.x+delta.z*delta.z<=cp.radius*cp.radius && distance<nearestDistance){
                        captureFace=int(i);capturePoint=at;nearestDistance=distance;
                    }
                }
                if(clearanceOnly && captureFace<0)continue;
                if(captureFace<0)throw std::runtime_error("No walkable capture area from order at "+cp.nameKey);
                field.captureApproach.push_back(capturePoint);
                while(captureFace!=goal){
                    const auto& f=faces[captureFace];const int edge=field.exitEdge[captureFace];
                    field.captureApproach.push_back((vertices[f.vertices[edge]]+vertices[f.vertices[(edge+1)%3]])*.5f);
                    captureFace=f.neighbour[edge];
                }
                std::reverse(field.captureApproach.begin(),field.captureApproach.end());
            }
            result.push_back(std::move(field));
        }
    };
    clearFields.clear();
    buildFields(false,fields);
    buildFields(true,clearFields);
}
std::vector<Vec3f> InfantryNav::route(Vec3f from,int id)const{
    Vec3f at;int face=nearest(from,at);
    if(face<0 || length(at-from)>4.f)return {};
    const Field* field=nullptr;
    for(const auto* choices:{&clearFields,&fields}){
        auto candidate=std::find_if(choices->begin(),choices->end(),[&](const auto& f){return f.id==id;});
        if(candidate!=choices->end() && candidate->exitEdge[face]>=0){field=&*candidate;break;}
    }
    if(!field)return {};
    std::vector<Vec3f> path{at};
    for(int edge=field->exitEdge[face];edge!=3;edge=field->exitEdge[face]){
        auto& f=faces[face];
        // Consecutive portal midpoints share a triangle. Their segment stays on its surface.
        path.push_back((vertices[f.vertices[edge]]+vertices[f.vertices[(edge+1)%3]])*.5f);
        face=f.neighbour[edge];
    }
    path.push_back(field->endpoint);
    path.insert(path.end(),field->captureApproach.begin(),field->captureApproach.end());
    return path;
}


std::vector<Vec3f> InfantryNav::routeTo(Vec3f from,Vec3f to,float maximumLength)const{
    if(!(maximumLength>0) || length(from-to)>maximumLength)return {};
    Vec3f start,finish;
    const int first=nearest(from,start),last=nearest(to,finish);
    if(first<0 || last<0 || length(from-start)>4 || length(to-finish)>4)return {};
    if(first==last)return {start,finish};
    struct Parent {float distance;int face;int edge;};
    std::map<int,Parent> parents;
    using Entry=std::pair<float,int>;
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> open;
    parents[first]={0,-1,-1};
    open.push({0,first});
    while(!open.empty()){
        const int face=open.top().second;
        open.pop();
        if(face==last)break;
        const auto& current=faces[face];
        for(int edge=0;edge<3;++edge){
            const int next=current.neighbour[edge];
            if(next<0)continue;
            float distance=parents[face].distance+length(faces[next].center-current.center);
            float estimate=distance+length(faces[next].center-faces[last].center);
            // Triangle-centre distance is a search cost. Check the actual path below.
            if(estimate>maximumLength+2*binSize)continue;
            auto it=parents.find(next);
            if(it!=parents.end() && it->second.distance<=distance)continue;
            parents[next]={distance,face,edge};
            open.push({estimate,next});
        }
    }
    if(!parents.count(last))return {};
    std::vector<Vec3f> path{finish};
    for(int face=last;face!=first;){
        const auto parent=parents.at(face);
        const auto& v=faces[parent.face].vertices;
        path.push_back((vertices[v[parent.edge]]+vertices[v[(parent.edge+1)%3]])*.5f);
        face=parent.face;
    }
    path.push_back(start);
    std::reverse(path.begin(),path.end());
    float distance=length(from-start);
    for(size_t i=1;i<path.size();++i)distance+=length(path[i]-path[i-1]);
    return distance<=maximumLength?path:std::vector<Vec3f>{};
}
