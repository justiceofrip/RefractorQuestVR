#include "objective.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
using namespace obf2;
void CaptureObjective::configure(const level::ControlPoint& point){
    const bool invalidRadius=point.radius<0 || (!point.unableToChangeTeam && point.radius==0);
    const bool invalidTime=!point.unableToChangeTeam && (point.timeToGetControl<=0 || point.timeToLoseControl<=0);
    if(invalidRadius || invalidTime || !std::isfinite(point.radius) || !std::isfinite(point.timeToGetControl) ||
       !std::isfinite(point.timeToLoseControl) || point.team<0 || point.team>2)
        throw std::runtime_error("Invalid capture objective "+point.nameKey);
    source=point;reset();
}
void CaptureObjective::reset(){team=flagTeam=source.team;flagHeight=team?1.f:0.f;us=mec=0;}
bool CaptureObjective::inside(Vec3f p)const{auto d=p-source.position;return d.x*d.x+d.z*d.z<=source.radius*source.radius;}
void CaptureObjective::advance(float dt,Vec3f playerFeet,bool alive,const std::vector<Enemy>& actors,int playerTeam){
    if(!std::isfinite(dt)||dt<=0)return;dt=std::min(dt,.05f);
    us=0;mec=0;
    if(alive&&inside(playerFeet)){if(playerTeam==1)++mec;else ++us;}
    for(const auto& e:actors)if(e.health>0&&inside(e.feet)){if(e.team==2)++us;else ++mec;}
    if(source.unableToChangeTeam)return;
    int advantage=us-mec,attacker=advantage>0?2:advantage<0?1:0;
    if(source.onlyTakeableByTeam&&source.onlyTakeableByTeam!=attacker)return;
    float weight=0,seconds=source.timeToLoseControl;
    if(!us&&!mec)weight=team?.5f:-.5f;
    else if(flagTeam==attacker||(flagHeight<=0&&team==0)){weight=float(std::abs(advantage));seconds=source.timeToGetControl;}
    else weight=-float(std::abs(advantage));
    if(flagHeight<=0)flagTeam=attacker;
    flagHeight=std::clamp(flagHeight+weight*dt/seconds,0.f,1.f);
    if(flagHeight==0&&team!=0)team=0;
    else if(flagHeight==1&&team==0)team=flagTeam;
}

#include <fstream>
#include <sstream>
RoundRules RoundRules::load(FileSystem& files,const std::string& settingsFile,const std::string& levelName){
    RoundRules rules;
    auto init=files.read("Levels/"+levelName+"/Init.con");
    if(!init)throw std::runtime_error("Map rules missing");
    std::istringstream map(std::string(reinterpret_cast<const char*>(init->data()),init->size()));
    std::ifstream profile(settingsFile);
    int ratio=0;
    std::string line,key;
    while(std::getline(profile,line)){
        std::istringstream row(line);row>>key;
        if(key=="nav.radius")row>>rules.navRadius;
        if(key=="nav.headClearance")row>>rules.navHeight;
        if(key=="nav.allowedHeightDiff")row>>rules.navAllowedHeightDiff;
        if(key=="nav.maxSlope")row>>rules.navSlope;
        if(key=="sv.ticketRatio")row>>ratio;
        if(key=="sv.spawnTime")row>>rules.spawnSeconds;
        if(key=="sv.manDownTime")row>>rules.manDownSeconds;
    }
    if(!(rules.navRadius>0 && rules.navHeight>=2*rules.navRadius && std::isfinite(rules.navHeight) &&
         rules.navAllowedHeightDiff>0 && std::isfinite(rules.navAllowedHeightDiff) && rules.navSlope>0 && rules.navSlope<90))
        throw std::runtime_error("Invalid imported infantry navigation settings");
    if(ratio<=0 || ratio>1000 || rules.spawnSeconds<=0 || rules.manDownSeconds<=0)
        throw std::runtime_error("Invalid imported round settings");
    auto lower=[](std::string s){for(char& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;};
    int fallbackTickets[3]{};
    while(std::getline(map,line)){
        std::istringstream row(line);row>>key;
        const std::string lkey=lower(key);
        int size,team,tickets;double rate;
        if(lkey=="gamelogic.setdefaultnumberofticketsex" && row>>size>>team>>tickets && (team==1||team==2)){
            if(size==16)rules.startingTickets[team]=tickets*ratio/100;
            else if(fallbackTickets[team]<=0)fallbackTickets[team]=tickets*ratio/100;
        }
        if(lkey=="gamelogic.setdefaultnumberoftickets" && row>>team>>tickets && (team==1||team==2)){
            if(fallbackTickets[team]<=0)fallbackTickets[team]=tickets*ratio/100;
        }
        if(lkey=="gamelogic.setticketlosspermin" && row>>team>>rate && (team==1||team==2))rules.bleedPerMinute[team]=rate;
        if(lkey=="gamelogic.setticketlossatendpermin")row>>rules.finalBleed;
    }
    for(int team:{1,2})if(rules.startingTickets[team]<=0 && fallbackTickets[team]>0)rules.startingTickets[team]=fallbackTickets[team];
    if(rules.startingTickets[1]<=0 || rules.startingTickets[2]<=0 || rules.finalBleed<=0 || rules.bleedPerMinute[1]<=0 || rules.bleedPerMinute[2]<=0)
        throw std::runtime_error("Incomplete map ticket rules");
    return rules;
}
void ConquestRound::configure(const level::GameplayObjects& gameplay,RoundRules settings){
    rules=settings;points.clear();
    for(const auto& source:gameplay.controlPoints){points.emplace_back();points.back().configure(source);}
    if(points.empty())throw std::runtime_error("Round has no flags");
}
void ConquestRound::start(){
    for(auto& cp:points)cp.reset();
    for(int team:{1,2}){remaining[team]=rules.startingTickets[team];fraction[team]=lossPerSecond[team]=0;finalisedDeath[team]=false;}
    clockTick=0;refreshRates=true;
    spawnWait=downWait=0;deathPending=false;winningTeam=0;active=true;
}
int ConquestRound::owner(int id)const{
    for(const auto& cp:points)if(cp.definition().id==id)return cp.owner();
    return 0;
}
int ConquestRound::owned(int team)const{
    return int(std::count_if(points.begin(),points.end(),[&](auto& p){return p.owner()==team;}));
}
int ConquestRound::spawnSecondsLeft()const{return int(std::ceil(std::max(spawnWait,downWait)));}
void ConquestRound::lose(int team,int count){
    if(winningTeam || !active || count<=0)return;
    remaining[team]=std::max(0,remaining[team]-count);
    if(remaining[team]==0)winningTeam=3-team;
}
void ConquestRound::death(int team){
    if(!active || winningTeam || (team!=1 && team!=2))return;
    lose(team,1);
    finalisedDeath[team]=true;
}
void ConquestRound::playerDown(){
    if(deathPending || winningTeam)return;
    deathPending=true;spawnWait=rules.spawnSeconds;downWait=rules.manDownSeconds;
}
void ConquestRound::voluntaryDeath(int playerTeam){
    if(!active || winningTeam || deathPending)return;
    death(playerTeam==1?1:2);spawnWait=rules.spawnSeconds;downWait=0;
}
bool ConquestRound::playerRevived(){
    if(!playerRecoverable())return false;
    deathPending=false;spawnWait=downWait=0;
    return true;
}
void ConquestRound::advance(float dt,Vec3f feet,bool deployed,const std::vector<Enemy>& actors,RoundScores* scores,int playerTeam){
    const int pTeam=(playerTeam==1)?1:2;
    if(!active || winningTeam || !std::isfinite(dt) || dt<=0)return;
    ++clockTick;
    spawnWait=std::max(0.,spawnWait-dt);downWait=std::max(0.,downWait-dt);
    if(deathPending && downWait<=1e-6){downWait=0;deathPending=false;death(pTeam);if(scores)scores->death(0);}
    if(winningTeam)return;
    double area[3]{};
    for(auto& cp:points){
        int previous=cp.owner();
        cp.advance(dt,feet,deployed,actors,pTeam);
        int team=cp.owner();
        if(scores)scores->observeFlag(cp,previous,deployed,feet,actors,clockTick);
        if(previous!=team){
            refreshRates=true;
            if(team)lose(3-team,cp.definition().enemyTicketLossWhenCaptured);
        }
        if(team)area[team]+=team==1?cp.definition().areaValueTeam1:cp.definition().areaValueTeam2;
    }
    // gpm_cq updates the rates on a change of ownership or the last finalised
    // death. A soldier going critically wounded does not by itself change them.
    bool living[3]{false,false,false};
    living[pTeam]=deployed;
    for(const auto& actor:actors)
        if(actor.health>0 && (actor.team==1 || actor.team==2))living[actor.team]=true;
    for(int team:{1,2}){
        if(finalisedDeath[team] && !living[team])refreshRates=true;
        finalisedDeath[team]=false;
    }
    if(refreshRates){
        for(int team:{1,2}){
            const int enemy=3-team;
            lossPerSecond[team]=area[enemy]>=100 && area[enemy]>area[team]
                ?rules.bleedPerMinute[team]/60.*(area[enemy]-area[team])/100.:0.;
            if(!owned(team) && !living[team]){
                lossPerSecond[team]=rules.finalBleed/60.;
                lossPerSecond[enemy]=0;
                break;
            }
        }
        refreshRates=false;
    }
    for(int team:{1,2}){
        fraction[team]+=lossPerSecond[team]*dt;
        int whole=int(fraction[team]);fraction[team]-=whole;lose(team,whole);
    }
}
