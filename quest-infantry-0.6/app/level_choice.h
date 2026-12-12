#pragma once
#include <string>
#include <string_view>
struct LevelChoice {
 const char* folder;
 const char* stem;
 const char* archive;
 std::string id()const{
  std::string result(folder);
  for(char& c:result)if(c>='A'&&c<='Z')c=char(c+'a'-'A');
  return result;
 }
};
inline constexpr LevelChoice preparedLevels[]{
#define BF2_LEVEL(folder, stem, archive) {folder, stem, archive},
#include "../levels.inc"
#undef BF2_LEVEL
};
inline constexpr auto& karkand=preparedLevels[0];
inline constexpr auto& sharqi=preparedLevels[1];
inline const LevelChoice* preparedLevel(std::string_view id){
 auto fold=[](char c){return c>='A'&&c<='Z'?char(c+'a'-'A'):c;};
 for(const auto& level:preparedLevels){
  std::string_view folder=level.folder;
  if(id.size()!=folder.size())continue;
  size_t i=0;
  while(i<id.size()&&fold(id[i])==fold(folder[i]))++i;
  if(i==id.size())return &level;
 }
 return nullptr;
}
