// Feed the production rules the same starting states as BF2's game-mode script.
#include "objective.h"
#include <array>
#include <cmath>
#include <iostream>
using namespace obf2;

int main() {
    char kind;
    int count=0;
    while(std::cin >> kind) {
        bool match=false;
        if(kind=='T') {
            level::GameplayObjects map;
            for(int i=0;i<4;++i) {
                level::ControlPoint cp;
                std::cin >> cp.team >> cp.areaValueTeam1 >> cp.areaValueTeam2;
                cp.id=i;
                cp.position={100,0,100};
                map.controlPoints.push_back(cp);
            }
            RoundRules rules;
            rules.startingTickets[1]=rules.startingTickets[2]=1000000;
            int defenders, attackers, expectedMEC, expectedUS;
            std::cin >> rules.bleedPerMinute[1] >> rules.bleedPerMinute[2] >> rules.finalBleed
                     >> defenders >> attackers >> expectedMEC >> expectedUS;
            std::vector<Enemy> bots(defenders);
            ConquestRound round;
            round.configure(map,rules);
            round.start();
            for(int i=0;i<1000;++i)round.advance(1.f/32,{},attackers>0,bots);
            match=1000000-round.tickets(1)==expectedMEC && 1000000-round.tickets(2)==expectedUS;
        } else if(kind=='F') {
            level::ControlPoint source;
            int mec,us,colour;
            double expected;
            std::cin >> source.team >> source.timeToGetControl >> source.timeToLoseControl
                     >> mec >> us >> expected >> colour;
            CaptureObjective flag;
            flag.configure(source);
            std::vector<Enemy> bots(mec+us);
            for(int i=mec;i<mec+us;++i)bots[i].team=2;
            for(int i=0;i<32;++i)flag.advance(1.f/32,{},false,bots);
            match=std::abs(flag.progress()-expected)<.00001 && flag.flagOwner()==colour;
        }
        if(!std::cin || !match){std::cerr<<"Reference mismatch at case "<<count+1<<" ("<<kind<<")\n";return 1;}
        ++count;
    }
    std::cout<<count<<" reference cases passed\n";
    return count==0;
}
