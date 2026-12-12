#include "firing_camera.h"

static void checkFiringCamera(Scene& map,Bf2World& world,const XrPosef& head,const std::string& output){
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    auto magnitude=[](CleanVR::FiringShake::Kick k){return std::hypot(k.pitch,k.yaw);};
    auto& equipment=world.equipment();
    require(equipment.equip(2),"Missing primary for firing-camera replay");
    const auto item=reinterpret_cast<std::uintptr_t>(&world.weapon());
    const WorldPoint muzzle{head.position.x,head.position.y,head.position.z},up{0,1,0};
    world.advanceWeapon(.02f,false,false,muzzle,muzzle,up);
    const int ammo=world.weapon().ammo;
    auto shot=world.advanceWeapon(.02f,true,false,muzzle,muzzle,up);
    require(shot.gunProjectileCreated&&world.weapon().ammo==ammo-1,"No confirmed Karkand projectile");
    HandheldFiringCamera camera;
    require(!magnitude(camera.sample(item,1,1000,shot.gunProjectileCreated,100)),"Firing camera starts before native attack");
    const auto quarter=camera.sample(item,1,1025,false,25),full=camera.sample(item,1,1025,false,100);
    // Independently evaluate the archived 25 ms handheld response.
    const float envelope=.01745329252f*std::pow(1.f-.025f/.18f,3.f);
    require(std::abs(full.pitch-envelope*.9f*std::sin(.025f*6.283185307f*11.f))<1e-7f&&
            std::abs(full.yaw-envelope*.45f*std::sin(.025f*6.283185307f*13.f))<1e-7f,"Native handheld response changed");
    require(quarter.pitch==full.pitch*.25f&&quarter.yaw==full.yaw*.25f,"Firing strength slider is nonlinear");
    const auto settled=camera.sample(item,1,1150,false,100);
    require(magnitude(settled)>0&&!magnitude(camera.sample(item,1,1181,false,100)),"Handheld shake duration");

    constexpr int size=256;
    auto capture=[&](const FiringEyeView& view){
        glViewport(0,0,size,size);glClearColor(map.environment.color[0],map.environment.color[1],map.environment.color[2],1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);map.drawMap(view.scene,view.eye.position);
        std::vector<unsigned char> pixels(size*size*4);
        glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        require(glGetError()==GL_NO_ERROR,"Firing camera scene readback failed");
        return pixels;
    };
    std::ofstream replay(output+".firing-camera.bin",std::ios::binary);
    replay.exceptions(std::ios::failbit|std::ios::badbit);
    unsigned changed[2]{};CleanVR::Mat moved[2];
    for(int e=0;e<2;++e){
        auto nativeHead=bf2Pose(head),nativeEye=nativeHead;
        CleanVR::SetPosition(nativeEye,CleanVR::Point({e?.032f:-.032f,0,0},nativeHead));
        const auto eye=openXrPose(nativeEye),original=eye;
        XrMatrix4x4f projection;
        XrFovf fov{e?-.79f:-.85f,e?.85f:.79f,.76f,-.83f};
        XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,map.environment.viewDistance);
        // Exchange only OpenXR samples and resulting native eye matrices with
        // the independently built 32-bit PC renderer. It computes its own kick.
        HandheldFiringCamera timeline;
        const auto write=[&](const auto& value){replay.write(reinterpret_cast<const char*>(&value),sizeof(value));};
        for(unsigned ms=0;ms<=500;ms+=5){
            const unsigned fired=ms==0||ms==90||ms==180||ms==185||ms==280;
            const float strength=ms<140?25.f:100.f;
            const auto kick=timeline.sample(item,7,1000+ms,fired!=0,strength);
            const auto actual=bf2Pose(firingEyeView(eye,head,projection,kick).eye);
            const unsigned index=e,tick=1000+ms;
            write(index);write(tick);write(fired);write(strength);write(head);write(eye);write(fov);write(actual);
        }
        const auto baseline=firingEyeView(eye,head,projection,{});
        const auto shaken=firingEyeView(eye,head,projection,full);
        moved[e]=bf2Pose(shaken.eye);
        require(!std::memcmp(&original,&eye,sizeof(eye))&&!std::memcmp(&original,&baseline.eye,sizeof(eye)),"Render mutated tracking or baseline eye");
        require(!std::memcmp(&shaken.hud,&baseline.scene,sizeof(projection))&&
                std::memcmp(&shaken.scene,&baseline.scene,sizeof(projection)),"HUD or world camera projection routing");
        const auto baseImage=capture(baseline),shakenImage=capture(shaken);
        for(size_t i=0;i<baseImage.size();i+=4)if(std::memcmp(baseImage.data()+i,shakenImage.data()+i,3))++changed[e];
        require(changed[e]>size*size/20,"No visible firing motion in Karkand eye");
        require(capture(firingEyeView(eye,head,projection,camera.sample(item,1,1182,false,100)))==baseImage,"Settled scene differs from baseline");
    }
    require(std::abs(CleanVR::Length(CleanVR::Sub(CleanVR::Position(moved[0]),CleanVR::Position(moved[1])))-.064f)<.0001f&&
            CleanVR::Length(CleanVR::Sub(CleanVR::Row(moved[0],2),CleanVR::Row(moved[1],2)))<1e-6f,"Camera shake altered stereo baseline");
    require(world.weapon().ammo==ammo-1,"Eye rendering changed ammunition");
    for(int lost=0;lost<5;++lost){
        camera.sample(item,1,2000,true,100);
        const auto k=camera.sample(lost==0?0:lost==1?item+1:item,lost==2?2:1,lost==3?1990:2025,false,lost==4?0.f:100.f);
        require(!magnitude(k)&&!magnitude(camera.sample(item,1,2040,false,100)),"Menu, weapon change, recenter, clock reset or zero slider retained old kick");
    }
    equipment.stow();world.advanceWeapon(.02f,false,false,muzzle,muzzle,up);
    require(!world.advanceWeapon(.02f,true,false,muzzle,muzzle,up).gunProjectileCreated,"Stowed weapon generated camera input");
    require(equipment.equip(5),"Missing knife for feedback replay");
    world.advanceWeapon(.02f,false,false,muzzle,muzzle,up);
    auto knife=world.advanceWeapon(.02f,true,false,muzzle,muzzle,up);
    require(knife.shot&&!knife.gunProjectileCreated,"Knife use generated firearm camera input");
    replay.close();
    std::cout<<"FIRING CAMERA PASS Karkand projectile, 25/100 strength, 180 ms decay, two eyes changedPixels="
             <<changed[0]<<"/"<<changed[1]<<", HUD, stereo spacing, muted and stale contexts\n";
}
