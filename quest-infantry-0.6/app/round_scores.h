#pragma once
#include "obf2/core/math.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct Enemy;
class CaptureObjective;

struct RoundStanding {
    int team=0, points=0, teamwork=0, kills=0, deaths=0;
    int revives=0, captures=0, neutralizations=0, assists=0, defenses=0;
    std::string name;
};

// Participant zero is the local player. Bot i keeps participant i+1 for the whole match.
class RoundScores {
public:
    void load(const std::string& file);
    void start(const std::vector<Enemy>& actors,int playerTeam);
    void down(size_t attacker,size_t victim);
    void death(size_t victim);
    void revive(size_t medic,size_t patient);
    void defend(size_t player);
    void observeFlag(const CaptureObjective&,int previousOwner,bool deployed,obf2::Vec3f player,
                     const std::vector<Enemy>& actors,std::uint64_t tick);
    const std::vector<RoundStanding>& standings()const{return rows;}
    std::string menuData()const;
private:
    struct PointEntry {std::vector<std::uint64_t> tick;};
    std::map<int,PointEntry> visits;
    std::vector<RoundStanding> rows;
    std::vector<std::string> names;
    int killPoints=2,revivePoints=2,teamkillPoints=-4,suicidePoints=-2,defendPoints=1;
    int capturePoints=2,captureAssist=1,neutralizePoints=2,neutralizeAssist=1;
    void teamwork(size_t participant,int value);
};
