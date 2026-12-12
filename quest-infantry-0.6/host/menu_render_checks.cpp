// Exercise the actual asynchronous Flash -> RGBA -> GLES headset panel path.
// Runs as an ADB CLI with a pbuffer, without opening a headset Activity.
#include "menu_worker.h"
#include "menu_visual.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using Clock=std::chrono::steady_clock;
void require(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
std::shared_ptr<const NativeMenuFrame> advance(MenuWorker& worker,unsigned count){
    auto initial=worker.frame();auto target=(initial?initial->serial:0)+count;
    auto deadline=Clock::now()+std::chrono::seconds(20);
    while(Clock::now()<deadline){
        auto failure=worker.error();if(!failure.empty())throw std::runtime_error(failure);
        auto frame=worker.frame();if(frame&&frame->serial>=target)return frame;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("Menu worker stopped publishing frames");
}
int main(int argc,char** argv)try{
    require(argc==4,"menu_render_checks ASSETS WRITABLE OUTPUT_RGBA");
    auto display=eglGetDisplay(EGL_DEFAULT_DISPLAY);require(eglInitialize(display,nullptr,nullptr),"EGL initialize");
    eglBindAPI(EGL_OPENGL_ES_API);EGLint attrs[]={EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};EGLConfig config;EGLint count;
    require(eglChooseConfig(display,attrs,&config,1,&count)&&count,"EGL config");
    EGLint ctx[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};auto context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);
    EGLint sa[]={EGL_WIDTH,1280,EGL_HEIGHT,720,EGL_NONE};auto surface=eglCreatePbufferSurface(display,config,sa);
    require(eglMakeCurrent(display,surface,surface,context),"EGL current");
    std::cout<<"GPU "<<glGetString(GL_RENDERER)<<'\n';
    MenuWorker worker;worker.start(argv[1],argv[2]);auto frame=advance(worker,60);
    require(frame->cursor&&frame->cursor->width>0,"Original BF2 cursor missing");
    require(frame->background&&frame->background->width==320,"Original login movie missing");
    auto firstBackground=frame->background;auto later=advance(worker,10);
    require(later->background&&later->background->rgba!=firstBackground->rgba,"Original menu movie is not advancing");
    MenuClick click;click.update(true,.5,.5,0);
    auto press=[&](float x,float y){worker.input(click.update(true,x/1280,y/720,0));worker.input(click.update(true,x/1280,y/720,1));worker.input(click.update(true,x/1280,y/720,0));advance(worker,5);};
    press(530,225);press(850,498);advance(worker,35);press(530,17);advance(worker,35);press(120,580);frame=advance(worker,20);
    MenuVisual visual;visual.initialize();visual.prepare(frame);
    MenuPanel panel;panel.place({0,1.65f,0},0);MenuHit hit{true,.94f,.94f};
    XrMatrix4x4f model,view,projection,vp;XrVector3f eye{0,1.65f,0},one{1,1,1};XrQuaternionf rotation{0,0,0,1};
    XrMatrix4x4f_CreateTranslationRotationScale(&model,&eye,&rotation,&one);XrMatrix4x4f_InvertRigidBody(&view,&model);
    // Fill the pbuffer with exactly the same panel that the pointer intersects.
    float halfHeight=panel.width()*.5f/panel.aspect;float angle=std::atan(halfHeight/panel.distance);float horizontal=std::atan(panel.width()*.5f/panel.distance);
    XrFovf fov{-horizontal,horizontal,angle,-angle};XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,fov,.05f,100.f);XrMatrix4x4f_Multiply(&vp,&projection,&view);
    glViewport(0,0,1280,720);glClearColor(.1f,.12f,.14f,1);glClear(GL_COLOR_BUFFER_BIT);visual.draw(vp,panel,hit);
    require(glGetError()==GL_NO_ERROR,"Menu GLES draw");
    std::vector<unsigned char> pixels(1280*720*4);glReadPixels(0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());require(glGetError()==GL_NO_ERROR,"Menu GLES readback");
    std::ofstream out(argv[3],std::ios::binary);out.write(reinterpret_cast<char*>(pixels.data()),pixels.size());require(bool(out),"Menu GLES capture");
    unsigned yellow=0;for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]>120&&pixels[i+1]>75&&pixels[i+2]<70)++yellow;require(yellow>2000,"Native labels absent from panel");
    // Hide/resume must stop rendering, preserve the menu, and reject hidden input.
    worker.visible(false);std::this_thread::sleep_for(std::chrono::milliseconds(150));auto hidden=worker.frame();
    worker.input({true,true,false,true,.1f,.1f});std::this_thread::sleep_for(std::chrono::milliseconds(150));
    require(worker.frame()->serial==hidden->serial,"Hidden menu still rendering");worker.visible(true);advance(worker,5);
    press(1170,701);advance(worker,5);bool started=false;
    for(auto command=worker.command();!command.empty();command=worker.command()){
        std::cout<<"COMMAND "<<command<<'\n';if(command=="level strike_at_karkand gpm_cq 16")started=true;
    }
    require(started,"Native map selection did not request the chosen map");
    worker.loading("strike_at_karkand",.35,false,"Building collision geometry");advance(worker,45);
    worker.escape();advance(worker,3);require(worker.command()=="cancel_load","Loading escape did not cancel");
    worker.loading("",0,false,"");advance(worker,3);
    // Progress and lifecycle events survive focus loss while mouse events do not.
    worker.visible(false);worker.loading("strike_at_karkand",1,true,"Ready");
    std::this_thread::sleep_for(std::chrono::milliseconds(150));worker.visible(true);advance(worker,65);
    for(auto command=worker.command();!command.empty();command=worker.command())require(command.rfind("general ",0)==0,"Early join while waiting for user");
    worker.escape();advance(worker,3);require(worker.command()=="join","Ready escape did not join");
    worker.escape();advance(worker,3);require(worker.command().empty(),"Duplicate join after Escape");
    worker.loading("",0,false,"");worker.session(true);advance(worker,30);
    // Polling the mailbox should remain cheap while Flash runs independently.
    auto begin=Clock::now();for(int i=0;i<10000;++i)worker.frame();auto poll=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
    std::cout<<"PASS native menu worker, login, map command, loading/cancel/reopen/join, hide/resume, GLES panel; yellow="<<yellow<<" frameMs="<<frame->renderMilliseconds<<" 10000pollMs="<<poll<<'\n';
    worker.stop();visual.destroy();eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroySurface(display,surface);eglDestroyContext(display,context);eglTerminate(display);return 0;
}catch(const std::exception& e){std::cerr<<"FAIL native menu worker: "<<e.what()<<'\n';return 1;}
