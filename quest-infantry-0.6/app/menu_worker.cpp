#include "menu_worker.h"
#include "native_menu.h"
#include "menu_movie.h"
#include <chrono>
#include <stdexcept>
#include <algorithm>
void MenuWorker::start(std::filesystem::path assets,std::filesystem::path writable){
    if(worker.joinable())throw std::runtime_error("Menu worker already started");
    {std::lock_guard lock(mutex);stopping=false;show=true;failure.clear();events.clear();commands.clear();latest.reset();}
    worker=std::thread(&MenuWorker::run,this,std::move(assets),std::move(writable));
}
void MenuWorker::stop(){
    {std::lock_guard lock(mutex);stopping=true;}wake.notify_all();
    if(worker.joinable())worker.join();
}
void MenuWorker::visible(bool value){
    {std::lock_guard lock(mutex);if(show==value)return;show=value;
     // Release any dragged widget when the game loses focus or closes a menu.
     // Retain the release even while hidden; no stale press reaches a reopening.
     if(!value){std::erase_if(events,[](const Event& e){return e.kind!=Event::Session&&e.kind!=Event::Loading;});Event e{Event::Pointer};e.pointer.released=true;events.push_back(e);}}
    wake.notify_all();
}
void MenuWorker::input(MenuPointerEvent event){
    if(!event.moved&&!event.pressed&&!event.released)return;
    {std::lock_guard lock(mutex);if(!show||stopping)return;
     // Coalesce motion only. Down/up order is never dropped during a drag.
     if(!event.pressed&&!event.released&&!events.empty()&&events.back().kind==Event::Pointer&&!events.back().pointer.pressed&&!events.back().pointer.released)events.back().pointer=event;
     else events.push_back({Event::Pointer,event});}
    wake.notify_all();
}
void MenuWorker::escape(){std::lock_guard lock(mutex);if(show&&!stopping)events.push_back({Event::Escape});wake.notify_all();}
void MenuWorker::text(std::uint32_t codepoint){std::lock_guard lock(mutex);if(show&&!stopping)events.push_back({Event::Text,{},codepoint});wake.notify_all();}
void MenuWorker::session(bool running,std::string message){std::lock_guard lock(mutex);if(!stopping)events.push_back({Event::Session,{},running?1u:0u,std::move(message)});wake.notify_all();}
void MenuWorker::loading(std::string path,double progress,bool ready,std::string stage,int winner,int mec,int us,std::string scores){
    std::lock_guard lock(mutex);if(stopping)return;
    Event e{Event::Loading,{},ready?1u:0u,std::move(stage),std::move(path),progress,winner,mec,us,std::move(scores)};
    // Keep lifecycle changes in order; only combine adjacent progress reports.
    if(!events.empty()&&events.back().kind==Event::Loading&&events.back().path==e.path)events.back()=std::move(e);
    else events.push_back(std::move(e));wake.notify_all();
}
std::shared_ptr<const NativeMenuFrame> MenuWorker::frame(){std::lock_guard lock(mutex);return latest;}
std::string MenuWorker::command(){std::lock_guard lock(mutex);if(commands.empty())return {};auto result=std::move(commands.front());commands.pop_front();return result;}
std::string MenuWorker::error(){std::lock_guard lock(mutex);return failure;}
void MenuWorker::run(std::filesystem::path assets,std::filesystem::path writable){
    try{
        NativeMenu menu;menu.open(assets,writable);
        auto cursor=std::make_shared<MenuBitmap>(menu.image("Menu/External/FlashMenu/Cursor/default.png"));
        using Clock=std::chrono::steady_clock;auto next=Clock::now();std::uint64_t serial=0;
        MenuMovie video;unsigned background=0;auto videoBegan=Clock::now();
        for(;;){
            std::deque<Event> pending;bool draw=false;
            {std::unique_lock lock(mutex);
             wake.wait(lock,[&]{return stopping||show||!events.empty();});if(stopping)break;
             draw=show;pending.swap(events);}
            for(auto& e:pending){
                if(e.kind==Event::Pointer)menu.input(e.pointer);
                else if(e.kind==Event::Escape){menu.key(obf2::flash::Movie::Key::Escape,true);menu.key(obf2::flash::Movie::Key::Escape,false);}
                else if(e.kind==Event::Text)menu.text(e.codepoint);
                else if(e.kind==Event::Session)menu.session(e.codepoint!=0,e.message);
                else menu.loading(e.path,e.progress,e.codepoint!=0,e.message,e.winner,e.mec,e.us,e.scores);
            }
            if(!draw){next=Clock::now();continue;}
            auto begin=Clock::now();menu.step();
            auto frame=std::make_shared<NativeMenuFrame>();frame->width=menu.width();frame->height=menu.height();frame->serial=++serial;
            frame->rgba=menu.render();
            frame->cursor=cursor;
            const auto movie=menu.background();
            if(movie!=background){background=movie;videoBegan=Clock::now();if(movie)video.open(assets/(movie==1?"menu.qmv":"menu_loggedin.qmv"));}
            if(movie)frame->background=video.frame(std::chrono::duration<double>(Clock::now()-videoBegan).count());
            if(frame->rgba.size()!=size_t(frame->width)*frame->height*4)throw std::runtime_error("Incomplete native menu frame");
            frame->renderMilliseconds=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
            {std::lock_guard lock(mutex);latest=std::move(frame);
             for(auto cmd=menu.command();!cmd.empty();cmd=menu.command())commands.push_back(std::move(cmd));}
            // No accumulated catch-up frames after resume or slow asset loads.
            next=std::max(next+std::chrono::microseconds(33333),Clock::now());
            std::unique_lock lock(mutex);wake.wait_until(lock,next,[&]{return stopping||!show;});if(stopping)break;
        }
    }catch(const std::exception& e){std::lock_guard lock(mutex);failure=e.what();}
}
