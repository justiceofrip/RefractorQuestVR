namespace FactionChecks {
using Pixels=std::vector<unsigned char>;
static XrMatrix4x4f viewAt(obf2::Vec3f eye,float yaw){
 XrQuaternionf heading{0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)};
 XrVector3f origin{eye.x,eye.y,eye.z},unit{1,1,1};XrMatrix4x4f camera,view,proj,vp;
 XrMatrix4x4f_CreateTranslationRotationScale(&camera,&origin,&heading,&unit);XrMatrix4x4f_InvertRigidBody(&view,&camera);
 XrMatrix4x4f_CreateProjectionFov(&proj,GRAPHICS_OPENGL_ES,{-.52f,.52f,.52f,-.52f},.05f,30.f);
 XrMatrix4x4f_Multiply(&vp,&proj,&view);return vp;
}
static Pixels image(auto draw){
 glViewport(0,0,400,400);glClearColor(.21f,.12f,.28f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);draw();
 Pixels px(400*400*4);glReadPixels(0,0,400,400,GL_RGBA,GL_UNSIGNED_BYTE,px.data());
 if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Faction GLES readback failed");
 return px;
}
static unsigned difference(const Pixels& a,const Pixels& b){unsigned n=0;for(size_t i=0;i<a.size();i+=4)if(std::max({abs(int(a[i])-b[i]),abs(int(a[i+1])-b[i+1]),abs(int(a[i+2])-b[i+2])})>4)++n;return n;}
static void exercise(const char* root,const char* level,SoldierVisual& enemy,Scene& flags){
 const auto& chosen=*preparedLevel(level);
 std::ifstream compiled(std::string(root)+"/"+chosen.stem+".bfq",std::ios::binary);
 compiled.seekg(24);WorldPoint origin;compiled.read(reinterpret_cast<char*>(&origin),sizeof(origin));
 if(!compiled)throw std::runtime_error("Missing map origin");
 Bf2World world;world.load(root,origin,{},chosen);world.beginRound();
 const auto& points=world.round().flags();auto base=std::find_if(points.begin(),points.end(),[](const auto& cp){return cp.owner()==2;});
 std::string reason;if(!world.deploy({2,5,base->definition().id},reason))throw std::runtime_error(reason);
 const auto& roster=world.encounter().enemies();
 const auto actor=std::find_if(roster.begin(),roster.end(),[](const auto& a){return a.team==1 && a.health>0;});
 if(actor==roster.end())throw std::runtime_error("Missing live member of the opposing faction");
 auto rp=world.toRender(actor->feet);
 const auto vp=viewAt({rp.x,rp.y+.95f,rp.z+3.3f},0);
 SoldierLightmap light;light.load(world);
 auto pose=[&](std::string_view army){
     enemy.load(root,1,army);enemy.setLighting(world,light);enemy.animate(0,world.encounter());
     return image([&]{enemy.draw(vp,world);});
 };
 const auto army=world.armyName(1);
 const auto original=pose(army);const auto changed=pose(army=="ch"?"mec":"ch");const auto restored=pose(army);
 const auto empty=image([]{});
 const auto visible=difference(original,empty),different=difference(original,changed);
 if(visible<300 || different<100 || original!=restored)throw std::runtime_error("Soldier visual was missing, or stale after faction switch");
 auto point=std::find_if(points.begin(),points.end(),[](const auto& cp){return cp.owner()==1;});auto r=world.toRender(point->definition().position);
 // The stock flag sheet extends along Z. View it side-on from the authored team 1 pole.
 const auto flagVP=viewAt({r.x+4.f,r.y+.55f+point->progress()*5.f,r.z+.75f},1.57079632679f);
 const auto actual=image([&]{flags.drawFlags(flagVP,world);});
 auto flag=[&](unsigned id){return image([&]{
    XrPosef p{{0,0,0,1},{r.x,r.y,r.z}};flags.draw(flagVP,&p,nullptr,true,false,13,true);
    p.position.y+=.55f+point->progress()*5.f;flags.draw(flagVP,&p,nullptr,true,false,id,true);
 });};
 const auto known=flag(army=="ch"?14:10),other=flag(army=="ch"?10:14);
 const auto wrong=difference(actual,other),match=difference(actual,known);
 std::cout<<"FACTION GLES "<<level<<" original "<<army<<" actorPixels "<<visible<<" armyChangePixels "<<different<<" flagDifference "<<wrong<<" originalFlagError "<<match<<"\n";
 if(match || wrong<10)throw std::runtime_error("In-world cloth disagrees with original flag selection");
 light.destroy();
}

static void checkMapChanges(const char* data){
 Scene flags;
 flags.load(std::string(data)+"/karkand-flags.bfq");
 SoldierVisual enemies;
 for(const char* level:{"Daqing_oilfields","Strike_at_Karkand","Daqing_oilfields"})
  exercise(data,level,enemies,flags);
 enemies.destroy();
 flags.destroy();
}
}
