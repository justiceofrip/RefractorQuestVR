#include "round_scores.h"
#include "objective.h"
#include <algorithm>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

void RoundScores::load(const std::string& path) {
    std::ifstream input(path);
    if(!input)throw std::runtime_error("Missing native scoring and bot roster");
    std::map<std::string,int*> scoring{
        {"SCORE_KILL",&killPoints},{"SCORE_REVIVE",&revivePoints},{"SCORE_TEAMKILL",&teamkillPoints},
        {"SCORE_SUICIDE",&suicidePoints},{"SCORE_DEFEND",&defendPoints},{"SCORE_CAPTURE",&capturePoints},
        {"SCORE_CAPTUREASSIST",&captureAssist},{"SCORE_NEUTRALIZE",&neutralizePoints},
        {"SCORE_NEUTRALIZEASSIST",&neutralizeAssist}};
    std::string line;
    names.clear();
    while(std::getline(input,line)){
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(line.starts_with("bot ")){
            auto name=line.substr(4);
            if(!name.empty() && name.find_first_of("\r\n\t")==std::string::npos)names.push_back(name);
            continue;
        }
        std::istringstream fields(line);
        std::string key;
        int value;
        if(fields>>key>>value){
            if(auto it=scoring.find(key);it!=scoring.end()){*it->second=value;scoring.erase(it);}
        }
    }
    if(!scoring.empty() || names.size()<15)throw std::runtime_error("Incomplete native scoring or roster");
}

void RoundScores::start(const std::vector<Enemy>& actors,int team){
    visits.clear();
    rows.assign(actors.size()+1,{});
    rows.front().team=team;
    for(size_t i=0;i<actors.size();++i){
        rows[i+1].team=actors[i].team;
        if(i<names.size())rows[i+1].name=names[i];
    }
}

void RoundScores::teamwork(size_t participant,int value){
    auto& row=rows.at(participant);
    row.points+=value;
    row.teamwork+=value;
}
void RoundScores::down(size_t attacker,size_t victim){
    if(attacker==victim){teamwork(attacker,suicidePoints);return;}
    auto& row=rows.at(attacker);
    if(row.team==rows.at(victim).team){teamwork(attacker,teamkillPoints);return;}
    ++row.kills;
    row.points+=killPoints;
}
void RoundScores::death(size_t victim){++rows.at(victim).deaths;}
void RoundScores::revive(size_t medic,size_t patient){
    if(medic==patient || rows.at(medic).team!=rows.at(patient).team)return;
    ++rows[medic].revives;
    teamwork(medic,revivePoints);
}
void RoundScores::defend(size_t participant){
    ++rows.at(participant).defenses;
    teamwork(participant,defendPoints);
}
void RoundScores::observeFlag(const CaptureObjective& cp,int previous,bool deployed,obf2::Vec3f player,
                             const std::vector<Enemy>& actors,std::uint64_t tick){
    if(cp.definition().unableToChangeTeam || rows.empty())return;
    auto& entered=visits[cp.definition().id].tick;
    if(entered.size()!=rows.size())entered.assign(rows.size(),0);
    const bool changed=cp.owner()!=previous;
    const int side=cp.owner()?cp.owner():3-previous;
    auto earliest=std::numeric_limits<std::uint64_t>::max();
    for(size_t i=0;i<rows.size();++i){
        bool present=i==0 ? deployed && cp.inside(player)
                          : actors[i-1].health>0 && cp.inside(actors[i-1].feet);
        if(!present)entered[i]=0;
        else if(!entered[i])entered[i]=tick;
        if(changed && entered[i] && rows[i].team==side)earliest=std::min(earliest,entered[i]);
    }
    if(!changed)return;
    for(size_t i=0;i<rows.size();++i){
        if(!entered[i] || rows[i].team!=side)continue;
        if(entered[i]==earliest){
            if(cp.owner())++rows[i].captures;
            else ++rows[i].neutralizations;
            teamwork(i,cp.owner()?capturePoints:neutralizePoints);
        }else{
            ++rows[i].assists;
            teamwork(i,cp.owner()?captureAssist:neutralizeAssist);
        }
    }
}

std::string RoundScores::menuData()const{
    // The AVM1 worker copies this immutable snapshot before the world is reset.
    // Names from BotNames.ai occupy the last field. The movie resolves the local profile.
    std::ostringstream out;
    for(size_t i=0;i<rows.size();++i){
        const auto& r=rows[i];
        out<<i<<'\t'<<r.team<<'\t'<<r.points<<'\t'<<r.teamwork<<'\t'<<r.kills<<'\t'<<r.deaths<<'\t'
           <<r.revives<<'\t'<<r.captures<<'\t'<<r.neutralizations<<'\t'<<r.assists<<'\t'<<r.defenses<<'\t'<<r.name<<'\n';
    }
    return out.str();
}
