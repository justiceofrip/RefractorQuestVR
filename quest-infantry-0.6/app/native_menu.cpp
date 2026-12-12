#include "native_menu.h"
#include "installed_maps.h"
#include <set>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <cstdio>
#include <sstream>
#include "obf2/core/path.h"
#include "obf2/texture/dds.h"
namespace {
void environment(const char* key,const std::string& value){
#ifdef _WIN32
    _putenv_s(key,value.c_str());
#else
    setenv(key,value.c_str(),1);
#endif
}
void writeIfMissing(const std::filesystem::path& path,const std::string& contents){
    if(std::filesystem::exists(path))return;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary);out<<contents;
    if(!out)throw std::runtime_error("Could not initialize local menu profile");
}
}
void NativeMenu::open(const std::filesystem::path& assets,const std::filesystem::path& writable){
    if(movie.isOpen())throw std::runtime_error("Original menu already open");
    const auto root=writable/"menu-game",docs=writable/"menu-profile";
    std::string error;
    auto metadata=obf2::ZipArchive::open(assets/"OriginalMenu.zip",&error);
    if(!metadata)throw std::runtime_error("Original menu metadata: "+error);
    // Bridge reads original .desc/localisation data as loose files. The archive
    // is importer-produced and constrained to mods/bf2; user profiles live in a
    // separate writable directory and are never replaced by a content update.
    auto pathBytes=metadata->read("mods/bf2/.menu-import-paths");
    if(!pathBytes)throw std::runtime_error("Menu importer path manifest missing");
    std::istringstream paths(std::string(reinterpret_cast<const char*>(pathBytes->data()),pathBytes->size()));
    // ZipArchive's lookup keys are lowercased for BF2's Windows VFS semantics.
    // Preserve the original spelling on Android for bridge directory reads.
    const installed_maps::Inventory inventory(assets);
    std::set<std::string> playable;
    for(const auto& level:preparedLevels)if(inventory.available(level))playable.insert(level.id());
    // Ruffle discovers maps by reading each Levels/<folder>/Info/<folder>.desc.
    // A smaller reinstall may leave a description in the app-owned metadata cache.
    const auto cachedLevels=root/"mods/bf2/Levels";
    if(std::filesystem::is_directory(cachedLevels)){
        for(const auto& entry:std::filesystem::directory_iterator(cachedLevels)){
            if(entry.is_symlink() || !entry.is_directory())continue;
            const auto folder=entry.path().filename().string();
            if(!playable.contains(obf2::normalizeAssetPath(folder))){
                const auto info=entry.path()/"Info";
                if(!std::filesystem::is_symlink(info))
                    std::filesystem::remove(info/(folder+".desc"));
            }
        }
    }
    std::string name;
    while(std::getline(paths,name)){
        std::filesystem::path relative(name);
        if(name.rfind("mods/bf2/",0)!=0||relative.is_absolute())throw std::runtime_error("Invalid menu metadata path");
        for(auto part:relative)if(part=="..")throw std::runtime_error("Menu metadata traversal");
        const auto key=obf2::normalizeAssetPath(name);
        constexpr std::string_view levelsPrefix="mods/bf2/levels/";
        if(key.starts_with(levelsPrefix)){
            const auto folderEnd=key.find('/',levelsPrefix.size());
            if(folderEnd==std::string::npos || !playable.contains(key.substr(levelsPrefix.size(),folderEnd-levelsPrefix.size())))continue;
        }
        auto bytes=metadata->read(key);if(!bytes)throw std::runtime_error("Menu metadata read failed: "+name);
        auto destination=root/relative;std::filesystem::create_directories(destination.parent_path());
        std::ofstream out(destination,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes->data()),bytes->size());
        if(!out)throw std::runtime_error("Menu metadata extraction failed");
    }
    writeIfMissing(docs/"Profiles/Global.con","GlobalSettings.setDefaultUser \"0001\"\n");
    writeIfMissing(docs/"Profiles/0001/Profile.con","LocalProfile.setNick \"QuestPlayer\"\nLocalProfile.setName \"QuestPlayer\"\nLocalProfile.setNumTimesLoggedIn 1\n");
    if(std::filesystem::exists(assets/"Map_audio.zip")){
        auto sounds=obf2::ZipArchive::open(assets/"Map_audio.zip",&error);
        if(!sounds)throw std::runtime_error(error);
        auto seedAudio=[&](const char* asset,const char* envKey,const char* profile){
            if(auto data=sounds->read(asset)){
                std::string text(reinterpret_cast<const char*>(data->data()),data->size());
                environment(envKey,text);
                writeIfMissing(docs/"Profiles"/profile/"Audio.con",text);
            }
        };
        seedAudio("menu/musicdefaults.con","BF2_AUDIO_DEFAULTS","0001");
        seedAudio("menu/musicreset.con","BF2_AUDIO_RESET","Default");
    }
    if(auto video=metadata->read("mods/bf2/settings/questvideodefaults.con")){
        writeIfMissing(docs/"Profiles/0001/Video.con",std::string(reinterpret_cast<const char*>(video->data()),video->size()));
    }
    environment("BF2_GAME_DIR",root.string());environment("BF2_DOCS_DIR",docs.string());
    if(!std::getenv("OBF2_FLASH_LOG"))environment("OBF2_FLASH_LOG","bf2_bridge=warn,avm_trace=warn,avm_warning=warn,ruffle_core=warn,wgpu_core=error,wgpu_hal=error");
    if(!files.mountArchive(assets/"Interface.zip","",&error))throw std::runtime_error(error);
    if(!files.mountDirectory(root/"mods/bf2",""))throw std::runtime_error("Menu metadata mount");
    obf2::flash::Movie::setFileReader([this](const std::string& path){auto bytes=files.read(path);if(!bytes)std::fprintf(stderr,"MENU FILE MISSING %s\n",path.c_str());return bytes;});
    auto data=files.read("Menu/External/FlashMenu/mainMenu.swf");
    if(!data||!movie.openFromMemory(*data,"Menu/External/FlashMenu/mainMenu.swf",1280,720))throw std::runtime_error("Original mainMenu.swf could not start");
}
void NativeMenu::input(const MenuPointerEvent& e){
    double x=e.u*width(),y=e.v*height();
    if(e.moved)active().mouseMove(x,y);
    if(e.pressed)active().mouseButton(x,y,true);
    if(e.released)active().mouseButton(x,y,false);
}
void NativeMenu::key(obf2::flash::Movie::Key key,bool down){
    // BF2's engine owns Escape on this movie; the native message at the top
    // switches from cancelling the load to entering the prepared match.
    if(loadMovie&&key==obf2::flash::Movie::Key::Escape){if(down&&!loadingEscapeHeld)escapeCommand=true;loadingEscapeHeld=down;return;}
    active().key(key,down);
}
void NativeMenu::loading(const std::string& path,double progress,bool ready,const std::string& stage,int winner,int mec,int us,const std::string& scores){
    if(path.empty()){
        loadMovie.reset();loadPath.clear();loadingReady=false;escapeCommand=false;loadingEscapeHeld=false;joinDelivered=false;
        obf2::flash::Movie::loading("","gpm_cq",16,0,false,"");return;
    }
    if(path!=loadPath){loadMovie.reset();joinDelivered=false;escapeCommand=false;loadingEscapeHeld=false;loadPath=path;}
    obf2::flash::Movie::loading(path,"gpm_cq",16,progress,ready,stage,winner,mec,us,scores);loadingReady=ready&&progress>=1;
    if(!loadMovie){
        auto data=files.read("Menu/External/FlashMenu/endOfRound.swf");
        auto created=std::make_unique<obf2::flash::Movie>();
        if(!data||!created->openFromMemory(*data,"Menu/External/FlashMenu/endOfRound.swf",1280,720))throw std::runtime_error("Original loading/briefing movie could not start");
        movie.mouseButton(0,0,false);loadMovie=std::move(created);
    }
}
std::string NativeMenu::command(){
    if(escapeCommand){escapeCommand=false;if(!loadingReady)return "cancel_load";if(!joinDelivered){joinDelivered=true;return "join";}}
    for(auto result=movie.takeCommand();!result.empty();result=movie.takeCommand()){
        if(result=="join"){if(!loadMovie||!loadingReady||joinDelivered)continue;joinDelivered=true;}
        return result;
    }
    return {};
}
NativeMenu::~NativeMenu(){loadMovie.reset();movie.close();obf2::flash::Movie::setFileReader({});}
MenuBitmap NativeMenu::image(const std::string& path){
    auto bytes=files.read(path);if(!bytes)throw std::runtime_error("Native menu image missing: "+path);
    auto texture=obf2::texture::loadImage(*bytes);if(!texture)throw std::runtime_error("Native menu image decode: "+path);
    auto rgba=obf2::texture::decodeRgba8(*texture);MenuBitmap result{texture->width,texture->height,{}};
    result.rgba=std::move(rgba);return result;
}
