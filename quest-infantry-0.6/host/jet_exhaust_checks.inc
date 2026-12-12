static void checkJetExhaust(const char* fixture,WeaponVisual& effects){
 std::ifstream input(fixture);
 if(!input)throw std::runtime_error("Cannot open native jet attachment frames");
 std::string directory;
 std::getline(input,directory);
 WeaponVisual reference;reference.initialize(directory);
 constexpr int side=256;
 glViewport(0,0,side,side);
 XrMatrix4x4f projection;
 XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,{-.49f,.49f,.49f,-.49f},.1f,200.f);
 auto image=[&](WeaponVisual& fx,float offset,unsigned& sprites){
    XrPosef eye{{0,0,0,1},{offset,0,0}};
    XrMatrix4x4f view,vp;XrMatrix4x4f_CreateTranslation(&view,-offset,0,0);XrMatrix4x4f_Multiply(&vp,&projection,&view);
    glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    sprites=fx.drawCountermeasureSprites(vp,eye,{},1);
    std::vector<unsigned char> pixels(side*side*4);
    glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    if(glGetError()!=GL_NO_ERROR)throw std::runtime_error("Jet plume GLES readback failed");
    return pixels;
 };
 std::string aircraft,previous;int step=0,num=0,visible=0,empty=0;
 unsigned minPixels=~0u,maxPixels=0;
 double largestError=0;
 while(input>>aircraft>>step>>num){
    if(aircraft!=previous){effects.clearCountermeasureSprites();reference.clearCountermeasureSprites();previous=aircraft;}
    std::vector<VehicleSpritePose> live,stock;
    for(int jet=0;jet<num;++jet){
        VehicleSpritePose a,b;
        input>>a.serial>>a.bundle>>a.ageSeconds;b=a;
        for(float& v:a.renderTransform.m)input>>v;
        for(float& v:b.renderTransform.m)input>>v;
        if(!input)throw std::runtime_error("Malformed jet exhaust pose");
        live.push_back(a);stock.push_back(b);
    }
    const auto clock=std::llround(step*1e9/30.);
    effects.updateCountermeasureSprites({},clock,1,live);
    reference.updateCountermeasureSprites({},clock,1,stock);
    if(step%10)continue;
    std::vector<unsigned char> left;
    for(float offset:{-.032f,.032f}){
        unsigned sprites,refSprites,pixels=0;
        const auto got=image(effects,offset,sprites);
        const auto expected=image(reference,offset,refSprites);
        if(sprites!=refSprites)throw std::runtime_error("Different original and actual plume populations");
        unsigned sum=0;
        for(size_t i=0;i<got.size();i+=4){
           if(got[i]||got[i+1]||got[i+2])++pixels;
           for(int c=0;c<3;++c)sum+=std::abs(int(got[i+c])-int(expected[i+c]));
        }
        const auto error=sum/double(side*side*3);largestError=std::max(largestError,error);
        if(error>.2)throw std::runtime_error("Original and actual jet plume image differ");
        if(!num){++empty;if(pixels||sprites)throw std::runtime_error("Released boost still drawn");}
        else if(live.front().ageSeconds>.06f){
            if(sprites<46||sprites>52||pixels<20)throw std::runtime_error("Missing original dual afterburner plume");
            if(!left.empty() && left==got)throw std::runtime_error("Identical exhaust image at different eyes");
            ++visible;minPixels=std::min(minPixels,pixels);maxPixels=std::max(maxPixels,pixels);
        }
        left=got;
    }
 }
 reference.destroy();
 if(visible<50 || empty<35)throw std::runtime_error("Insufficient boost/engine-off views");
 std::cout<<"JET EXHAUST GLES PASS stereo visible eye samples "<<visible<<", inactive "<<empty<<", pixels "<<minPixels<<".."<<maxPixels<<", peak original RGB error "<<largestError<<" / 255\n";
}
