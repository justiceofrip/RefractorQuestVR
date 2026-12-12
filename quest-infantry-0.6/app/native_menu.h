#pragma once
#include "obf2/flash/movie.h"
#include "obf2/vfs/filesystem.h"
#include "menu_controls.h"
#include <filesystem>
#include <memory>
struct MenuBitmap {unsigned width=0,height=0;std::vector<std::uint8_t> rgba;};

// All menu graphics and widget logic come from the owner's mainMenu.swf.
// One instance, owned exclusively by its menu worker (also used synchronously
// by the CLI checks). No calls to a desktop BF2 process or network services.
class NativeMenu {
public:
    void open(const std::filesystem::path& assets,const std::filesystem::path& writable);
    void step(){active().advance();}
    void input(const MenuPointerEvent& event);
    void key(obf2::flash::Movie::Key key,bool down);
    void text(std::uint32_t value){active().text(value);}
    const std::vector<std::uint8_t>& render(){return active().render();}
    std::string command();
    unsigned width()const{return movie.width();}
    unsigned height()const{return movie.height();}
    unsigned background()const{return movie.background();}
    void session(bool running,const std::string& message={}){movie.session(running,message);}
    void loading(const std::string& path,double progress,bool ready,const std::string& stage,int winner=0,int mec=0,int us=0,const std::string& scores={});
    MenuBitmap image(const std::string& path);
    ~NativeMenu();
private:
    obf2::FileSystem files;
    obf2::flash::Movie movie;
    std::unique_ptr<obf2::flash::Movie> loadMovie;
    bool loadingReady=false;
    bool loadingEscapeHeld=false;
    bool escapeCommand=false;
    bool joinDelivered=false;
    std::string loadPath;
    obf2::flash::Movie& active(){return loadMovie?*loadMovie:movie;}
};
