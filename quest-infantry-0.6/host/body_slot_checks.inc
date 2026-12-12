#include "vr_pose_xr.h"

namespace body_slot_checks {
using namespace CleanVR;

static void check(bool pass,const char* message){
    if(!pass)throw std::runtime_error(message);
}

// Reference in BF2's left-handed torso frame, as used by r194 UpdateBodySlots.
static int nativeHover(Vec hand,const std::array<Vec,7>& points,const Equipment& items,float radius){
    float nearest=1;
    int hover=-1;
    for(int i=0;i<7;++i){
        if(!items.inSlot(i))continue;
        const Vec d=Sub(hand,points[i]);
        float distance=Length(d)/radius;
        if(i<2){
            if(hand.y<points[i].y-.23f||(i==0?hand.x>points[i].x+.19f:hand.x<points[i].x-.19f))continue;
            distance=Length({d.x/.27f,d.y/.34f,d.z/.34f});
        }else if(i==6){
            if(hand.z>points[i].z+.13f)continue;
            distance=Length({d.x/.20f,d.y/.28f,d.z/.23f});
        }
        if(distance<nearest){nearest=distance;hover=i;}
    }
    return hover;
}

static obf2::Vec3f xrPoint(Vec p){return {p.x,p.y,-p.z};}

static void run(const char* directory,const char* level){
    const auto* map=preparedLevel(level);
    check(map,"Unknown body-slot test map");
    std::ifstream scene(std::filesystem::path(directory)/(std::string(map->stem)+".bfq"),std::ios::binary);
    WorldPoint origin{};
    scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    check(bool(scene),"Missing body-slot scene");
    Bf2World world;
    world.load(directory,origin,{},*map);
    auto& items=world.equipment();
    size_t poses=0,contacts=0,priorMisses=0;
    float priorMaxDrift=0;
    const Vec probes[]={{},{.03f,-.02f,.01f},{-.185f,0,0},{.195f,0,0},{0,-.235f,0},{0,-.215f,0},
                        {0,.27f,0},{0,0,.125f},{0,0,.135f},{0,0,-.205f},{.11f,.09f,-.035f}};
    for(unsigned kit=0;kit<items.kits().size();++kit){
        check(items.selectKit(kit),"Cannot select native body-slot test kit");
        for(bool chest:{false,true}){
            const float waist=chest?.72f:.48f, radius=chest?.15f:.21f;
            VrSlotLayout layout;
            for(int i=0;i<8;++i){
                layout.placements[i].offset[0]+=.011f*i;
                layout.placements[i].rotation[0]=4.f*i;
                layout.placements[i].rotation[2]=-2.f*i;
            }
            std::array<Vec,7> points;
            for(int i=0;i<7;++i){
                const auto& custom=layout.placements[i==3&&chest?7:i];
                points[i]=Add(InventoryGameplay::SlotBase(i,waist,chest),{custom.offset[0],custom.offset[1],custom.offset[2]});
            }
            BodySlots slots,prior;
            slots.placement(chest,waist,layout,radius);
            prior.placement(chest,waist,layout,radius);
            Mat calibration=Identity();
            const XrVector3f reference={.31f,1.64f,-.72f};
            const float standing=1.7f;
            SetPosition(calibration,{reference.x,reference.y-standing,-reference.z});
            float torsoYaw=0;
            for(int frame=0;frame<104;++frame){
                const float physical=frame<16?0.f:3.4f*std::sin((frame-16)*.035f);
                const float nav=frame<3?0.f:frame<12?1.5707963f:-2.7f+frame*.042f;
                const Vec head={.41f+.001f*frame,1.78f-.002f*frame,-.85f+.0008f*frame};
                check(slots.track(xrPoint(head),physical,1000+frame*11,1)==(frame!=0),"Body tracking continuity");
                const float error=std::remainder(-physical-torsoYaw,6.2831853f);
                if(std::abs(error)>.4f)torsoYaw=std::remainder(torsoYaw+(error-std::copysign(.4f,error))*(1.f-std::exp(-.011f/.14f)),6.2831853f);
                Mat torso=Yaw(torsoYaw);
                SetPosition(torso,head);
                Mat body=Yaw(-nav);
                SetPosition(body,{20.f+frame*.01f,3.f,-44.f});
                const auto xrBody=openXrPose(body);
                const Vec worldHead=Position(Compose(body,calibration,torso,1));
                prior.update(xrPoint(worldHead),physical+nav,.011f,frame==0);
                for(int i=0;i<7;++i){
                    const auto& custom=layout.placements[i==3&&chest?7:i];
                    auto native=Mul(SlotManipulation::Rotation(custom.rotation),torso);
                    SetPosition(native,Point(points[i],torso));
                    check(Near(slots.nativeAnchor(i),native,.00001f,.00001f),"Body slot differs in tracking space");
                    const auto expected=Compose(body,calibration,Mul(RotateBetween({0,0,1},InventoryGameplay::BarrelDirection(i,chest)),native),1);
                    const auto actual=standingWorldPose(openXrPose(VrSlotLayout::gear(i,chest,slots.nativeAnchor(i))),xrBody,reference,standing);
                    check(Near(bf2Pose(actual),expected,.00005f,.00001f),"Body slot differs after stick turn");
                    ++poses;
                    const auto oldAnchor=prior.anchor(i);
                    priorMaxDrift=std::max(priorMaxDrift,obf2::length(oldAnchor-xrPoint(Position(expected))));
                    for(Vec probe:probes){
                        const auto hand=Point(Add(points[i],probe),torso);
                        const int target=nativeHover(Add(points[i],probe),points,items,radius);
                        check(slots.hover(xrPoint(hand),items)==target,"Body slot hover differs from original");
                        priorMisses+=prior.hover(xrPoint(Point(hand,Mul(Inverse(calibration),body))),items)!=target;
                        ++contacts;
                    }
                }
            }
            check(slots.track({},.2f,2283,1),"150 ms tracking interval should remain valid");
            check(!slots.track({},.4f,2434,1),"151 ms tracking interval should reset");
            check(slots.track({},.4f,2434,1),"Repeated valid sample should retain tracking");
            check(!slots.track({},.4f,2433,1),"Backwards timestamp should reset");
            check(!slots.track({},.4f,2434,2),"Changed tracking origin should reset");
            slots.invalidate();
            check(!slots.available()&&slots.hover({},items)==-1,"Lost tracking should clear hover");
            check(!slots.track({},0,2435,2)&&slots.available(),"Reacquired tracking should suppress first grab");
        }
    }
    check(priorMisses>0&&priorMaxDrift>.1f,"Test must expose prior world-space drift");
    std::cout<<"BODY SLOTS PASS "<<map->folder<<" kits="<<items.kits().size()<<" gearPoses="<<poses<<" hoverSamples="<<contacts
             <<" priorWrongHover="<<priorMisses<<" priorMaxDriftMetres="<<priorMaxDrift<<"\n";
}
}
