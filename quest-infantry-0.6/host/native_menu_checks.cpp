#include "native_menu.h"
#include <fstream>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <cstdio>
#include <deque>
int main(int argc,char** argv){try{
    if(argc<4)throw std::runtime_error("Usage: native_menu_checks assets writable script");
    auto began=std::chrono::steady_clock::now();NativeMenu menu;menu.open(argv[1],argv[2]);
    std::ifstream script(argv[3]);if(!script)throw std::runtime_error("Menu input script missing");
    std::string line;unsigned rendered=0;MenuClick pointer;pointer.update(true,.5,.5,0);
    std::deque<std::string> hostCommands,soundCommands;
    std::optional<double> musicVolume,effectsVolume;
    while(std::getline(script,line)){
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||line[0]=='#')continue;
        std::istringstream in(line);std::string command;in>>command;
        if(command=="frames"){int frames=0;in>>frames;for(int i=0;i<frames;i++){menu.step();menu.render();}}
        else if(command=="click"){float x=0,y=0;in>>x>>y;menu.input(pointer.update(true,x/1280,y/720,0));menu.input(pointer.update(true,x/1280,y/720,1));menu.step();menu.input(pointer.update(true,x/1280,y/720,0));menu.step();}
        else if(command=="pointer"){float x=0,y=0,trigger=0;in>>x>>y>>trigger;menu.input(pointer.update(true,x/1280,y/720,trigger));menu.step();}
        else if(command=="expect_music" || command=="expect_effects"){
            double expected;in>>expected;
            auto actual=command=="expect_music"?musicVolume:effectsVolume;
            if(!actual || std::abs(expected-*actual)>.011)throw std::runtime_error(command+" got "+(actual?std::to_string(*actual):"no value"));
            std::printf("VOLUME VERIFIED %s %.3f\n",command.c_str(),*actual);
        }
        else if(command=="expect_command"||command=="expect_prefix"){
            std::string expected;std::getline(in>>std::ws,expected);
            if(hostCommands.empty()||(command=="expect_command"?hostCommands.front()!=expected:hostCommands.front().rfind(expected,0)!=0))throw std::runtime_error("Expected host command '"+expected+"', got '"+(hostCommands.empty()?"<none>":hostCommands.front())+"'");
            hostCommands.pop_front();std::printf("COMMAND VERIFIED %s\n",expected.c_str());
        }
        else if(command=="expect_no_command"){
            if(!hostCommands.empty())throw std::runtime_error("Unexpected host command '"+hostCommands.front()+"'");
        }
        else if(command=="expect_sound"){
            std::string expected;in>>expected;
            if(soundCommands.empty() || soundCommands.front()!=expected)throw std::runtime_error("Expected menu sound "+expected);
            soundCommands.pop_front();std::printf("SOUND VERIFIED %s\n",expected.c_str());
        }
        else if(command=="clear_commands"){hostCommands.clear();soundCommands.clear();}
        else if(command=="expect_profile"){
            std::string key;double low=0,high=0;in>>key>>low>>high;std::ifstream profile(std::filesystem::path(argv[2])/"menu-profile/Profiles/0001/General.con");
            std::string saved;bool found=false;while(std::getline(profile,saved)){std::istringstream row(saved);std::string name;double value;row>>name>>value;if(name=="GeneralSettings.set"+key){found=value>=low&&value<=high;break;}}
            if(!found)throw std::runtime_error("Native widget did not persist expected "+key);std::printf("PROFILE VERIFIED %s\n",key.c_str());
        }
        else if(command=="expect_video"){
            std::string key,value;in>>key>>value;std::ifstream profile(std::filesystem::path(argv[2])/"menu-profile/Profiles/0001/Video.con");
            bool found=false;std::string saved;while(std::getline(profile,saved)){std::istringstream row(saved);std::string k,v;row>>k>>v;if(k=="VideoSettings.set"+key)found=v==value;}
            if(!found)throw std::runtime_error("Video widget failed to persist "+key+" "+value);std::printf("PROFILE VERIFIED video %s %s\n",key.c_str(),value.c_str());
        }
        else if(command=="key"){int key=0;in>>key;menu.key(static_cast<obf2::flash::Movie::Key>(key),true);menu.key(static_cast<obf2::flash::Movie::Key>(key),false);}
        else if(command=="text"){std::string value;std::getline(in>>std::ws,value);for(unsigned char c:value)menu.text(c);}
        else if(command=="session"){int active=0;in>>active;std::string message;std::getline(in>>std::ws,message);menu.session(active!=0,message);}
        else if(command=="result"){int winner,mec,us;in>>winner>>mec>>us;menu.loading("strike_at_karkand",1,true,"",winner,mec,us);}
        else if(command=="load"){std::string path,stage;double progress=0;int ready=0;in>>path>>progress>>ready;std::getline(in>>std::ws,stage);menu.loading(path=="-"?"":path,progress,ready!=0,stage);}
        else if(command=="capture"){
            std::string name;in>>name;if(name.empty()||name.find('/')!=std::string::npos||name.find('\\')!=std::string::npos)throw std::runtime_error("Invalid capture name");
            const auto& image=menu.render();if(image.size()!=size_t(menu.width())*menu.height()*4)throw std::runtime_error("Menu RGBA size");
            size_t painted=0;for(size_t i=3;i<image.size();i+=4)if(image[i]>0)painted++;
            if(painted<1000)throw std::runtime_error("Original menu frame is empty");
            std::ofstream out(std::filesystem::path(argv[2])/(name+".rgba"),std::ios::binary);out.write(reinterpret_cast<const char*>(image.data()),image.size());
            if(!out)throw std::runtime_error("Menu capture write");++rendered;
            std::printf("CAPTURE %s %ux%u painted=%zu\n",name.c_str(),menu.width(),menu.height(),painted);
        }else throw std::runtime_error("Unknown script command "+command);
        for(auto host=menu.command();!host.empty();host=menu.command()){
            std::printf("NATIVE COMMAND %s\n",host.c_str());
            if(host.starts_with("menu_sound "))soundCommands.push_back(host.substr(11));
            else if(host.starts_with("music_volume "))musicVolume=std::stod(host.substr(13));
            else if(host.starts_with("effects_volume "))effectsVolume=std::stod(host.substr(15));
            else hostCommands.push_back(std::move(host));
        }
    }
    if(!rendered)throw std::runtime_error("No menu frame verified");
    std::printf("PASS original BF2 Flash menu %u captures in %.2fs\n",rendered,std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count());return 0;
}catch(const std::exception& e){std::fprintf(stderr,"FAIL original menu: %s\n",e.what());return 1;}}
