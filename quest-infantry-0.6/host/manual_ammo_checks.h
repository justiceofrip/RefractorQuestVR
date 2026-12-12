#include <set>

static void checkManualAmmo(const Equipment& kit){
    const unsigned before=checks;
    auto loaded=[&](const char* name){
        WeaponState state;
        state.definition=kit.definition(name);
        state.reset();
        return state;
    };
    for(const char* name:{"usrif_m16a2","uspis_92fs"}){
        auto original=loaded(name);
        require(original.definition.reloadAmount==0 && original.spareMagazines>0,"Missing PC magazine profile");
        require(!original.manualRefill(false),"Full weapon consumed a magazine");
        for(int count:{0,original.definition.capacity/2}){
            auto timed=original,manual=original;
            timed.ammo=manual.ammo=count;
            const int stock=manual.spareMagazines;
            require(timed.advance(0,false,true).reloadStarted,"Native comparison reload did not start");
            for(int i=0;i<600 && timed.reloadRemaining>0;++i)timed.advance(.05f,false,false);
            require(manual.manualRefill(false,count,stock),"Accepted magazine was not committed");
            require(manual.ammo==timed.ammo && manual.spareMagazines==timed.spareMagazines,
                    "Manual magazine refill disagrees with native timed reload");
            require(!manual.manualRefill(false,count,stock),"Retried insertion consumed two magazines");
        }
        original.ammo=0;original.autoReloadEnabled=true;
        require(original.advance(.01f,false,false).reloadStarted,"Button bypass lost ordinary auto reload");
        for(int frame=0;frame<180;++frame){
            auto result=original.advance(.05f,false,true,true,true,true);
            require(!result.reloadStarted && !result.reloadFinished && !original.reloadRemaining,
                    "Owned manual reload ran a native refill timer");
        }
        require(original.ammo==0 && original.spareMagazines==original.definition.startingReserves(),"Cancelled reload consumed stock");
        require(original.manualRefill(false),"Manual retry after cancellation failed");
        require(!original.advance(.05f,true,false,true,true,true).shot,"Incomplete reload allowed a shot");
        require(!original.advance(.05f,true,false,true,true,false).shot,"Held trigger fired immediately on unlock");
        original.advance(.05f,false,false,true,true,false);
        require(original.advance(.05f,true,false,true,true,false).shot,"Fresh trigger press failed after unlock");
        original.ammo=0;original.spareMagazines=0;
        require(!original.manualRefill(false) && original.spareMagazines==0,"Reload created ammunition at zero reserves");
    }
    auto shell=loaded("usrif_remington11-87");
    require(shell.definition.reloadAmount==1 && shell.definition.capacity>2,"Missing PC shell profile");
    shell.ammo=0;shell.spareMagazines=2;
    require(!shell.manualRefill(false),"Shell weapon accepted a magazine permit");
    require(shell.manualRefill(true,0,2) && shell.ammo==1 && shell.spareMagazines==1,"First seated shell did not conserve stock");
    require(!shell.manualRefill(true,0,2),"Retried shell permit changed stock twice");
    shell.advance(.05f,false,false,true,true,true);
    require(shell.ammo==1 && shell.spareMagazines==1,"Idle shell gesture changed stock");
    require(shell.manualRefill(true,1,1) && shell.ammo==2 && shell.spareMagazines==0,"Second independent shell permit failed");
    require(!shell.manualRefill(true,2,0),"Shell weapon accepted an empty supply pouch");
    shell.ammo=shell.definition.capacity-1;shell.spareMagazines=-1;
    require(shell.manualRefill(true) && shell.spareMagazines==-1 && shell.ammo==shell.definition.capacity,
            "Infinite stock count changed or shell overfilled tube");
    require(!shell.manualRefill(true),"Full tube accepted another loose shell");
    auto burst=loaded("usrif_m16a2");burst.fireMode=1;
    require(burst.advance(0,true,false).shot,"Native burst input failed");
    burst.advance(.05f,false,false,true,true,true);
    for(int i=0;i<20;++i)require(!burst.advance(.05f,false,false,true,true,false).shot,"Queued burst survived reload lock");
    require(burst.shots==1,"Cancelled burst consumed ammunition");
    std::set<std::string> compared;
    for(const auto& loadout:kit.kits())for(const auto& item:loadout.slots){
        if(item.empty() || compared.contains(item))continue;
        auto source=loaded(item.c_str());
        const auto& def=source.definition;
        if(def.kind!=ItemKind::Gun && def.kind!=ItemKind::Rocket && def.kind!=ItemKind::Launcher)continue;
        if(def.reloadSeconds<=0 || source.spareMagazines==0)continue;
        require(def.reloadAmount==0 || def.reloadAmount==1,"Imported firearm has an untested refill amount");
        compared.insert(item);
        for(int initial:std::set<int>{0,def.capacity/2}){
            auto timed=source,manual=source;
            timed.ammo=manual.ammo=initial;
            require(timed.advance(0,false,true).reloadStarted,"Installed firearm did not start the scripted reload");
            for(int frame=0;frame<600 && timed.ammo==initial;++frame)timed.advance(.05f,false,false);
            const bool singleRound=def.reloadAmount==1;
            require(!manual.manualRefill(!singleRound),"Installed firearm accepted the wrong insertion type");
            require(manual.manualRefill(singleRound,initial,source.spareMagazines),"Installed firearm rejected a valid insertion");
            require(timed.ammo>initial && timed.ammo==manual.ammo && timed.spareMagazines==manual.spareMagazines,
                    "Installed firearm manual insertion disagrees with its first native timed refill");
        }
    }
    std::cout<<"MANUAL AMMO PASS "<<checks-before<<" assertions, M16A2 and 92FS empty/tactical magazines, "
             <<"Remington one-shell permits, cancellation, button bypass and fire lock; "
             <<compared.size()<<" native firearm quantities:";
    for(const auto& item:compared)std::cout<<" "<<item;
    std::cout<<"\n";
}
