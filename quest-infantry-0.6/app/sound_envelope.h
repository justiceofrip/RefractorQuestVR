#pragma once
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <utility>
#include <string>

using SoundEnvelope = std::vector<std::pair<float,float>>;
inline SoundEnvelope readSoundEnvelope(std::string text){
 if(text.empty())return {};
 std::replace(text.begin(),text.end(),'/',' ');
 std::istringstream input(text);
 float xmin,xmax,ymin,ymax;int randomized,count;
 if(!(input>>xmin>>xmax>>ymin>>ymax>>randomized>>count)||randomized!=0||count<1||count>1024)
  throw std::runtime_error("Unsupported BF2 sound envelope");
 std::vector<std::pair<float,float>> result;
 for(int i=0;i<count;++i){
  float x,y,spread;
  if(!(input>>x>>y>>spread)||spread!=0||!std::isfinite(x)||!std::isfinite(y)||(!result.empty()&&x<=result.back().first))
   throw std::runtime_error("Invalid BF2 sound envelope");
  result.emplace_back(x,y);
 }
 return result;
}

inline float soundEnvelopeAt(const SoundEnvelope& envelope, float x){
 if(envelope.empty()) return 1.f;
 auto upper=std::lower_bound(envelope.begin(),envelope.end(),x,[](const auto& point,float v){return point.first<v;});
 if(upper==envelope.begin())return upper->second;
 if(upper==envelope.end())return envelope.back().second;
 const auto& previous=*(upper-1);
 return std::lerp(previous.second,upper->second,(x-previous.first)/(upper->first-previous.first));
}
