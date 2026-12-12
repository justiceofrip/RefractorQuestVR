#pragma once
#include "obf2/level/gameplay.h"
#include "encounter.h"

// Capture state for one authored BF2 control point.
class CaptureObjective {
public:
    void configure(const obf2::level::ControlPoint& source);
    void reset();
    void advance(float elapsed,obf2::Vec3f playerFeet,bool playerAlive,const std::vector<Enemy>& enemies,int playerTeam=2);
    const obf2::level::ControlPoint& definition()const{return source;}
    int owner()const{return team;}
    int flagOwner()const{return flagTeam;}
    float progress()const{return flagHeight;}
    int occupants(int side)const{return side==2?us:mec;}
    bool contested()const{return us>0&&mec>0;}
    bool inside(obf2::Vec3f feet)const;
    bool captured()const{return team==2&&flagHeight>=1;}
private:
    obf2::level::ControlPoint source;
    int team=1,flagTeam=1,us=0,mec=0;
    float flagHeight=1;
};

struct RoundRules {
    int startingTickets[3]{};
    double bleedPerMinute[3]{}, finalBleed=0;
    float spawnSeconds=0, manDownSeconds=0;
    // Stock BF2 AI/AIPathfinding.ai values for installations prepared before navigation settings were packed.
    float navRadius=.25f,navHeight=1.9f,navAllowedHeightDiff=2.5f,navSlope=30.f;
    static RoundRules load(obf2::FileSystem& files,const std::string& settingsFile,const std::string& levelName="Strike_at_Karkand");
};

class ConquestRound {
public:
    void configure(const obf2::level::GameplayObjects& gameplay,RoundRules settings);
    void start();
    void stop(){active=false;winningTeam=0;}
    void advance(float dt,obf2::Vec3f feet,bool deployed,const std::vector<Enemy>& actors,RoundScores* scores=nullptr,int playerTeam=2);
    void death(int team);
    void playerDown();
    float reviveTimeLeft()const{return deathPending?float(downWait):0.f;}
    bool playerRecoverable()const{return active && winningTeam==0 && deathPending;}
    bool playerRevived();
    void voluntaryDeath(int playerTeam=2);
    int tickets(int team)const{return remaining[team];}
    int owner(int id)const;
    int owned(int team)const;
    const std::vector<CaptureObjective>& flags()const{return points;}
    const RoundRules& settings()const{return rules;}
    int winner()const{return winningTeam;}
    int spawnSecondsLeft()const;
    bool running()const{return active;}
private:
    std::vector<CaptureObjective> points;
    RoundRules rules;
    int remaining[3]{},winningTeam=0;
    double fraction[3]{},lossPerSecond[3]{},spawnWait=0,downWait=0;
    std::uint64_t clockTick=0;
    bool refreshRates=false, finalisedDeath[3]{};
    bool active=false,deathPending=false;
    void lose(int team,int count);
};
