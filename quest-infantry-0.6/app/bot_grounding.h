#pragma once
#include "encounter.h"
#include "obf2/server/soldier_move.h"
#include "obf2/server/soldier_node.h"
#include <cmath>
#include <optional>

// Physical state belongs to the soldier life. A nav waypoint only supplies movement input.
struct BotGroundBody {
    std::optional<unsigned> life;
    obf2::server::BodyState body;
    obf2::server::SwimState swim;
    // Accumulate in ticks so two 50 ms encounter steps mature three 30 Hz updates.
    double tickFraction=0;
    obf2::Vec3f planarVelocity{},soundVelocity{};
    unsigned ticks=0;

    template<class TickObserver> void advance(Enemy& actor,float elapsed,const obf2::server::PhysicsConstants& physics,
                 const obf2::level::Level& level,const obf2::server::CollisionWorld& collision,TickObserver observe){
        using namespace obf2::server;
        if(life!=actor.lifeId){
            *this={};
            life=actor.lifeId;
            body.position=actor.feet;
            body.acceleration.y=-physics.gravity;
        }
        tickFraction+=double(elapsed)*30.0;
        const int count=static_cast<int>(tickFraction);
        tickFraction-=count;
        for(int i=0;i<count;++i){
            const auto previous=body.position;
            const obf2::Vec3f forward{std::sin(actor.yaw),0,std::cos(actor.yaw)};
            const obf2::Vec3f right{forward.z,0,-forward.x};
            SoldierIntent intent;
            intent.forward=forward;
            intent.right=right;
            const bool moving=actor.requestedMoveSpeed>0;
            intent.wish=soldierMoveDirection(body,moving?1.f:0.f,0.f,forward,right,physics);
            intent.speed=moving?actor.requestedMoveSpeed:physics.runSpeed;
            tickSoldier(body,swim,intent,actor.yaw*57.295779513f,physics,&level,&collision,kTickTime);
            // The floating step suppresses gravity. The soldier still contacts the bed,
            // banks and shore objects during the game's collision pass.
            if(swim.swimming){
                resetSoldierContacts(body,physics);
                soldierVsMeshes(body,previous,physics,collision);
                soldierVsTerrain(body,actor.yaw*57.295779513f,[&](const obf2::Vec3f& point){
                    const auto floor=level.groundContactAt(point);
                    return TerrainSample{floor.height,floor.normal};
                });
                solveSoldierImpulse(body);
                soldierFriction(body,physics);
            }
            const auto delta=body.position-previous;
            // A swimming soldier moves its body directly and keeps no rigid-body velocity.
            soundVelocity=swim.swimming?delta*(1.f/kTickTime):body.velocity;
            const obf2::Vec3f planar{delta.x,0,delta.z};
            planarVelocity=planar*(1.f/kTickTime);
            actor.strideDistance+=obf2::length(planar);
            actor.walkDistance+=obf2::length(delta);
            ++ticks;
            observe(*this);
        }
        actor.feet=body.position;
        actor.horizontalVelocity=planarVelocity;
        actor.speed=obf2::length(planarVelocity);
    }
};
