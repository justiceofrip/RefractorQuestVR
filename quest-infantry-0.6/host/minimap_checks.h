// Exercise the same HUD update and geometry used by the headset. Recover the
// world coordinate underneath an icon from the minimap's emitted texture UVs.
static void checkMapInfantry(Bf2World& world, bool deployed, float yaw, bool rotating) {
    const auto& actors=world.encounter().enemies();
    const auto friendly=std::find_if(actors.begin(),actors.end(),[](const auto& bot){return bot.team==2 && bot.health>0;});
    require(friendly!=actors.end(),"A live teammate is needed for the map test");
    const auto eye=world.toRender({friendly->feet.x+5,0,friendly->feet.z-5});
    auto& hud=world.originalHud();
    GeneralOptions options;
    options.values[2]=.4;
    options.values[3]=rotating?1:0;
    hud.options(options);
    for(int i=0;i<50;++i)world.updateHud(.05f,eye,yaw);
    const auto& pieces=hud.pieces();
    const auto terrain=std::find_if(pieces.begin(),pieces.end(),[](const auto* p){
        return p->mapMaskTransform[2]>0 && p->texture.starts_with("Levels/");
    });
    require(terrain!=pieces.end(),"Infantry test has no combat minimap");
    const auto& verts=(*terrain)->geometry.vertices;
    const auto& center=verts.front();
    const auto& right=*std::max_element(verts.begin(),verts.end(),[](const auto& a,const auto& b){return a.position.x<b.position.x;});
    const auto& top=*std::max_element(verts.begin(),verts.end(),[](const auto& a,const auto& b){return a.position.y<b.position.y;});
    const float size=hud.manager().mapWorldSize();
    int cones=0,lines=0,local=0;
    for(auto it=pieces.begin();it!=pieces.end();++it){
        const auto& piece=**it;
        const bool cone=piece.texture.ends_with("/mini_LocalArrow2.tga");
        if(!cone && !piece.texture.ends_with("/mini_Soldier.dds"))continue;
        require(piece.mapMaskTransform==(*terrain)->mapMaskTransform && std::abs(piece.tint.a-.6f)<.001f,
                "Infantry icons must obey the combat map mask and icon opacity");
        const auto& v=piece.geometry.vertices;
        const float midX=(v[0].position.x+v[3].position.x)*.5f;
        const float midY=(v[0].position.y+v[3].position.y)*.5f;
        const float nx=(midX-center.position.x)/(right.position.x-center.position.x);
        const float ny=(midY-center.position.y)/(top.position.y-center.position.y);
        const float wx=size*(center.uv[0]+nx*(right.uv[0]-center.uv[0])+ny*(top.uv[0]-center.uv[0])-.5f);
        const float wz=size*(.5f-center.uv[1]-nx*(right.uv[1]-center.uv[1])-ny*(top.uv[1]-center.uv[1]));
        if(cone){
            ++cones;
            const float dx=(v[0].position.x+v[1].position.x)*.5f-midX;
            const float dy=(v[0].position.y+v[1].position.y)*.5f-midY;
            const auto& mask=piece.mapMaskTransform;
            const float expected=rotating?0:yaw*3.14159265f/180.f;
            const float angle=std::atan2(dx*mask[2],-dy*mask[3]);
            require(std::cos(angle-expected)>.9995f,"Local field of view points in the wrong direction");
            require(it+1!=pieces.end() && (*(it+1))->texture.ends_with("/mini_Soldier.dds"),
                    "Local soldier must draw over the viewing cone");
        }
        if(std::hypot(wx-friendly->feet.x-5,wz-friendly->feet.z+5)<.05f){
            if(!cone)++local;
            continue;
        }
        require(!cone && std::any_of(actors.begin(),actors.end(),[&](const auto& actor){
            return actor.health>0 && actor.team==2 && std::hypot(actor.feet.x-wx,actor.feet.z-wz)<.05f;
        }),"Combat map displayed an enemy, dead actor or stale ally position");
        if(std::hypot(friendly->feet.x-wx,friendly->feet.z-wz)<.05f)++lines;
    }
    require(cones==int(deployed) && local==int(deployed) && lines>0,"Missing friendly or incorrect local map presence");
    hud.options(GeneralOptions{});
}

static void checkMinimapHeading(Bf2World& world) {
    auto& hud=world.originalHud();
    const auto& assets=hud.manager().mapAssets();
    auto marked=std::find_if(assets.begin(),assets.end(),[](const auto& a){return a.size==16;});
    require(marked!=assets.end(),"Expected a vehicle on the SP16 map");
    const auto eye=world.toRender({marked->worldX-16,0,marked->worldZ+12});
    const float size=hud.manager().mapWorldSize();
    const float expectedU=.5f+marked->worldX/size,expectedV=.5f-marked->worldZ/size;
    auto sample=[&](float yaw,float northU,float northV,float mapOpacity=.8f,float iconOpacity=1.f){
        for(int i=0;i<50;++i)world.updateHud(.05f,eye,yaw);
        const auto& pieces=hud.pieces();
        auto mapIt=std::find_if(pieces.begin(),pieces.end(),[](const auto* p){
            return p->mapMaskTransform[2]>0 && p->texture.starts_with("Levels/");
        });
        require(mapIt!=pieces.end(),"Combat map missing its native mask");
        const auto& terrain=**mapIt;
        require(std::abs(terrain.tint.a-mapOpacity)<.001f,"Minimap terrain ignored the PC transparency setting");
        const auto& verts=terrain.geometry.vertices;
        const auto& center=verts.front();
        const auto& right=*std::max_element(verts.begin(),verts.end(),[](const auto& a,const auto& b){return a.position.x<b.position.x;});
        const auto& top=*std::max_element(verts.begin(),verts.end(),[](const auto& a,const auto& b){return a.position.y<b.position.y;});
        const float topU=top.uv[0]-center.uv[0],topV=top.uv[1]-center.uv[1];
        const float span=std::hypot(topU,topV);
        require(span>0 && std::abs(topU/span-northU)<.012f && std::abs(topV/span-northV)<.012f,
                "Minimap terrain faces a different cardinal direction from the player setting");
        const auto& mask=terrain.mapMaskTransform;
        require(mapIt+1!=pieces.end() && (*(mapIt+1))->texture=="#combatarea",
                "The combat-area hatch must draw between the terrain and the markers");
        const auto& overlay=**(mapIt+1);
        require(overlay.mapMaskTransform==mask && overlay.geometry.vertices.size()==4 &&
                overlay.geometry.indices.size()==6 && std::abs(overlay.tint.a-.8f*terrain.tint.a)<.0001f,
                "Combat-area geometry, opacity or clipping changed");
        for(const auto& corner:overlay.geometry.vertices){
            const float dx=(corner.position.x-center.position.x)/(right.position.x-center.position.x);
            const float dy=(corner.position.y-center.position.y)/(top.position.y-center.position.y);
            const float worldU=center.uv[0]+dx*(right.uv[0]-center.uv[0])+dy*topU;
            const float worldV=center.uv[1]+dx*(right.uv[1]-center.uv[1])+dy*topV;
            std::printf("HUD HATCH %.9f %.9f %.9f %.9f\n",worldU,worldV,corner.uv[0],corner.uv[1]);
        }
        require(std::abs((center.position.x-mask[0])*mask[2]-.5f)<.0001f &&
                std::abs((center.position.y-mask[1])*mask[3]-.5f)<.0001f &&
                std::abs((right.position.x-mask[0])*mask[2]-1)<.0001f &&
                std::abs((top.position.y-mask[1])*mask[3])<.0001f,"Minimap mask and background drifted apart");
        bool aligned=false;
        for(const auto* piece:pieces){
            if(piece->node!=terrain.node)continue;
            require(piece->mapMaskTransform==mask,"Minimap icon or caption lost the terrain mask");
            if(piece->texture!=marked->texture || piece->geometry.vertices.size()!=4)continue;
            require(std::abs(piece->tint.a-iconOpacity)<.001f,"Vehicle marker ignored the PC icon transparency setting");
            const auto& a=piece->geometry.vertices.front().position;
            const auto& b=piece->geometry.vertices.back().position;
            const float x=((a.x+b.x)*.5f-center.position.x)/(right.position.x-center.position.x);
            const float y=((a.y+b.y)*.5f-center.position.y)/(top.position.y-center.position.y);
            const float u=center.uv[0]+x*(right.uv[0]-center.uv[0])+y*topU;
            const float v=center.uv[1]+x*(right.uv[1]-center.uv[1])+y*topV;
            aligned|=std::abs(u-expectedU)<.00002f && std::abs(v-expectedV)<.00002f;
        }
        require(aligned,"Vehicle icon moved away from its source coordinates when the minimap rotated");
        return span*2;
    };
    require(hud.manager().map().zoomIndex()==1,"Wrong initial minimap zoom");
    for(int index:{1,2,0}){
        require(hud.manager().map().zoomIndex()==index,"Native zoom control failed to cycle its three levels");
        std::printf("HUD MINIMAP %d %.9f\n",index,sample(0,0,-1));
        require(hud.pressMapKey("IDKey_N"),"Native keyboard zoom action is unavailable");
    }
    sample(90,1,0);
    sample(180,0,1);
    sample(-90,-1,0);
    sample(45,.70710678f,-.70710678f);
    GeneralOptions fixed;fixed.values[1]=.65;fixed.values[2]=.4;fixed.values[3]=0;hud.options(fixed);
    sample(90,0,-1,.35f,.6f);
    hud.options(GeneralOptions{});
    require(!hud.pressMapKey("IDKey_A"),"A movement binding toggled the map");
    require(hud.pressMapKey("IDKey_M"),"Native keyboard map action is unavailable");
    for(int i=0;i<50;++i)world.updateHud(.05f,eye,90);
    require(hud.manager().bigMap() && hud.manager().map().fullSize(),"Native map key did not open the full-size map");
    const auto& fullPieces=hud.pieces();
    require(std::any_of(fullPieces.begin(),fullPieces.end(),[](const auto* p){
        return p->texture.starts_with("Levels/") && p->mapMaskTransform[2]==0;
    }),"Full-size map did not draw its square terrain");
    require(hud.pressMapKey("IDKey_M") && !hud.manager().bigMap(),"Map failed to close on the second key press");
    hud.showDeployment(false);
    require(!hud.pressMapKey("IDKey_N"),"Combat zoom key changed the deployment map");
    for(const auto* piece:hud.pieces())require(piece->mapMaskTransform[2]==0,"Combat mask clipped the square deployment map");
    hud.hideDeployment();
}
