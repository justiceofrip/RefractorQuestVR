#include <sstream>
#include "weapon_state.h"
#include "particle_template_read.h"
#include "obf2/game/object_template.h"
#include "obf2/vfs/filesystem.h"
#include "obf2/core/path.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>
#include <stdexcept>
#include "quest_log.h"

namespace {
const obf2::game::Property* property(const obf2::game::ObjectTemplate& t,
                                    const char* component, const char* key) {
    const auto* c=t.component(component);
    if(!c) return nullptr;
    auto it=c->properties.find(key);
    return it==c->properties.end()||it->second.empty()?nullptr:&it->second.back();
}
float required(const obf2::game::ObjectTemplate& t, const char* component, const char* key) {
    const auto* p=component?property(t,component,key):t.property(key);
    auto v=p?p->asFloat():std::nullopt;
    if(!v||!std::isfinite(*v)||*v<=0) throw std::runtime_error(std::string("Missing weapon value: ")+key);
    return *v;
}
uint16_t u16(const std::vector<std::byte>& b,size_t i){return uint16_t(b[i])|(uint16_t(b[i+1])<<8);}
uint32_t u32(const std::vector<std::byte>& b,size_t i){return u16(b,i)|(uint32_t(u16(b,i+2))<<16);}
}
PcmClip readPcmWave(obf2::FileSystem& fs,const std::string& filename) {
    auto file=fs.read(filename);
    if(!file&&filename.starts_with("common/"))file=fs.read("Objects/__common__/"+filename.substr(7));
    if(!file||file->size()<12) throw std::runtime_error("Missing BF2 WAV: "+filename);
    const auto& b=*file;
    if(std::memcmp(b.data(),"RIFF",4)||std::memcmp(b.data()+8,"WAVE",4)) throw std::runtime_error("Not a WAV");
    PcmClip clip;size_t data=0,bytes=0;int format=0,bits=0;
    for(size_t at=12;at+8<=b.size();) {
        const auto count=u32(b,at+4);size_t payload=at+8;
        if(count>b.size()-payload) throw std::runtime_error("Short WAV chunk");
        if(!std::memcmp(b.data()+at,"fmt ",4)&&count>=16) {
            format=u16(b,payload);clip.channels=u16(b,payload+2);clip.rate=u32(b,payload+4);bits=u16(b,payload+14);
        } else if(!std::memcmp(b.data()+at,"data",4)){data=payload;bytes=count;}
        at=payload+count+(count&1);
    }
    if(format!=1||bits!=16||clip.channels<1||clip.channels>2||clip.rate<8000||clip.rate>96000||!data||bytes%(2*clip.channels))
        throw std::runtime_error("Unsupported WAV encoding: "+filename);
    clip.sustainRegion=readWaveRegion(b,bytes/(2*clip.channels));
    clip.samples.resize(bytes/2);
    for(size_t i=0;i<clip.samples.size();++i) clip.samples[i]=int16_t(u16(b,data+i*2))/32768.f;
    clip.assetPath=obf2::normalizeAssetPath(filename);
    return clip;
}
namespace {
PcmClip loadClip(obf2::FileSystem& fs,const obf2::game::ObjectTemplate& sound,std::string filename={},SoundTemplateTweak tweak={}) {
    if(filename.empty()){filename=sound.text("soundFilename");filename=filename.substr(0,filename.find(','));}
    auto clip=readPcmWave(fs,filename);
    clip.volume=std::clamp(sound.number("volume").value_or(1.f)*tweak.volume,0.f,1.f);
    clip.spatial=sound.number("is3dSound").value_or(0)!=0;
    clip.loopCount=int(sound.number("loopCount").value_or(1));
    clip.pitch=std::clamp(sound.number("pitch").value_or(1.f)*tweak.pitch,.3f,2.f);
    clip.referenceDistance=std::max(.01f,sound.number("minDistance").value_or(1.f)*tweak.minDistance);
    const float half=sound.number("halfVolumeDistance").value_or(0)*tweak.halfVolumeDistance;
    // BF2Audio.dll 0x10015fc0 scales half-distance gain by template volume.
    // An omitted half distance keeps the default unit rolloff.
    const float halfGain=clip.volume*.51187199f;
    if(half>clip.referenceDistance+.01f && halfGain>std::numeric_limits<float>::epsilon())
        clip.rolloff=(1.f/halfGain-1.f)*clip.referenceDistance/(half-clip.referenceDistance);
    return clip;
}
}

SoldierVoiceBank loadVoiceBank(obf2::FileSystem& files,const obf2::game::ObjectTemplate& sound,SoundTemplateTweak tweak){
    SoldierVoiceBank bank;
    if(auto* p=sound.property("position"))if(auto v=p->asVec3())bank.offset={v->x,v->y,v->z};
    std::istringstream paths(std::string(sound.text("soundFilename")));
    for(std::string path;std::getline(paths,path,',');)bank.clips.push_back(loadClip(files,sound,path,tweak));
    if(bank.clips.empty())throw std::runtime_error("Invalid soldier sound: "+sound.name);
    return bank;
}
SoldierVoiceBank loadInjuryVoice(obf2::FileSystem& files){
    obf2::game::Registry sounds;
    obf2::con::Interpreter parser(files,[&](const obf2::con::Command& command){
        if(command.lowerPath=="sound.addsound"){
            auto create=command;create.path={"ObjectTemplate","create"};create.lowerPath="objecttemplate.create";
            create.args.insert(create.args.begin(),"Sound");sounds.feed(create);
        }else sounds.feed(command);
    });
    parser.runFile("Common/Sound/GameSounds.con");
    auto* sound=sounds.find("S_Injury");
    if(!sound)throw std::runtime_error("Missing PC injury sound in GameSounds.con");
    return loadVoiceBank(files,*sound);
}
obf2::game::Registry readSoldierSoundRoles(obf2::FileSystem& files,const obf2::game::ObjectTemplate& soldier){
    // BF2 supplies named Sound children when it creates the Soldier object.
    obf2::game::Registry bank;
    const auto prefix=obf2::normalizeAssetPath("S_"+soldier.name+"_");
    bool inVoice=false;
    obf2::con::Interpreter parser(files,[&](const obf2::con::Command& command){
        if(command.lowerPath=="objecttemplate.active" || command.lowerPath=="objecttemplate.activesafe" ||
           command.lowerPath=="objecttemplate.create"){
            auto selected=command.argStr(command.lowerPath=="objecttemplate.active"?0:1);
            inVoice=obf2::normalizeAssetPath(selected).starts_with(prefix);
            if(inVoice)bank.feed({{"ObjectTemplate","activeSafe"},"objecttemplate.activesafe",
                                  {"Sound",std::string(selected)},command.file,command.line});
        }else if(inVoice)bank.feed(command);
    });
    if(!parser.runFile(soldier.file))throw std::runtime_error("Could not read soldier definition: "+soldier.file);
    return bank;
}
std::array<SoldierVoiceBank,2> loadSoldierVoices(obf2::FileSystem& files,const obf2::game::ObjectTemplate& soldier){
    auto bank=readSoldierSoundRoles(files,soldier);
    std::array<std::string,2> names{"S_"+soldier.name+"_Death","S_"+soldier.name+"_Revive"};
    auto* death=bank.find(names[0]);auto* revive=bank.find(names[1]);
    if(!death || !revive)throw std::runtime_error("Original death or revive voice missing in "+soldier.file);
    return {loadVoiceBank(files,*death),loadVoiceBank(files,*revive)};
}
float PcmClip::gainAt(float distance)const{
    if(!spatial || distance<=referenceDistance)return 1;
    return referenceDistance/(referenceDistance+rolloff*(distance-referenceDistance));
}
void SoundPropagation::load(obf2::FileSystem& files){
    obf2::con::Interpreter settings(files,[&](const obf2::con::Command& c){
        if(c.lowerPath!="sound.setproperty")return;
        auto value=c.argFloat(1);
        if(!value)return;
        if(c.argStr(0)=="distance-delay-threshold")threshold=*value;
        else if(c.argStr(0)=="distance-delay-factor")factor=*value;
    });
    if(!settings.runFile("Settings/Sound.con"))throw std::runtime_error("Missing native sound settings");
}
int SoundPropagation::delayTicks(const PcmClip& clip,float metres)const{
    if(!clip.spatial || clip.loopCount<=0 || metres<=threshold)return 0;
    // BF2Audio.dll 0x10006880 schedules finite 3D cues in 1/30-second ticks.
    return std::max(0,int(std::floor((metres-threshold)*factor*.002915452f*30.f)));
}

namespace {
template<class Attachment> obf2::Mat4 attachmentPose(const Attachment& child){
    return obf2::translation({child.position.x,child.position.y,child.position.z})*
        obf2::rotationYawPitchRoll(child.rotation.x,child.rotation.y,child.rotation.z);
}
std::pair<float,float> effectRange(std::string_view source){
    std::string distribution(source);
    std::replace(distribution.begin(),distribution.end(),'/',' ');
    std::istringstream input(distribution);
    std::string kind;float first=0,second=0;
    if(!(input>>kind>>first>>second)||!std::isfinite(first)||!std::isfinite(second))
        throw std::runtime_error("Invalid first-person particle distribution '"+std::string(source)+"'");
    if(kind=="CRD_NONE")return {first,first};
    if(kind=="CRD_UNIFORM")return {std::min(first,second),std::max(first,second)};
    throw std::runtime_error("Unsupported first-person particle distribution "+kind);
}
void loadFirstPersonEffects(WeaponDefinition& item,const obf2::game::Registry& registry,const obf2::game::ObjectTemplate& gun){
    for(const auto& mount:gun.children){
        auto* bundle=registry.find(mount.name);
        if(!bundle||bundle->className!="EffectBundle"||!obf2::normalizeAssetPath(mount.name).starts_with("e_muzz"))continue;
        for(const auto& child:bundle->children){
            auto* emitter=registry.find(child.name);
            if(!emitter||!emitter->number("showInFirstPerson").value_or(0))continue;
            auto attachment=attachmentPose(mount)*attachmentPose(child);
            if(emitter->className=="SpriteParticleSystem"){
                if(emitter->text("emitterType")!="Standard")continue;
                auto layer=questmap::readSpriteLayer(*emitter,attachment);
                if(layer&&layer->duration>0)item.firstPersonSprites.push_back(std::move(*layer));
                continue;
            }
            if(emitter->className!="Emitter")continue;
            auto* particle=registry.find(emitter->text("template"));
            if(!particle||particle->className!="Particle")continue;
            const auto geometry=obf2::normalizeAssetPath(particle->text("geometry"));
            // BF2 also enables several nominally third-person meshes in the
            // first-person view. The emitter owns this visibility decision.
            if(!geometry.starts_with("p_muzz_"))continue;
            auto size=effectRange(particle->text("size"));
            auto roll=effectRange(emitter->text("zRotation"));
            item.firstPersonFlashes.push_back({geometry,attachment,
                effectRange(particle->text("timeToLive")).first,size.first,size.second,roll.first,roll.second,
                emitter->number("zRotationSnap").value_or(0.f)});
        }
    }
}
}
MuzzleLightDefinition muzzleLightFor(const obf2::game::Registry& registry,const obf2::game::ObjectTemplate& gun){
    for(const auto& mount:gun.children){
        auto* effect=registry.find(mount.name);if(!effect||effect->className!="EffectBundle")continue;
        for(const auto& source:effect->children){
            auto* light=registry.find(source.name);
            if(!light ||light->className!="LightSource"||light->text("lightType")!="Point"||light->number("isDynamic").value_or(0)==0)continue;
            auto* p=light->property("color");auto c=p?p->asVec3():std::nullopt;
            if(c)return {{c->x,c->y,c->z},light->number("attenuationRange1").value_or(0),light->number("attenuationRange2").value_or(0),light->number("intensity").value_or(1),obf2::transformPoint(attachmentPose(mount)*attachmentPose(source),{})};
        }
    }
    return {};
}
template<size_t N>
static void loadWeaponSounds(std::array<PcmClip,N>& clips,const std::array<const char*,N>& suffixes,
                             const obf2::game::ObjectTemplate& gun,const obf2::game::Registry& registry,
                             obf2::FileSystem& files){
    for(const auto& child:gun.children){
        const auto key=obf2::normalizeAssetPath(child.name);
        for(size_t i=0;i<suffixes.size();++i){
            if(!key.ends_with(suffixes[i]))continue;
            const auto* sound=registry.find(child.name);
            if(sound && sound->className=="Sound" && !sound->text("soundFilename").empty())
                clips[i]=loadClip(files,*sound);
        }
    }
}
static constexpr std::array heldSoundSuffixes={"_fire1p","_reload1p","_triggerclick","_deploy1p","_switchfirerate"};
BotWeaponSounds loadBotWeaponSounds(const obf2::game::Registry& registry,obf2::FileSystem& files,const obf2::game::ObjectTemplate& gun){
    BotWeaponSounds clips;
    loadWeaponSounds(clips,std::array{"_fire3p","_reload3p","_deploy3p"},gun,registry,files);
    if(clips[int(BotWeaponSound::Fire)].samples.empty())throw std::runtime_error("Missing third-person firing sound for "+gun.name);
    return clips;
}
WeaponDefinition loadM16Definition(const obf2::game::Registry& registry,obf2::FileSystem& fs) {
    const auto* gun=registry.find("usrif_m16a2");
    if(!gun)throw std::runtime_error("M16 template missing");
    WeaponDefinition d;d.muzzleLight=muzzleLightFor(registry,*gun);loadFirstPersonEffects(d,registry,*gun);d.name=gun->name;d.projectile=gun->text("projectileTemplate");
    d.rpm=required(*gun,"fire","roundsperminute");
    d.reloadSeconds=required(*gun,"ammo","reloadtime");d.velocity=required(*gun,nullptr,"velocity");
    // DefaultAmmo template constructor BF2.exe 0x622BD1 (+0x38) and
    // 0x622BCA (+0x34), retained in the PCVR native-ammo research notes.
    const auto* capacity=property(*gun,"ammo","magsize");
    const auto* magazines=property(*gun,"ammo","nrofmags");
    d.capacity=capacity?capacity->asInt().value_or(0):30;
    d.magazines=magazines?magazines->asInt().value_or(0):5;
    if(d.capacity<=0||d.capacity>1000||d.magazines<0||d.magazines>1000)throw std::runtime_error("Invalid ammo limits");
    // Use the explicitly listed single-shot mode (addFireRate 0). Burst timing
    // and burst-release semantics are not yet ported; do not substitute auto.
    bool single=false;
    if(const auto* fire=gun->component("fire")){
        auto it=fire->properties.find("addfirerate");
        if(it!=fire->properties.end())for(const auto& p:it->second)single|=p.asInt()==0;
    }
    if(!single)throw std::runtime_error("M16 single-fire mode not present");
    bool muzzle=false;
    for(const auto& child:gun->children)if(child.name=="e_muzz_m4"&&child.hasPosition){
        d.muzzle={child.position.x,child.position.y,child.position.z};muzzle=true;break;
    }
    if(!muzzle)throw std::runtime_error("Original M16 muzzle attachment missing");
    const auto* projectile=registry.find(d.projectile);
    if(!projectile)throw std::runtime_error("Projectile template missing");
    d.damage=required(*projectile,nullptr,"damage");
    d.projectileMaterial=int(projectile->number("material").value_or(-1));
    const std::string ttl(projectile->text("timeToLive"));
    if(ttl.rfind("CRD_NONE/",0)!=0)throw std::runtime_error("Unsupported projectile lifetime distribution");
    d.lifetime=std::stof(ttl.substr(9));
    if(!std::isfinite(d.lifetime)||d.lifetime<=0||d.lifetime>10)throw std::runtime_error("Invalid projectile lifetime");
    loadWeaponSounds(d.sounds,heldSoundSuffixes,*gun,registry,fs);
    for(const auto& clip:d.sounds)if(clip.samples.empty())throw std::runtime_error("M16 sound missing");
    __android_log_print(ANDROID_LOG_INFO,"BF2Quest","WEAPON %s mode=single rpm=%.1f capacity=%d mags=%d reload=%.3f velocity=%.1f ttl=%.3f damage=%.1f muzzle=%.5f/%.5f/%.5f",
        d.name.c_str(),d.rpm,d.capacity,d.magazines,d.reloadSeconds,d.velocity,d.lifetime,d.damage,d.muzzle.x,d.muzzle.y,d.muzzle.z);
    return d;
}
float DamageFalloff::at(float base,float distance)const{
    if(end<=start)return base;
    return std::lerp(base,minimum,std::clamp((distance-start)/(end-start),0.f,1.f));
}

obf2::Vec3f shotDirection(obf2::Vec3f aim,float degrees,std::minstd_rand& random){
    if(degrees<=0)return aim;
    using namespace obf2;
    Vec3f up=std::abs(aim.y)<.99f?Vec3f{0,1,0}:Vec3f{1,0,0};
    Vec3f right=normalize(cross(up,aim));
    up=cross(aim,right);
    auto unit=[&](){return float(random()-random.min())/float(random.max()-random.min());};
    float angle=unit()*6.2831853f;
    float radius=std::sqrt(unit())*std::tan(degrees*.01745329252f);
    return normalize(aim+right*(radius*std::cos(angle))+up*(radius*std::sin(angle)));
}

std::map<std::string,EngagementRange> loadInfantryEngagements(obf2::FileSystem& files){
    std::map<std::string,EngagementRange> ranges;
    auto paths=files.list("objects/weapons/handheld/");
    std::sort(paths.begin(),paths.end());
    paths.erase(std::unique(paths.begin(),paths.end()),paths.end());
    for(const auto& path:paths){
        if(!path.ends_with("/ai/weapons.ai"))continue;
        auto script=files.loadText(path);
        if(!script)throw std::runtime_error("Missing bot weapon AI: "+path);
        std::istringstream input(*script);
        EngagementRange* current=nullptr;
        for(std::string line;std::getline(input,line);){
            std::istringstream fields(line);
            std::string cmd,value;
            if(!(fields>>cmd))continue;
            cmd=obf2::normalizeAssetPath(cmd);
            if(cmd=="weapontemplate.create" && fields>>value)current=&ranges[obf2::normalizeAssetPath(value)];
            else if(current && cmd=="weapontemplate.minrange")fields>>current->minimum;
            else if(current && cmd=="weapontemplate.maxrange")fields>>current->maximum;
            else if(current && (cmd=="weapontemplate.setfiringpose" || cmd=="weapontemplate.firingpose")){
                fields>>value;
                auto pose=obf2::normalizeAssetPath(value);
                if(pose=="lying")current->firingPose=BotSoldierPose::Lying;
                else if(pose=="crouching")current->firingPose=BotSoldierPose::Crouching;
                else if(pose=="standing")current->firingPose=BotSoldierPose::Standing;
                else throw std::runtime_error("Invalid native bot firing pose in "+path+": "+value);
            }
        }
    }
    return ranges;
}

WeaponDefinition loadItemDefinition(const obf2::game::Registry& registry,obf2::FileSystem& fs,const std::string& name,bool loadSounds){
    const auto* gun=registry.find(name);if(!gun)throw std::runtime_error("Item template missing: "+name);
    auto number=[&](const char* comp,const char* key,float fallback){auto* p=comp?property(*gun,comp,key):gun->property(key);return p?p->asFloat().value_or(fallback):fallback;};
    WeaponDefinition d;d.muzzleLight=muzzleLightFor(registry,*gun);loadFirstPersonEffects(d,registry,*gun);d.name=gun->name;d.label=d.name;d.projectile=gun->text("projectileTemplate");d.icon=gun->text("weaponHud.weaponIcon");d.itemIndex=int(number(nullptr,"itemIndex",0));
    // BF2's weapon HUD template writer omits these switches when enabled.
    d.hud.showInfo=number("weaponhud","showinfo",1)!=0;
    d.hud.showAmmo=number("weaponhud","showammo",1)!=0;
    d.hud.showClips=number("weaponhud","showclips",1)!=0;
    d.hud.hasMag=number("weaponhud","hasmag",1)!=0;
    d.hud.hasFireRate=number("weaponhud","hasfirerate",1)!=0;
    if(name=="kni_knife")d.kind=ItemKind::Knife;
    else if(name=="ushgr_m67")d.kind=ItemKind::Grenade;
    else if(name=="hgr_smoke")d.kind=ItemKind::Smoke;
    else if(name=="usatp_predator")d.kind=ItemKind::Rocket;
    else if(name=="usrgl_m203")d.kind=ItemKind::Launcher;
    else if(name=="usmin_claymore")d.kind=ItemKind::Claymore;
    else if(name=="at_mine")d.kind=ItemKind::Mine;
    else if(name=="c4_explosives")d.kind=ItemKind::C4;
    else if(name=="medikit")d.kind=ItemKind::Medkit;
    else if(name=="ammokit")d.kind=ItemKind::Ammokit;
    else if(name=="defibrillator")d.kind=ItemKind::Defibrillator;
    else if(name=="wrench")d.kind=ItemKind::Wrench;
    // Native serialization omits RPM when it is 600: BF2.exe 0x620D0E
    // reads FireCompTemplate +0x38 and compares with 0x258 at 0x620D11.
    d.rpm=number("fire","roundsperminute",600);d.reloadSeconds=number("ammo","reloadtime",0);
    d.velocity=number(nullptr,"velocity",0);d.capacity=int(number("ammo","magsize",30));d.magazines=int(number("ammo","nrofmags",5));
    d.replenishingAmmo=gun->component("ReplenishingAmmoComp")!=nullptr;
    if(d.replenishingAmmo)d.magazines=-1;
    d.minimumReloadDelay=number("ammo","minimumtimeuntilreload",0);
    d.reloadAmount=int(number("ammo","reloadamount",0));d.autoReload=number("ammo","autoreload",0)!=0;
    d.firstReloadExtra=number("ammo","firstshotextratime",0);d.lastReloadExtra=number("ammo","lastshotextratime",0);
    d.pellets=int(number("fire","batchsize",1));d.launchDelay=number("fire","firelaunchdelay",0);d.maxPlaced=int(number("fire","maxprojectilesinworld",5));
    d.pelletDeviation=number("deviation","subprojectiledev",0);
    d.baseDeviation=number("deviation","mindev",0);
    d.abilityStrength=number("ammo","abilitystrength",0);d.abilityRadius=number("ammo","abilityradius",0);
    d.burstSize=std::max(1,int(number("fire","burstsize",3)));
    d.fireModes.clear();if(auto* fire=gun->component("fire")){auto it=fire->properties.find("addfirerate");if(it!=fire->properties.end())for(auto& p:it->second)if(auto mode=p.asInt();mode&&*mode>=0&&*mode<=2)d.fireModes.push_back(*mode);}
    if(d.fireModes.empty())d.fireModes.push_back(0);
    d.muzzle={0,0,.15f};
    if(auto* p=property(*gun,"fire","projectilestartposition")){if(auto v=p->asVec3())d.muzzle={v->x,v->y,v->z};}
    for(const auto& child:gun->children)if(child.name.starts_with("e_muzz")&&child.hasPosition){d.muzzle={child.position.x,child.position.y,child.position.z};break;}
    auto* projectile=registry.find(d.projectile);if(!projectile)throw std::runtime_error("Projectile missing for "+name);
    d.damage=projectile->number("damage").value_or(0);
    d.gravityModifier=projectile->number("gravityModifier").value_or(0);
    d.projectileMaterial=int(projectile->number("material").value_or(-1));
    d.tracer.mesh=obf2::normalizeAssetPath(projectile->text("tracerTemplate"));
    d.tracer.interval=int(projectile->number("tracerInterval").value_or(1));
    d.falloff={projectile->number("minDamage").value_or(d.damage),
               projectile->number("distToStartLoseDamage").value_or(0),
               projectile->number("distToMinDamage").value_or(0)};
    auto pn=[&](const char* key,float fallback){auto* p=property(*projectile,"detonation",key);return p?p->asFloat().value_or(fallback):fallback;};
    d.explosionRadius=pn("explosionradius",0);d.explosionDamage=pn("explosiondamage",0);d.triggerRadius=pn("triggerradius",0);d.triggerAngle=pn("triggerangle",180);d.armingTime=pn("timeuntilcandetonate",0);
    if(d.supplyBag() || d.kind==ItemKind::Defibrillator){
        if(auto* icon=property(*gun,"weaponhud","specialabilityicon")){
            d.abilityIcon=icon->value();
            std::replace(d.abilityIcon.begin(),d.abilityIcon.end(),'\\','/');
        }
        d.abilityCost=required(*gun,"ammo","abilitycost");
    }
    if(d.kind==ItemKind::Defibrillator){
        d.reviveHealth=required(*projectile,"collision","restorehp");
        auto script=fs.read("Objects/Weapons/Handheld/defibrillator/ai/Weapons.ai");
        if(!script)throw std::runtime_error("Missing defibrillator AI data");
        std::istringstream lines(std::string(reinterpret_cast<const char*>(script->data()),script->size()));
        std::string line;
        while(std::getline(lines,line)){
            std::istringstream fields(line);std::string key;fields>>key;
            if(key=="weaponTemplate.maxRange")fields>>d.reviveAiRange;
        }
        if(!(d.reviveHealth>0 && d.reviveAiRange>0 && d.abilityCost>0 && d.abilityCost<=1))
            throw std::runtime_error("Invalid defibrillator rules");
    }
    if(d.supplyBag()){
        d.abilityDrain=required(*gun,"ammo","abilitydrain");
        d.pickupStrength=required(*projectile,"detonation","replenishingstrength");
        d.armingTime=projectile->number("armingDelay").value_or(0);
        if(d.triggerRadius<=0 || d.abilityRadius<=0 || d.abilityStrength<=0 ||
           d.maxPlaced<1 || d.maxPlaced>64 || d.abilityCost>1)
            throw std::runtime_error("Invalid supply item: "+name);
    }
    std::string ttl(projectile->text("timeToLive"));
    if(ttl.starts_with("CRD_NONE/"))d.lifetime=std::stof(ttl.substr(9));
    else if(d.kind==ItemKind::Wrench)d.lifetime=0;
    else throw std::runtime_error("Projectile lifetime unsupported for "+name+": "+ttl);
    if(loadSounds)loadWeaponSounds(d.sounds,heldSoundSuffixes,*gun,registry,fs);
    if(loadSounds && d.kind==ItemKind::Gun&&d.sounds[0].samples.empty())throw std::runtime_error("Original fire sound missing: "+name);
    if(!std::isfinite(d.rpm)||d.rpm<=0||d.capacity==0||d.capacity>1000||d.capacity< -1||d.magazines< -1||d.pellets<1||d.pellets>32)throw std::runtime_error("Invalid item rules: "+name);
    return d;
}
bool WeaponState::replenishReserves(float percent){
    if(!std::isfinite(percent) || percent<=0 || definition.capacity<=0 || definition.magazines==0 || definition.replenishingAmmo)return false;
    const bool refillLoaded=definition.magazines==1 || definition.magazines==-1;
    int& stock=refillLoaded ? ammo : spareMagazines;
    const int supplyUnits=refillLoaded ? definition.capacity : definition.magazines;
    // An empty magazine still in the weapon occupies no space in BF2's reserve limit.
    const int limit=supplyUnits-(!refillLoaded && ammo>0 ? 1 : 0);
    if(stock>=limit){reserveFraction=0;return false;}
    const float added=std::min(percent,100.f)*supplyUnits/100.f;
    const float total=std::min(float(limit-stock),reserveFraction+added);
    const int whole=int(total);
    stock+=whole;
    reserveFraction=total-whole;
    return true;
}
void WeaponState::reset(){ammo=definition.capacity;spareMagazines=definition.startingReserves();reserveFraction=0;reloadRemaining=cooldown=minimumReloadRemaining=0;triggerWasHeld=releaseRequired=false;burst=0;fireMode=0;}
void WeaponState::cancelInput(){triggerWasHeld=true;releaseRequired=true;burst=0;}
void WeaponState::releaseTrigger(){triggerWasHeld=false;releaseRequired=false;}
void WeaponState::holster(){cancelInput();reloadRemaining=0;}
bool WeaponState::cycleFireMode(){
    if(definition.fireModes.size()<2)return false;
    fireMode=(fireMode+1)%definition.fireModes.size();
    cancelInput();
    return true;
}
bool WeaponState::commitRefill(int amount){
    if(ammo<0 || ammo>=definition.capacity || (spareMagazines<=0 && spareMagazines!=-1))return false;
    ammo+=amount>0 ? std::min(amount,definition.capacity-ammo) : definition.capacity-ammo;
    if(spareMagazines>0)--spareMagazines;
    return true;
}
bool WeaponState::manualRefill(bool singleRound){
    return manualRefill(singleRound,ammo,spareMagazines);
}
bool WeaponState::manualRefill(bool singleRound,int expectedAmmo,int expectedReserves){
    if(ammo!=expectedAmmo || spareMagazines!=expectedReserves || reloadRemaining>0 ||
       minimumReloadRemaining>0 || definition.reloadSeconds<=0 || definition.reloadAmount!=(singleRound?1:0))return false;
    if(!commitRefill(singleRound?1:0))return false;
    ++reloads;
    return true;
}
WeaponFrame WeaponState::advance(float elapsed,bool trigger,bool reload,bool canUse,bool manualOwnsReload,bool manualBlocksFire){
    WeaponFrame result;if(!std::isfinite(elapsed)||elapsed<0)return result;elapsed=std::clamp(elapsed,0.f,.05f);cooldown=std::max(-.05f,cooldown-elapsed);
    if(manualOwnsReload)reloadRemaining=0;
    if(manualBlocksFire){burst=0;if(trigger)cancelInput();}
    if(!trigger)releaseTrigger();
    const bool pressed=trigger&&!triggerWasHeld&&!releaseRequired;triggerWasHeld=trigger;
    auto reserve=[&]{return spareMagazines>0||spareMagazines==-1;};
    minimumReloadRemaining=std::max(0.f,minimumReloadRemaining-elapsed);
    if(pressed&&reloadRemaining>0&&definition.reloadAmount>0&&ammo>0)reloadRemaining=0;
    if(reloadRemaining>0){
        reloadRemaining=std::max(0.f,reloadRemaining-elapsed);
        if(reloadRemaining==0){
            commitRefill(definition.reloadAmount);
            if(definition.reloadAmount>0&&ammo<definition.capacity&&reserve())reloadRemaining=definition.reloadSeconds+(ammo+definition.reloadAmount>=definition.capacity?definition.lastReloadExtra:0);
            else{++reloads;result.reloadFinished=true;}
        }
    }
    if(!manualOwnsReload && definition.kind==ItemKind::Defibrillator && definition.autoReload && !definition.reloadSeconds &&
       ammo==0 && reserve() && cooldown<=0 && minimumReloadRemaining<=0)ammo=definition.capacity;
    if(!manualOwnsReload&&(reload||((definition.autoReload||autoReloadEnabled)&&ammo==0))&&reloadRemaining==0&&minimumReloadRemaining==0&&definition.capacity>0&&ammo<definition.capacity&&reserve()&&definition.reloadSeconds>0){reloadRemaining=definition.reloadSeconds+definition.firstReloadExtra;result.reloadStarted=true;burst=0;}
    int mode=definition.fireModes[fireMode%definition.fireModes.size()];
    if(pressed&&mode==1&&reloadRemaining==0&&cooldown<=0)burst=unsigned(std::max(1,definition.burstSize));
    const bool firing=!releaseRequired&&(mode==2?trigger:(mode==1?burst>0:pressed));
    if(firing&&reloadRemaining==0&&cooldown<=0&&definition.rpm>0){
        if(!canUse){result.empty=pressed;burst=0;return result;}
        if(ammo>0||ammo==-1){if(ammo>0)--ammo;++shots;if(burst)--burst;cooldown=(pressed?0:cooldown)+60.f/definition.rpm;result.shot=true;result.shotCount=1;}
        else{result.empty=pressed;burst=0;}
        if(result.shot)minimumReloadRemaining=definition.minimumReloadDelay;
    }
    if(!firing&&burst==0)cooldown=std::max(0.f,cooldown);
    return result;
}
