#include "soldier_hit.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
using namespace obf2;

namespace {
template<class T> T read(std::istream& in) {
    T value{};
    if(!in.read(reinterpret_cast<char*>(&value),sizeof(value)))throw std::runtime_error("Short soldier hit pose");
    return value;
}
std::string readName(std::istream& in) {
    auto size=read<uint32_t>(in);
    if(size==0 || size>128)throw std::runtime_error("Invalid soldier collision bone name");
    std::string name(size,'\0');
    if(!in.read(name.data(),size))throw std::runtime_error("Short soldier collision bone name");
    return name;
}
Vec3f mix(Vec3f a,Vec3f b,float weight){return a+(b-a)*weight;}

// Work in metres along a unit ray, using double precision for grazing contact.
double sphereEntry(double x,double y,double z,double dx,double dy,double dz,double radius) {
    const double projection=x*dx+y*dy+z*dz;
    const double distance=x*x+y*y+z*z-radius*radius;
    if(distance<=0)return 0;
    const double discriminant=projection*projection-distance;
    if(discriminant<0 || projection>=0)return INFINITY;
    return distance/(-projection+std::sqrt(discriminant));
}
float capsuleEntry(Vec3f from,Vec3f direction,float distance,Vec3f start,Vec3f end,float radius) {
    const auto axis=end-start,offset=from-start;
    double axisLength=length(axis);
    Vec3f unit=axisLength>1.e-8?axis*(1.f/float(axisLength)):Vec3f{};
    double a=dot(offset,unit),d=dot(direction,unit);
    const auto inside=offset-unit*float(std::clamp(a,0.,axisLength));
    if(dot(inside,inside)<=radius*radius)return 0;
    if(distance==0)return 2;
    auto cap=[&](Vec3f v){return sphereEntry(v.x,v.y,v.z,direction.x,direction.y,direction.z,radius);};
    double nearest=std::min(cap(offset),cap(from-end));
    if(axisLength>1.e-8){
        auto radialStart=offset-unit*float(a),radialDirection=direction-unit*float(d);
        double qa=dot(radialDirection,radialDirection),qb=dot(radialStart,radialDirection);
        double qc=dot(radialStart,radialStart)-double(radius)*radius;
        double discriminant=qb*qb-qa*qc;
        if(qa>1.e-12 && discriminant>=0){
            double t=(-qb-std::sqrt(discriminant))/qa,along=a+d*t;
            if(t>=0 && along>=0 && along<=axisLength)nearest=std::min(nearest,t);
        }
    }
    return nearest<=distance?float(nearest/distance):2.f;
}
}

SoldierAnimationFrame soldierCycleFrame(float elapsedOrDistance,unsigned loopLength,float cycle){
    const double phase=std::fmod(double(std::max(0.f,elapsedOrDistance)),double(cycle));
    const double frame=phase*loopLength/cycle;
    const auto first=unsigned(frame)%loopLength;
    return {first,(first+1)%loopLength,float(frame-std::floor(frame))};
}
SoldierAnimationFrame soldierOneShotFrame(float frame,unsigned count){
    frame=std::clamp(frame,0.f,float(count-1));
    unsigned first=unsigned(frame);
    return {first,std::min(first+1,count-1),frame-first};
}
ProneDirection soldierProneDirection(float speed,float side,float forward){
    if(speed<=2.f)return ProneDirection::Still;
    if(forward<-.5f)return ProneDirection::Backward;
    if(side>.5f)return ProneDirection::Right;
    if(side<-.5f)return ProneDirection::Left;
    return ProneDirection::Forward;
}
SoldierHitProfiles readSoldierHitProfiles(const std::string& filename){
    std::ifstream in(filename,std::ios::binary);
    char magic[4];
    if(!in.read(magic,4))throw std::runtime_error("Missing soldier hit poses: "+filename);
    bool directional=std::string(magic,4)=="BQH6";
    bool oneShot=directional || std::string(magic,4)=="BQH5";
    bool visuallyPosed=oneShot || std::string(magic,4)=="BQH4";
    bool nativeCycles=visuallyPosed || std::string(magic,4)=="BQH3";
    bool extended=nativeCycles || std::string(magic,4)=="BQH2";
    if(!extended && std::string(magic,4)!="BQH1")throw std::runtime_error("Unknown soldier hit pose format");
    const auto loop=read<uint32_t>(in);
    const auto fps=read<float>(in);
    const auto count=read<uint32_t>(in);
    if(loop!=48||fps!=24||!count||count>16)throw std::runtime_error("Invalid soldier hit pose header");
    SoldierHitProfiles profiles;
    std::array<float,3> sampleSpeeds{1.5f,1.5f,1.5f};
    if(extended)for(float& speed:sampleSpeeds){
        speed=read<float>(in);
        if(!(std::isfinite(speed) && speed>0))throw std::runtime_error("Invalid soldier animation sample speed");
    }
    std::array<float,6> cycles;
    for(unsigned i=0;i<cycles.size();++i){
        cycles[i]=nativeCycles?read<float>(in):(loop/fps)*(i%2?sampleSpeeds[i/2]:1.f);
        if(!(std::isfinite(cycles[i]) && cycles[i]>0))throw std::runtime_error("Invalid soldier animation cycle");
    }
    std::array<SoldierHitProfile::Clip,5> proneClips{};
    unsigned extraFrames=0;
    for(unsigned i=0;i<(directional?5u:unsigned(oneShot));++i){
        auto& clip=proneClips[i];
        clip.offset=extraFrames;clip.frames=read<uint32_t>(in);clip.fade=read<float>(in);
        if(clip.frames<2 || clip.frames>120 || !(clip.fade>=0 && clip.fade<=clip.frames/fps))
            throw std::runtime_error("Invalid soldier prone transition header");
        extraFrames+=clip.frames;
    }
    for(unsigned p=0;p<count;++p){
        auto [it,added]=profiles.try_emplace(readName(in));
        if(!added)throw std::runtime_error("Duplicate soldier profile");
        auto& profile=it->second;profile.loopLength=loop;profile.cycles=cycles;profile.visuallyPosed=visuallyPosed;
        profile.proneClips=proneClips;profile.extraFrames=extraFrames;
        profile.proneFrames=proneClips[0].frames;profile.proneFps=fps;profile.reverseFade=proneClips[0].fade;
        if(extended){
            profile.stances=3;
            profile.sampleSpeeds=sampleSpeeds;
            for(float& y:profile.cameraY)y=read<float>(in);
            const auto& y=profile.cameraY;
            if(!(std::isfinite(y[0])&&std::isfinite(y[2])&&y[0]>y[1]&&y[1]>y[2]))throw std::runtime_error("Invalid soldier camera heights");
        }
        auto bones=read<uint32_t>(in);
        if(bones==0 || bones>128)throw std::runtime_error("Invalid bone count");
        for(unsigned b=0;b<bones;++b){
            auto name=readName(in);auto mat=read<int32_t>(in);auto radius=read<float>(in);
            if(mat<0 || !(radius>0 && radius<2))throw std::runtime_error("Invalid bone material or radius");
            profile.bones.push_back({std::move(name),mat,radius});
        }
        for(unsigned i=0;i<(profile.stances*2*loop+extraFrames)*bones;++i){
            auto point=[&](){
                Vec3f v{read<float>(in),read<float>(in),read<float>(in)};
                float bound=length(v)+profile.bones[i%bones].radius;
                if(!(bound<6))throw std::runtime_error("Invalid soldier hit pose position");
                profile.boundRadius=std::max(profile.boundRadius,bound);
                return v;
            };
            profile.frames.push_back({point(),point()});
        }
    }
    if(in.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Unexpected trailing hit pose data");
    return profiles;
}
float SoldierHitProfile::trackedStance(float eyeDelta)const{
    if(stances==1)return 0;
    float height=cameraY[0]+eyeDelta;
    unsigned from=height>=cameraY[1]?0:1;
    return float(from)+std::clamp((cameraY[from]-height)/(cameraY[from]-cameraY[from+1]),0.f,1.f);
}
MaterialContact SoldierHitProfile::trace(Vec3f from,Vec3f to,Vec3f feet,float yaw,float idleSeconds,
                                      float walkDistance,float walkSpeed,float stance,const SoldierProneTransition& transition)const{
    // Convex blends stay within the maximum distance measured from the source poses.
    Vec3f delta=to-from,relative=from-feet;
    float length2=dot(delta,delta);
    float t=length2>0?std::clamp(-dot(relative,delta)/length2,0.f,1.f):0;
    Vec3f closest=relative+delta*t;
    if(dot(closest,closest)>boundRadius*boundRadius)return {};
    auto inverse=rotationY(-yaw);
    Vec3f start=transformDirection(inverse,relative);
    Vec3f ray=transformDirection(inverse,delta);
    float distance=length(ray);
    if(distance>0)ray=ray*(1.f/distance);
    stance=std::clamp(stance,0.f,float(stances-1));
    unsigned base=unsigned(stance);
    auto next=std::min(base+1,stances-1);
    struct MovingPose {SoldierAnimationFrame idle,frame;float blend;};
    auto moving=[&](unsigned group){
        float speed=sampleSpeeds[group];
        auto idle=soldierCycleFrame(idleSeconds,loopLength,cycles[group*2]);
        auto frame=soldierCycleFrame(walkDistance,loopLength,cycles[group*2+1]);
        frame.first+=loopLength;frame.second+=loopLength;
        return MovingPose{idle,frame,std::clamp(walkSpeed/speed,0.f,1.f)};
    };
    const auto firstMotion=moving(base),secondMotion=stance>base?moving(next):firstMotion;
    const auto& clip=proneClips[unsigned(transition.direction)];
    const auto blendTransition=transition.active && clip.frames>0;
    auto special=blendTransition?soldierOneShotFrame(transition.frame,clip.frames):SoldierAnimationFrame{};
    special.first+=clip.offset;special.second+=clip.offset;
    MaterialContact best;
    for(size_t i=0;i<bones.size();++i){
        auto pose=[&](unsigned group,SoldierAnimationFrame f){
            const auto offset=group*2*loopLength;
            const auto& a=frames[(offset+f.first)*bones.size()+i];const auto& b=frames[(offset+f.second)*bones.size()+i];
            return Segment{mix(a.start,b.start,f.weight),mix(a.end,b.end,f.weight)};
        };
        auto sample=[&](unsigned group,MovingPose motion){
            auto a=pose(group,motion.idle),b=pose(group,motion.frame);
            return Segment{mix(a.start,b.start,motion.blend),mix(a.end,b.end,motion.blend)};
        };
        auto region=sample(base,firstMotion);
        if(stance>base){
            auto upper=sample(next,secondMotion);
            region={mix(region.start,upper.start,stance-base),mix(region.end,upper.end,stance-base)};
        }
        if(blendTransition){
            auto change=pose(stances,special);
            region={mix(region.start,change.start,transition.weight),mix(region.end,change.end,transition.weight)};
        }
        auto fraction=capsuleEntry(start,ray,distance,region.start,region.end,bones[i].radius);
        if(fraction<best.fraction)best={fraction,bones[i].material};
    }
    return best;
}
void SoldierDamageMaterials::load(const std::string& filename){
    std::ifstream in(filename);
    if(!in)throw std::runtime_error("Missing original material settings: "+filename);
    decltype(pairs) result;
    decltype(sounds) contact;
    decltype(footsteps) steps;
    std::pair<int,int> cell{-1,-1};
    for(std::string line;std::getline(in,line);){
        std::istringstream words(line);
        std::string command;words>>command;
        if(command=="MaterialManager.createCell"){
            if(!(words>>cell.first>>cell.second))throw std::runtime_error("Malformed material pair");
        }else if(command=="MaterialManager.setSoundTemplate"){
            int slot;std::string name;
            if(!(words>>slot>>name) || cell.first<0)throw std::runtime_error("Invalid material sound template");
            if(slot==0)contact[cell]=name;
            if(cell.first==5500 && slot>=0 && slot<4)steps[cell.second][slot]=name;
        }else if(command=="MaterialManager.damageMod"){
            float value;
            if(cell.first<0 || !(words>>value) || !(value>=0) || !std::isfinite(value))throw std::runtime_error("Invalid material damage modifier");
            result[cell]=value;
        }
    }
    if(result.empty())throw std::runtime_error("No damage modifiers in "+filename);
    pairs=std::move(result);
    sounds=std::move(contact);
    for(auto& [id,roles]:steps)for(unsigned i=1;i<roles.size();++i)
        if(roles[i].empty())roles[i]=roles[0];
    footsteps=std::move(steps);
}
float SoldierDamageMaterials::multiplier(int projectile,int body)const{
    auto it=pairs.find({projectile,body});
    return it!=pairs.end()?it->second:1.f;
}
