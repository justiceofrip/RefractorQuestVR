#pragma once
#include "menu_controls.h"
#include "native_menu.h"
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct NativeMenuFrame {
    unsigned width=0,height=0;
    std::uint64_t serial=0;
    double renderMilliseconds=0;
    std::vector<std::uint8_t> rgba;
    std::shared_ptr<const MenuBitmap> cursor;
    std::shared_ptr<const MenuBitmap> background;
};
// Flash and its Vulkan device belong only to this worker. The OpenXR thread
// never waits for image decoding, a menu frame, or a Vulkan readback.
class MenuWorker {
public:
    void start(std::filesystem::path assets,std::filesystem::path writable);
    void stop();
    void visible(bool value);
    void input(MenuPointerEvent event);
    void escape();
    void text(std::uint32_t codepoint);
    void session(bool running,std::string message={});
    void loading(std::string path,double progress,bool ready,std::string stage,int winner=0,int mec=0,int us=0,std::string scores={});
    std::shared_ptr<const NativeMenuFrame> frame();
    std::string command();
    std::string error();
    ~MenuWorker(){stop();}
private:
    struct Event {enum Kind { Pointer, Escape, Text, Session, Loading } kind;MenuPointerEvent pointer{};std::uint32_t codepoint=0;std::string message;std::string path;double progress=0;int winner=0,mec=0,us=0;std::string scores;};
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping=false,show=true;
    std::deque<Event> events;
    std::deque<std::string> commands;
    std::shared_ptr<const NativeMenuFrame> latest;
    std::string failure;
    void run(std::filesystem::path assets,std::filesystem::path writable);
};
