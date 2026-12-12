#pragma once
#include "level_choice.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <utility>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace installed_maps {
namespace fs=std::filesystem;
using Sizes=std::array<std::uintmax_t,4>;

inline std::array<std::string,4> files(const LevelChoice& level){
 return {std::string(level.stem)+".bfq",std::string(level.stem)+"-visible-templates.txt",
         std::string(level.archive)+"_client.zip",std::string(level.archive)+"_server.zip"};
}

inline std::uintmax_t length(const fs::path& path){
 std::error_code ec;
 if(!fs::is_regular_file(path,ec))return 0;
 const auto result=fs::file_size(path,ec);
 return ec?0:result;
}

inline bool european(std::string_view folder){
 return folder=="OperationSmokeScreen" || folder=="GreatWall" || folder=="Taraba_Quarry";
}

inline bool requiresBooster(std::string_view folder){
 return european(folder) || folder=="OperationHarvest" || folder=="OperationRoadRage" || folder=="Midnight_Sun";
}

// Check the original ZIP end record at its declared offset from EOF. Both level
// archives contain ordinary ZIP32 files; a partial ADB transfer has no valid end record.
inline bool completeZip(const fs::path& path,std::uintmax_t size){
 if(size<22)return false;
 const auto bytes=std::min<std::uintmax_t>(size,65535+22);
 std::vector<unsigned char> tail(bytes);
 std::ifstream in(path,std::ios::binary);
 in.seekg(static_cast<std::streamoff>(size-bytes));
 if(!in.read(reinterpret_cast<char*>(tail.data()),tail.size()))return false;
 for(size_t i=tail.size()-22;;--i){
  auto u16=[&](size_t at){return unsigned(tail[i+at])|(unsigned(tail[i+at+1])<<8);};
  auto u32=[&](size_t at){return std::uint32_t(u16(at))|(std::uint32_t(u16(at+2))<<16);};
  if(u32(0)==0x06054b50u && i+22+u16(20)==tail.size() && u16(4)==0 && u16(6)==0 &&
     u16(8)>0 && u16(8)==u16(10) && std::uint64_t(u32(12))+u32(16)==size-bytes+i)return true;
  if(i==0)break;
 }
 return false;
}

// Walk the lengths in an older, uncatalogued BFQ without decoding textures or
// allocating map geometry. Its final grass groups have no sentinel or checksum.
class SceneReader {
 std::ifstream stream;
 const std::uint64_t size;
 std::uint64_t at=0,bufferStart=0;
 std::size_t buffered=0;
 std::array<char,8192> buffer{};
 bool valid=true;
public:
 SceneReader(const fs::path& path,std::uint64_t bytes):stream(path,std::ios::binary),size(bytes){}
 std::uint32_t count(std::uint32_t limit=0xffffffffu){
  if(!valid || size-at<4){valid=false;return 0;}
  if(at-bufferStart+4>buffered){
   bufferStart=at;
   buffered=std::size_t(std::min<std::uint64_t>(buffer.size(),size-at));
   stream.seekg(static_cast<std::streamoff>(at));
   if(!stream.read(buffer.data(),buffered)){valid=false;return 0;}
  }
  std::uint32_t value;
  std::memcpy(&value,buffer.data()+std::size_t(at-bufferStart),sizeof(value));
  at+=4;
  if(value>limit){valid=false;return 0;}
  return value;
 }
 void skip(std::uint64_t bytes){
  if(!valid || bytes>size-at){valid=false;return;}
  at+=bytes;
 }
 void array(unsigned stride){skip(std::uint64_t(count())*stride);}
 void text(){skip(count(256));}
 bool finished()const{return valid && at==size;}
};

inline bool completeScene(const fs::path& path,std::uint64_t size,bool legacy){
 SceneReader src(path,size);
 if(src.count()!=0x31514642u)return false; // BFQ1 in little-endian order
 const unsigned version=src.count();
 if(version<7 || version>17)return false;
 const unsigned textures=src.count(512),models=src.count(2048),side=src.count(2049);
 if(textures==0 || models==0 || side<2)return false;
 if(!legacy)return true;
 src.skip(48+std::uint64_t(side)*side*4+296); // terrain, environmental settings
 src.array(4);
 for(unsigned i=0;i<textures;++i)src.array(1);
 for(unsigned i=0;i<models;++i){
  const auto flags=src.count(version>=16?3:1);src.array(80);src.array(4);src.array(52);
  if(flags&2)src.array(1);
 }
 src.array(100);src.array(204); // placed objects and particle emitters
 const unsigned vehicles=src.count(1024);
 for(unsigned i=0;i<vehicles;++i){src.text();src.skip(16);}
 if(version>=8){
  const unsigned rotors=src.count(2048);
  for(unsigned i=0;i<rotors;++i){src.text();src.text();src.skip(124);}
 }
 if(version==9 || (version>=10 && src.count(1))){src.skip(48);src.array(8);}
 if(version>=10)src.array(20);
 if(version>=11)src.array(332); // stationary radial particle planes
 if(version>=12){
  const unsigned meshes=src.count(1024);
  for(unsigned i=0;i<meshes;++i){src.array(20);src.array(4);}
  src.array(224);
 }
 if(version>=13)src.array(88);
 if(version>=14)src.array(40);
 if(version>=15){src.skip(12);src.array(36);}
 if(version>=17)src.array(24);
 src.skip(24);
 for(int i=0;i<9;++i)src.array(1); // water environment map and bump frames
 src.skip(20);src.array(1);
 const unsigned species=src.count(256);
 if(!species)return false;
 for(unsigned i=0;i<species;++i){src.skip(4);src.array(24);src.array(2);}
 const unsigned groups=src.count(300000);
 for(unsigned i=0;i<groups;++i){src.skip(12);src.array(24);}
 return src.finished();
}

inline bool coverage(const fs::path& path,const LevelChoice& level){
 std::ifstream in(path,std::ios::binary);
 std::string header,first;
 if(!std::getline(in,header))return false;
 if(!header.empty() && header.back()=='\r')header.pop_back();
 if(header!=std::string("BF2QUEST_MAP_COVERAGE 1 ")+level.folder || !std::getline(in,first) || first.empty())return false;
 in.clear();in.seekg(-1,std::ios::end);return in.get()=='\n';
}

class Inventory {
 fs::path directory;
 bool catalogued=false;
 std::array<std::optional<Sizes>,std::size(preparedLevels)> rows{};
public:
 explicit Inventory(fs::path base):directory(std::move(base)){
  const fs::path path=directory/"installed-maps.txt";
  std::error_code error;
  if(!fs::exists(path,error) && !error)return;
  catalogued=true; // Also fail closed if the catalog itself is unreadable.
  std::ifstream in(path,std::ios::binary);
  std::array<bool,std::size(preparedLevels)> seen{};
  std::string line;
  while(std::getline(in,line)){
   if(!line.empty() && line.back()=='\r')line.pop_back();
   auto tab=line.find('\t');
   if(tab==std::string::npos)continue;
   const auto name=std::string_view(line).substr(0,tab);
   const auto* level=preparedLevel(name);
   if(!level || name!=level->folder)continue;
   const auto index=size_t(level-preparedLevels);
   if(seen[index]){rows[index].reset();continue;}
   seen[index]=true;
   Sizes sizes{};
   bool valid=true;
   for(size_t i=0;i<sizes.size();++i){
    const auto start=tab+1;tab=line.find('\t',start);
    if((i+1==sizes.size())!=(tab==std::string::npos)){valid=false;break;}
    const auto* first=line.data()+start;
    const auto* last=tab==std::string::npos?line.data()+line.size():line.data()+tab;
    const auto result=std::from_chars(first,last,sizes[i]);
    if(result.ec!=std::errc{} || result.ptr!=last || !sizes[i]){valid=false;break;}
   }
   if(valid)rows[index]=sizes;
  }
 }
 bool available(const LevelChoice& level)const{
  const auto* canonical=preparedLevel(level.folder);
  if(!canonical)return false;
  const auto& row=rows[size_t(canonical-preparedLevels)];
  if(catalogued && !row)return false;
  if(requiresBooster(level.folder)){
   const auto path=directory/"Booster_server.zip";
   if(!completeZip(path,length(path)))return false;
  }
  if(european(level.folder)){
   for(const auto name:{"eu-equipment.bfq","eu-equipment-models.txt","eu-held-poses.bfh","eu-medic.bqa","eu-medic.hitposes"})
    if(!length(directory/name))return false;
  }
  const auto names=files(level);
  Sizes actual;
  for(size_t i=0;i<names.size();++i){
   actual[i]=length(directory/names[i]);
   if(!actual[i] || (row && actual[i]!=(*row)[i]))return false;
  }
  return completeScene(directory/names[0],actual[0],!catalogued) && coverage(directory/names[1],level) &&
         completeZip(directory/names[2],actual[2]) && completeZip(directory/names[3],actual[3]);
 }
};
} // namespace installed_maps
