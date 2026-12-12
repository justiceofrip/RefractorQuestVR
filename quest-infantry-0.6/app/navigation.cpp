#include "navigation.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
using namespace obf2;
namespace {
constexpr int dx[8]={1,0,-1,0,1,-1,-1,1},dz[8]={0,1,0,-1,1,1,-1,-1};
bool finite(Vec3f p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
}
void Navigation::build(Vec3f center,float extent,float spacing,Ground sample,Passage clear){
    if(!finite(center)||!std::isfinite(extent)||!std::isfinite(spacing)||extent<1||extent>150||spacing<.5f||spacing>5||!sample||!clear)throw std::runtime_error("Invalid navigation setup");
    float half=int(extent*2/spacing)*spacing*.5f;
    buildRegion(center-Vec3f{half,0,half},center+Vec3f{half,0,half},spacing,std::move(sample),std::move(clear));
}
void Navigation::buildRegion(Vec3f low,Vec3f high,float spacing,Ground sample,Passage clear){
    cell=spacing;origin=low;size=int(std::round((high.x-low.x)/cell))+1;rows=int(std::round((high.z-low.z)/cell))+1;
    if(size<2||rows<2||size>1024||rows>1024)throw std::runtime_error("Invalid navigation region");
    ground=std::move(sample);passage=std::move(clear);nodes.assign(size*rows,{});
    for(int z=0;z<rows;z++)for(int x=0;x<size;x++){
        auto& n=nodes[z*size+x];n.valid=ground(origin+Vec3f{x*cell,0,z*cell},n.point)&&finite(n.point);
    }
    // Cardinal links first. Diagonals require both adjacent cardinal edges at
    // both ends, so a thin obstacle cannot be cut across at a grid corner.
    for(int pass=0;pass<2;pass++)for(int z=0;z<rows;z++)for(int x=0;x<size;x++){
        auto& n=nodes[z*size+x];if(!n.valid)continue;
        for(int k=pass?4:0;k<(pass?8:4);k++){
            int nx=x+dx[k],nz=z+dz[k];if(nx<0||nz<0||nx>=size||nz>=rows)continue;
            const auto& next=nodes[nz*size+nx];if(!next.valid)continue;
            if(pass){int a=dx[k]>0?0:2,b=dz[k]>0?1:3;
                if(!(n.links&(1u<<a))||!(n.links&(1u<<b))||!(next.links&(1u<<((a+2)%4)))||!(next.links&(1u<<((b+2)%4))))continue;
            }
            if(passage(n.point,next.point))n.links|=1u<<k;
        }
    }
}
int Navigation::nearest(Vec3f p,float limit) const{
    if(!finite(p))return -1;int best=-1;float distance=limit;
    int x=int(std::floor((p.x-origin.x)/cell)),z=int(std::floor((p.z-origin.z)/cell)),r=int(std::ceil(limit/cell))+1;
    for(int j=std::max(0,z-r);j<=std::min(rows-1,z+r);j++)for(int k=std::max(0,x-r);k<=std::min(size-1,x+r);k++){
        int i=j*size+k;if(!nodes[i].valid)continue;float d=length(nodes[i].point-p);
        if(d<distance&&passage(p,nodes[i].point)){best=int(i);distance=d;}}
    return best;
}
bool Navigation::step(Vec3f from,Vec3f wanted,Vec3f& result) const{
    if(!ground||!finite(from)||!finite(wanted)||wanted.x<origin.x||wanted.z<origin.z||wanted.x>origin.x+(size-1)*cell||wanted.z>origin.z+(rows-1)*cell)return false;
    Vec3f p;if(!ground(wanted,p)||!finite(p)||!passage(from,p))return false;result=p;return true;
}
std::vector<Vec3f> Navigation::route(Vec3f from,Vec3f to) const{
    if(nodes.empty())return {};int start=nearest(from,3),goal=nearest(to,5);if(start<0||goal<0)return {};
    std::vector<float> cost(nodes.size(),std::numeric_limits<float>::infinity());std::vector<int> parent(nodes.size(),-1);std::vector<bool> closed(nodes.size(),false);
    using Entry=std::pair<float,int>;std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> open;
    auto heuristic=[&](int n){return length(nodes[n].point-nodes[goal].point);};
    cost[start]=0;open.push({heuristic(start),start});
    while(!open.empty()){
        int current=open.top().second;open.pop();if(closed[current])continue;closed[current]=true;if(current==goal)break;
        for(int k=0;k<8;k++)if(nodes[current].links&(1u<<k)){
            int next=current+dz[k]*size+dx[k];float candidate=cost[current]+length(nodes[next].point-nodes[current].point);
            if(candidate<cost[next]){cost[next]=candidate;parent[next]=current;open.push({candidate+heuristic(next),next});}
        }
    }
    if(!closed[goal])return {};std::vector<Vec3f> result;
    for(int i=goal;i!=-1;i=parent[i]){result.push_back(nodes[i].point);if(i==start)break;}
    std::reverse(result.begin(),result.end());
    // Only append an exact destination when it has a clear grounded connection.
    Vec3f end;if(step(result.back(),to,end)&&length(end-result.back())>.01f)result.push_back(end);
    // Skip visible intermediate nodes, including a nearest node behind the
    // mover. Frequent replanning must not make a soldier walk back and forth.
    std::vector<Vec3f> smooth;Vec3f anchor=from;size_t at=0;
    while(at<result.size()){
        size_t far=at;for(size_t i=at+1;i<result.size();i++){if(!passage(anchor,result[i]))break;far=i;}
        smooth.push_back(result[far]);anchor=result[far];at=far+1;
    }
    return smooth;
}
std::vector<Vec3f> Navigation::spawnSites(Vec3f player,unsigned count,unsigned wave)const{
    std::vector<Vec3f> result;if(nodes.empty()||count>8)return result;
    // Deterministic scan, varying with the wave. Require a route to the player,
    // adequate distance, and space between newly spawned opponents.
    size_t start=(wave*109u)%nodes.size();
    for(size_t i=0;i<nodes.size()&&result.size()<count;i++){
        const auto& n=nodes[(i+start)%nodes.size()];float distance=length(n.point-player);
        if(!n.valid||distance<18||distance>36)continue;
        bool separated=true;for(auto p:result)if(length(p-n.point)<8)separated=false;
        if(separated&&!route(n.point,player).empty())result.push_back(n.point);
    }
    if(result.size()!=count)result.clear();return result;
}
size_t Navigation::validCount()const{return std::count_if(nodes.begin(),nodes.end(),[](const auto& n){return n.valid;});}
