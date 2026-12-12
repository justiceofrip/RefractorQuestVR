static void checkJetExteriors(const char* path,WeaponVisual& effects){
 std::ifstream in(path);std::string dir,name;
 std::getline(in,dir);
 Scene scene;scene.load(dir+"/operation_clean_sweep.bfq");
 unsigned revision=0;
 auto pixels=[](){
   std::vector<unsigned char> data(256*256*4);
   glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
   if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Jet exterior GL readback failed");
   return data;
 };
 while(in>>name){
   RoundAsset craft{0,0,0,name};
   XrMatrix4x4f view,proj,vp;XrPosef eye{{0,0,0,1},{}};XrVector3f right,up;
   in>>craft.position.x>>craft.position.y>>craft.position.z>>craft.rotation.x>>craft.rotation.y>>craft.rotation.z;
   for(float& v:view.m)in>>v;
   in>>eye.position.x>>eye.position.y>>eye.position.z>>right.x>>right.y>>right.z>>up.x>>up.y>>up.z;
   XrMatrix4x4f frame;XrMatrix4x4f_InvertRigidBody(&frame,&view);
   XrMatrix4x4f_GetRotation(&eye.orientation,&frame);
   int partCount=0;in>>partCount;
   JetSurfacePoses moving;
   for(int i=0;i<partCount;++i){
       int part;in>>part;
       for(float& v:moving[{craft.spawner,part}].m)in>>v;
   }
   std::vector<VehicleSpritePose> plumes(2);
   for(auto& plume:plumes){
       in>>plume.serial>>plume.bundle;
       for(float& v:plume.renderTransform.m)in>>v;
   }
   if(!in)throw std::runtime_error("Jet exterior fixture truncated");
   XrMatrix4x4f_CreateProjectionFov(&proj,GRAPHICS_OPENGL_ES,{-.57f,.57f,.57f,-.57f},.05f,scene.environment.viewDistance);
   XrMatrix4x4f_Multiply(&vp,&proj,&view);
   glViewport(0,0,256,256);glEnable(GL_DEPTH_TEST);
   auto background=[&](){glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);scene.drawMap(vp,eye.position,true,&moving);};
   scene.map->syncRoundAssets({},++revision);background();const auto terrain=pixels();
   scene.map->syncRoundAssets({craft},++revision);background();const auto jet=pixels();
   effects.clearCountermeasureSprites();
   effects.updateCountermeasureSprites({},0,3,plumes);
   for(auto& p:plumes)p.ageSeconds=.12f;
   effects.updateCountermeasureSprites({},120000000,3,plumes);
   const unsigned population=effects.drawCountermeasureSprites(vp,eye,scene.environment,3,scene.map.get());
   const auto powered=pixels();unsigned bodyPixels=0,plumePixels=0;
   for(size_t i=0;i<jet.size();i+=4){
       bool aircraft=false,flame=false;
       for(int c=0;c<3;++c){aircraft|=std::abs(int(terrain[i+c])-int(jet[i+c]))>4;flame|=std::abs(int(jet[i+c])-int(powered[i+c]))>4;}
       bodyPixels+=aircraft;plumePixels+=flame;
   }
   if(population<45||bodyPixels<150||plumePixels<25)throw std::runtime_error("Incomplete occupied flight exterior image");
   for(auto&& [suffix,buffer]:{std::pair{"off",&jet},std::pair{"on",&powered}}){
       std::ofstream image(std::string(path)+"-"+name+"-"+suffix+".rgba",std::ios::binary);image.write(reinterpret_cast<const char*>(buffer->data()),buffer->size());
   }
   std::cout<<"JET EXTERIOR "<<name<<" hullPixels="<<bodyPixels<<" boostPixels="<<plumePixels<<" activeSprites="<<population<<"\n";
 }
}
