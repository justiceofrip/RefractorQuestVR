// Portable rendering calculation from r194 ManualReload.inl, with state owned by the current item.
struct MagazineGuidePose {
    Mat pose{};float depth=0,side=0;bool enabled=false,guided=false,seated=false;
};
// Only the stock/XPack recessed MP7 grip needs extra controller clearance.
bool RecessedMagazineAssist(){return profilePtr&&!std::strcmp(profilePtr->name,"sasrif_mp7");}
bool AssistedMagazineSeat(const MagazineGuidePose& guide){
    return RecessedMagazineAssist()&&guide.enabled&&guide.guided&&guide.seated&&
        guide.side<.105f&&guide.depth>=-.10f&&guide.depth<.075f;
}
float MagazineGuideClamp(float x){return std::fmax(0.f,std::fmin(1.f,x));}
MagazineGuidePose GuideReloadMagazine(const Mat& raw,const Mat& socket,const Mat& gun,
                                     std::uint64_t now,bool advance,bool grab){
    MagazineGuidePose result{};result.pose=raw;
    result.enabled=guideEnabled;
    if(!result.enabled||!Rigid(raw)||!Rigid(socket)||!Rigid(gun)){
        magazineGuided=magazineGuideSeated=false;magazineGuideBlend=magazineSeatBlend=0;magazineGuideTick=0;return result;
    }
    const auto& profile=*profilePtr;
    const Vec axis=Unit(Direction(magazineGuideAxes[profile.soundIndex],gun));
    const Vec rawCenter=Point(profile.magazineCenter,raw),seat=Point(profile.magazineCenter,socket);
    const Vec delta=Sub(rawCenter,seat);
    result.depth=Dot(delta,axis);
    result.side=Length(Sub(delta,Scale(axis,result.depth)));
    const float up=Dot(Row(raw,1),Row(socket,1)),forward=Dot(Row(raw,2),Row(socket,2));
    // Broad approach orientation is enough; an upside-down or backwards
    // magazine does not jump through the receiver into a guide.
    const bool cylinder=profile.soundIndex==13||profile.cylindricalMagazine;
    const bool entryAngle=forward>.35f&&(up>.15f||(cylinder&&forward>.85f));
    const bool entry=entryAngle&&result.side<.065f&&result.depth>-.015f&&result.depth<.18f;
    const bool recessed=RecessedMagazineAssist();
    const bool seatedAngle=up>.6f&&forward>.4f;
    if(advance){
        const std::uint64_t elapsed=magazineGuideTick&&now>=magazineGuideTick?now-magazineGuideTick:11;
        if(elapsed>120){magazineGuided=magazineGuideSeated=false;magazineGuideBlend=magazineSeatBlend=0;}
        // A tracked insertion reaches its hard stop before the real hand
        // stops moving. Remember that contact; do not eject an already seated
        // visible magazine because the controller pushed through the receiver.
        // Entry still has to come from the mouth of the well. Pulling back out
        // or sideways releases this checkpoint and returns to the raw hand.
        if(magazineGuideSeated&&(result.depth>(recessed?.09f:.065f)||
            (recessed&&(result.side>=.115f||!seatedAngle))))magazineGuideSeated=false;
        if(magazineGuided&&result.depth<=(recessed?.065f:.025f)&&result.depth>=-.10f&&
           result.side<(recessed?.105f:.085f)&&(recessed?seatedAngle:entryAngle))
            magazineGuideSeated=true;
        const float rearLimit=magazineGuideSeated?-.18f:-.055f;
        const bool outside=result.side>.12f||result.depth<rearLimit||result.depth>.23f||
            forward<-.2f||(!cylinder&&up<-.5f);
        if(outside)magazineGuided=false;
        else if(!magazineGuided&&grab&&entry)magazineGuided=true;
        if(!magazineGuided)magazineGuideSeated=false;
        const float dt=static_cast<float>(std::min<std::uint64_t>(elapsed,50));
        magazineGuideBlend=MagazineGuideClamp(magazineGuideBlend+(magazineGuided?dt/70.f:-dt/50.f));
        magazineGuideTick=now;
        const float goal=recessed&&magazineGuideSeated?1.f:0.f;
        magazineSeatBlend=MagazineGuideClamp(magazineSeatBlend+
            std::fmax(-dt/60.f,std::fmin(dt/80.f,goal-magazineSeatBlend)));
    }
    const float rearLimit=magazineGuideSeated?-.18f:-.055f;
    const bool outside=result.side>.12f||result.depth<rearLimit||result.depth>.23f||
        forward<-.2f||(!cylinder&&up<-.5f);
    result.guided=magazineGuided&&!outside;
    result.seated=result.guided&&magazineGuideSeated;
    // Fade at the escape boundary as well as over time. A fast sideways pull
    // must not leave the magazine glued to the gun while the hand moves away.
    const float sideFade=MagazineGuideClamp((.12f-result.side)/.04f);
    const float endFade=MagazineGuideClamp((.23f-result.depth)/.05f)*MagazineGuideClamp((result.depth-rearLimit)/.04f);
    const float seatWeight=recessed&&result.guided?magazineSeatBlend*
        MagazineGuideClamp((.12f-result.side)/.015f)*MagazineGuideClamp((.10f-result.depth)/.025f)*
        MagazineGuideClamp((result.depth+.14f)/.04f):0.f;
    const float amount=std::fmax(magazineGuideBlend*sideFade*endFade,seatWeight);
    if(amount<=0.f)return result;
    Mat rail=socket;
    const Vec railCenter=Add(seat,Scale(axis,std::fmax(0.f,result.depth)*(1.f-seatWeight)));
    SetPosition(rail,Sub(railCenter,Direction(profile.magazineCenter,rail)));
    result.pose=BlendRigidPose(raw,rail,amount);
    // Rotate about the held magazine centre, never about a distant mesh origin.
    const Vec center=Add(rawCenter,Scale(Sub(railCenter,rawCenter),amount));
    SetPosition(result.pose,Sub(center,Direction(profile.magazineCenter,result.pose)));
    return result;
}
