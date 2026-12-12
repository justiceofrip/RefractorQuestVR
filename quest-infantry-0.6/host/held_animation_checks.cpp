// Compare the actual prepared first-person poses to fractional native BAF samples.
#include "held_visual.h"
#include "obf2/mesh/skinning.h"
#include <iostream>
#include <set>

template <typename T> T read(std::istream& in){
    T value{};
    if(!in.read(reinterpret_cast<char*>(&value),sizeof(value)))throw std::runtime_error("Truncated pose fixture");
    return value;
}
static std::string text(std::istream& in){
    auto n=read<std::uint32_t>(in);
    if(n>512)throw std::runtime_error("Invalid clip path");
    std::string out(n,'\0');
    if(!in.read(out.data(),n))throw std::runtime_error("Truncated clip path");
    return out;
}
static CleanVR::Mat nativeMatrix(const obf2::mesh::Mat4& source){
    CleanVR::Mat result;std::memcpy(result.m,source.m,sizeof(result));return result;
}
static double rowError(const CleanVR::Mat& actual,const CleanVR::Mat& expected,unsigned row){
    double squared=0;
    for(unsigned col=0;col<3;col++){auto diff=actual.m[row][col]-expected.m[row][col];squared+=diff*diff;}
    return std::sqrt(squared);
}
int main(int argc,char** argv)try{
    using namespace obf2;
    if(argc!=3)throw std::runtime_error("Usage: held_animation_checks Objects_server.zip fixtures.bin");
    FileSystem files;std::string err;
    if(!files.mountArchive(argv[1],"Objects",&err))throw std::runtime_error(err);
    auto skeleton=mesh::loadSkeleton(files.read("Objects/soldiers/Common/Animations/1p_setup.ske").value()).value();
    std::vector<int> parents;for(const auto& bone:skeleton.bones)parents.push_back(bone.parent);
    std::ifstream input(argv[2],std::ios::binary);
    unsigned clipCount=read<std::uint32_t>(input),samples=0;
    double position=0,axis=0,previousPosition=0,previousAxis=0;
    std::set<std::string> items;
    for(unsigned c=0;c<clipCount;c++){
        const auto item=text(input),path=text(input);
        items.insert(item);
        auto animation=mesh::loadBoneAnimation(files.read(path).value()).value();
        unsigned frames=read<std::uint32_t>(input);
        const bool looping=read<std::uint32_t>(input)!=0;
        if(frames!=animation.frameCount || parents.size()!=70)throw std::runtime_error("Native clip dimensions changed");
        using Pose=std::array<XrMatrix4x4f,70>;
        std::vector<Pose> packed(frames);
        if(!input.read(reinterpret_cast<char*>(packed.data()),frames*sizeof(Pose)))throw std::runtime_error("Truncated prepared poses");
        // All frames of a prepared clip use one fixed, rigid transform into the
        // original camera/palm coordinate basis; recover it from camera bone 0.
        const auto first=mesh::poseSkeleton(skeleton,&animation,0);
        const auto intoPacked=CleanVR::Mul(CleanVR::Inverse(nativeMatrix(first[0])),TrackedHands::native(packed[0][0]));
        for(unsigned frame=0;frame<(looping?frames:frames-1);frame++)for(float weight:{.25f,.5f,.75f}){
            const auto next=(frame+1)%frames;
            Pose actual;
            HeldVisual::sampleBetween(parents,packed[frame].data(),packed[next].data(),weight,actual.data());
            const auto geometry=mesh::poseSkeleton(skeleton,std::vector<mesh::PoseStage>{{&animation,float(frame)+weight,1}});
            samples++;
            for(size_t j=0;j<actual.size();j++){
                const auto wanted=CleanVR::Mul(nativeMatrix(geometry[j]),intoPacked);
                const auto a=TrackedHands::native(packed[frame][j]),b=TrackedHands::native(packed[next][j]);
                // BF2 uses extreme translations on undrawn surplus bundled parts.
                if(!CleanVR::Rigid(wanted)||!CleanVR::Rigid(a)||!CleanVR::Rigid(b)||CleanVR::Length(CleanVR::Position(wanted))>10)continue;
                const auto old=CleanVR::BlendRigidPose(a,b,weight),got=TrackedHands::native(actual[j]);
                for(unsigned row=0;row<3;row++){axis=std::max(axis,rowError(got,wanted,row));previousAxis=std::max(previousAxis,rowError(old,wanted,row));}
                position=std::max(position,rowError(got,wanted,3));previousPosition=std::max(previousPosition,rowError(old,wanted,3));
            }
        }
    }
    if(input.peek()!=EOF || !samples || !items.size())throw std::runtime_error("Incomplete animation comparison");
    std::cout<<items.size()<<" "<<clipCount<<" "<<samples<<" "<<position<<" "<<axis<<" "<<previousPosition<<" "<<previousAxis<<"\n";
    return position<.0001 && axis<.0001 ? 0:2;
}catch(const std::exception& failure){std::cerr<<failure.what()<<"\n";return 1;}
