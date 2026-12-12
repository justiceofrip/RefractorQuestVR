#pragma once
#include "obf2/conscript/interpreter.h"
#include "obf2/vfs/filesystem.h"
#include <map>
#include <stdexcept>

struct GroundMaterials {
    // BF2's Material constructor defaults. IDs without an entry in the registry
    // use material zero. If that entry is also absent, the manager returns 1.
    struct Surface {
        float friction=1.f, elasticity=0.f, resistance=.01f;
    };
    std::map<int,Surface> surfaces;

    void load(const std::filesystem::path& directory) {
        obf2::FileSystem files;
        files.mountDirectory(directory);
        std::map<int,Surface> loaded;
        Surface* active=nullptr;
        obf2::con::Interpreter reader(files,[&](const obf2::con::Command& cmd) {
            if(cmd.lowerPath=="material.active"){
                auto id=cmd.argInt(0);
                active=id?&loaded[*id]:nullptr;
                return;
            }
            if(!active)return;
            if(auto value=cmd.argFloat(0)){
                if(cmd.lowerPath=="material.friction")active->friction=*value;
                if(cmd.lowerPath=="material.elasticity")active->elasticity=*value;
                if(cmd.lowerPath=="material.resistance")active->resistance=*value;
            }
        });
        if(!reader.runFile("materialManagerDefine.con"))
            throw std::runtime_error("Missing original material friction table");
        surfaces.swap(loaded);
    }
    float meanElasticity(int a,int b) const {return meanProperty(a,b,&Surface::elasticity);}
    float meanResistance(int a,int b) const {return meanProperty(a,b,&Surface::resistance);}
    float mean(int a,int b) const {return meanProperty(a,b,&Surface::friction);}

private:
    float meanProperty(int a,int b,float Surface::*member) const {
        auto value=[&](int id){
            auto entry=surfaces.find(id);
            if(entry==surfaces.end())entry=surfaces.find(0);
            return entry==surfaces.end()?1.f:entry->second.*member;
        };
        return .5f*(value(a)+value(b));
    }
};
