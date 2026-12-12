static void checkSoldierStances(Bf2World& world,const std::string& data,const std::string& out,bool transitions=false){
    SoldierLightmap map;map.load(world);
    auto& encounter=const_cast<Encounter&>(world.encounter()); // Controlled roster for the render fixture.
    constexpr int size=512;
    XrMatrix4x4f view,model,projection,vp;
    XrVector3f position{0,.80f,3.1f},one{1,1,1};XrQuaternionf rotation{0,0,0,1};
    XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.42f,.42f,.42f,-.42f},.05f,15.f);
    std::vector<unsigned char> pixels(size*size*4);
    for(int team:{1,2}){
        SoldierVisual visual;visual.load(data,team);visual.setLighting(world,map);
        using StereoPixels=std::array<std::vector<unsigned char>,2>;
        auto capturePose=[&](const Enemy& actor,const std::string& label,StereoPixels* saved=nullptr){
            std::array<int,2> heights{};
            encounter.startConquest({actor},{});
            visual.animate(0,encounter);
            double leftCentre=0;
            for(int eye:{0,1}){
                position.x=eye?.032f:-.032f;
                XrMatrix4x4f_CreateTranslationRotationScale(&model,&position,&rotation,&one);
                XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);
                glViewport(0,0,size,size);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                visual.draw(vp,world);
                glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
                if(saved)(*saved)[eye]=pixels;
                int minY=size,maxY=-1,lit=0;double centre=0;
                for(int y=0;y<size;y++)for(int x=0;x<size;x++){
                    const auto* rgb=&pixels[(y*size+x)*4];
                    if(std::max({rgb[0],rgb[1],rgb[2]})<=8)continue;
                    ++lit;centre+=x;minY=std::min(minY,y);maxY=std::max(maxY,y);
                }
                const auto height=maxY-minY+1;
                if(glGetError()!=GL_NO_ERROR || lit<1000 || height<15)
                    throw std::runtime_error("Soldier stance silhouette or GL draw failed: "+std::to_string(team)+"/"+label);
                heights[eye]=height;centre/=lit;
                if(!eye)leftCentre=centre;
                else if(leftCentre-centre<2)throw std::runtime_error("Soldier stereo disparity missing");
                const auto file=out+"-"+(team==2?"us":"mec")+"-"+label+(eye?"-R.rgba":"-L.rgba");
                std::ofstream capture(file,std::ios::binary);
                if(!capture.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()))
                    throw std::runtime_error("Cannot write soldier stance capture");
                std::cout<<"SOLDIER STANCE PASS team="<<team<<" sample="<<label<<" eye="<<eye<<" height="<<height<<" pixels="<<lit<<'\n';
            }
            return heights;
        };
        for(int moving:{0,1}){
            int previousHeight[2]{size,size};
            for(unsigned stance=0;stance<3;++stance){
                Enemy actor;actor.team=team;actor.feet=world.toGame({0,0,0});
                actor.yaw=1.5707963f;actor.age=.5f;actor.strideDistance=.8f;actor.walkBlend=float(moving);
                actor.pose=static_cast<BotSoldierPose>(stance);
                auto heights=capturePose(actor,std::to_string(stance)+"-"+std::to_string(moving));
                for(int eye:{0,1}){
                    if(heights[eye]>=previousHeight[eye]-8)throw std::runtime_error("Soldier stance failed to lower body");
                    previousHeight[eye]=heights[eye];
                }
            }
        }
        if(transitions){
            const auto prefix=team==2?"us":"mec";
            auto profiles=readSoldierHitProfiles(data+"/"+prefix+"-medic.hitposes");
            const auto& profile=profiles.at(std::string(prefix)+"_light_soldier");
            if(profile.proneFrames<2)throw std::runtime_error("Missing native prone transition");
            std::array<std::array<int,2>,5> downHeights{};
            for(bool down:{true,false})for(unsigned step=0;step<5;++step){
                const unsigned frame=(profile.proneFrames-1)*(down?step:4-step)/4;
                Enemy actor;actor.team=team;actor.feet=world.toGame({0,0,0});actor.yaw=1.5707963f;
                actor.age=.5f;actor.pose=down?BotSoldierPose::Lying:BotSoldierPose::Standing;
                auto& change=actor.postureChange;change.active=true;change.frame=float(frame);
                float sinceReverse=float(profile.proneFrames-1-frame)/profile.proneFps;
                change.weight=down || !profile.reverseFade?1.f:std::min(1.f,sinceReverse/profile.reverseFade);
                auto heights=capturePose(actor,std::string(down?"down":"up")+"-"+std::to_string(step));
                if(down)downHeights[step]=heights;
                else if(change.weight==1.f)for(int eye:{0,1})if(std::abs(heights[eye]-downHeights[4-step][eye])>1)
                    throw std::runtime_error("Reverse playback used different geometry");
            }
            for(int eye:{0,1})if(downHeights.front()[eye]-downHeights.back()[eye]<80)
                throw std::runtime_error("Prone clip did not lower the actor");
            for(unsigned motion=1;motion<profile.proneClips.size();++motion){
                const auto& clip=profile.proneClips[motion];
                if(!clip.frames)continue;
                std::array<int,2> firstHeight{};
                for(unsigned step=0;step<5;step++){
                    const auto frame=(clip.frames-1)*step/4;
                    Enemy actor;actor.team=team;actor.feet=world.toGame({0,0,0});actor.yaw=1.5707963f;
                    actor.age=.5f;actor.walkBlend=1;actor.pose=BotSoldierPose::Lying;
                    auto& change=actor.postureChange;change.active=true;change.direction=static_cast<ProneDirection>(motion);
                    change.frame=float(frame);change.blendStance=0;
                    change.weight=clip.fade?std::min(frame/(profile.proneFps*clip.fade),1.f):1.f;
                    auto heights=capturePose(actor,"moving-"+std::to_string(motion)+"-"+std::to_string(step));
                    if(!step)firstHeight=heights;
                    if(step==4)for(int eye:{0,1})if(firstHeight[eye]-heights[eye]<80)
                        throw std::runtime_error("Directional prone clip did not lower the actor");
                }
            }
            // Compare actual objective navigation at equal horizontal speeds.
            // Recenter the presentation only after the simulated motion has run.
            StereoPixels flat;
            for(float rise:{0.f,30.f,-30.f}){
                Enemy actor;actor.team=team;
                encounter.startConquest({actor},{});
                obf2::Vec3f destination{0,rise,40};
                for(unsigned i=0;i<24;++i)encounter.advanceConquest(1.f/32,{0,0,0},1.65f,false,
                    [](auto,auto){return false;},[&](obf2::Vec3f,int){return std::vector<obf2::Vec3f>{destination};},
                    rise==0?3.12f:3.9f,[&](const Enemy&){return std::pair{1,destination};},
                    [](auto,auto){return MaterialContact{0,4};});
                actor=encounter.enemies().front();
                if(std::abs(actor.strideDistance-2.34f)>.00002f || (rise && actor.walkDistance<=2.8f))
                    throw std::runtime_error("Slope navigation fixture did not traverse the expected distances");
                actor.feet=world.toGame({0,0,0});actor.yaw=1.5707963f;
                StereoPixels sample;
                capturePose(actor,rise==0?"flat":(rise>0?"uphill":"downhill"),&sample);
                if(rise==0){flat=std::move(sample);continue;}
                for(unsigned eye=0;eye<2;++eye){
                    unsigned different=0;
                    for(size_t i=0;i<flat[eye].size();i+=4)
                        if(std::abs(int(flat[eye][i])-sample[eye][i])+std::abs(int(flat[eye][i+1])-sample[eye][i+1])+
                           std::abs(int(flat[eye][i+2])-sample[eye][i+2])>12)++different;
                    if(different>50)throw std::runtime_error("Slope changed the soldier silhouette or surface");
                    std::cout<<"SOLDIER SLOPE PASS team="<<team<<" rise="<<rise<<" eye="<<eye
                             <<" differing pixels="<<different<<" stride="<<actor.strideDistance
                             <<" path="<<actor.walkDistance<<'\n';
                }
            }
        }
        visual.destroy();
    }
    map.destroy();
}
