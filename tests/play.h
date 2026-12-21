#pragma once
#include "actors.h"
#include "hud.h"
#include "sound.h"
#include <cstdlib>

// The same start, pause, restart and combat state transitions are used in the
// interactive loop and the deterministic local integration run.
struct Match {
    t7::Solo game;
    Screen screen=Screen::ready;
    bool explore=false;
    Match(t7::Walker& player,const t7::World& w,const t7::Retail& assets):game(player,w,assets){}
    void start(){
        if(screen!=Screen::paused) game.reset();
        screen=Screen::playing;
    }
    void pause(){if(screen==Screen::playing)screen=Screen::paused;}
    void update(float dt,t7::Input in) {
        if(screen==Screen::playing)game.advance(dt,in);
        if(!game.health)screen=Screen::dead;
    }
};
inline void soloTest(Display& display,t7::Scene& scene,Match& match,t7::Actors& actors,Hud& hud,int bank,int level) {
    auto& game=match.game;
    Sound sound(SDL_GetCurrentAudioDriver()!=nullptr ||
                (getenv("SDL_AUDIODRIVER") && string_view(getenv("SDL_AUDIODRIVER"))=="dummy"),bank,level);
    auto check=[](bool valid,const char* why){if(!valid)throw runtime_error(why);};
    constexpr int w=1280,h=720;
    auto draw=[&](string name){
        actors.draw(scene,game,w,h);
        hud.draw(game,match.screen,w,h);
        auto pixels=readback(w,h);
        if(const char* dir=getenv("BO3Z_SOLO_CAPTURE")) {
            fs::create_directories(dir);
            save((fs::path(dir)/(name+".png")).string(),pixels,w,h);
        }
        SDL_GL_SwapWindow(display.window);
        return pixels;
    };
    cout<<"Navigation "<<game.nodes()<<" cells, "<<game.entryPoints().size()<<" alley entrances"<<endl;
    auto title=draw("ready");
    match.start();
    auto spawn=draw("spawn");
    auto approachQuest=[&](t7::Vec p,bool key) {
        for(int tick=0;tick<240;++tick) {
            auto eye=game.camera.eye;
            float x=p[0]-eye[0],y=p[1]-eye[1];
            game.camera.yaw=atan2(y,x);game.camera.pitch=atan2(p[2]-eye[2],hypot(x,y));
            if(key?game.nearKey():game.basin()>=0)return;
            match.update(1.f/60,{.forward=1});
        }
        throw runtime_error("Quest target unreachable");
    };
    auto nearest=*min_element(game.map.basins.begin(),game.map.basins.end(),[&](auto a,auto b){
        auto eye=game.camera.eye;
        return hypot(a[0]-eye[0],a[1]-eye[1])<hypot(b[0]-eye[0],b[1]-eye[1]);
    });
    nearest[2]+=39;
    approachQuest(nearest,false);draw("basin");
    auto human=game.player.feet();
    match.update(1.f/60,{.interact=true});
    check(game.beast && game.scripts.beastCharges==2,"Basin did not transform player");
    for(int i=0;i<95;i++)match.update(1.f/60,{});
    draw("beast");
    match.pause();
    float mana=game.scripts.mana;
    for(int i=0;i<60;i++)match.update(1.f/60,{.interact=true});
    check(game.beast && game.scripts.mana==mana,"Beast time advanced while paused");
    match.start();
    approachQuest(game.map.crateTrigger,true);
    draw("crate");
    match.update(1.f/60,{.fire=true});
    for(int i=0;i<55;i++)match.update(1.f/60,{});
    check(!game.crateBroken && game.mag==8,"Ranged shot broke melee lock or used ammunition");
    match.update(1.f/60,{.melee=true});
    check(game.crateBroken && !game.hasKey && !game.nearKey(),"Beast-only melee failed");
    for(int i=0;i<10;i++)match.update(1.f/60,{});
    draw("smash");
    sound.play(game);
    match.update(1.f/60,{.interact=true});
    check(!game.beast && game.basin()<0 && game.player.feet()==human,"Incorrect Beast return");
    approachQuest(game.map.keyPos,true);
    draw("key");
    match.update(1.f/60,{.interact=true});
    cout<<"Quest pickup "<<game.hasKey<<" HP "<<game.health<<endl;
    check(game.hasKey && !game.nearKey() && game.health>0,"Summoning Key pickup failed");
    draw("key-taken");
    match.start();
    check(!game.hasKey && !game.crateBroken && game.scripts.beastCharges==3,"Quest state survived reset");
    cout<<"PASS basin, Beast mana, melee lock, human return and Summoning Key"<<endl;
    // Practice opens the gate. Walk from Junction to the alley basin and
    // back through the gate, keeping the human body at the basin.
    game.selectDistrict(1);match.start();
    auto walkTo=[&](float x,float y) {
        for(int i=0;i<400;i++) {
            auto p=game.player.feet();
            if(hypot(x-p[0],y-p[1])<6)return;
            game.camera.pitch=0;game.camera.yaw=atan2(y-p[1],x-p[0]);
            match.update(1.f/60,{.forward=1,.sprint=true});
        }
        throw runtime_error("Grapple route blocked");
    };
    walkTo(2303,-5331);walkTo(1118,-5331);
    approachQuest(nearest,false);
    human=game.player.feet();
    match.update(1.f/60,{.interact=true});
    check(game.beast,"No Beast on grapple approach");
    walkTo(1118,-5331);walkTo(2264,-5332);
    // Follow the normal route back through the open gate from the alley basin.
    auto facePoint=[&](t7::Vec target) {
        auto eye=game.camera.eye;
        game.camera.yaw=atan2(target[1]-eye[1],target[0]-eye[0]);
        game.camera.pitch=atan2(target[2]-eye[2],hypot(target[0]-eye[0],target[1]-eye[1]));
    };
    walkTo(2600,-5405);walkTo(2750,-5410);
    auto& crane=game.scripts.crane;
    facePoint(game.map.boxes.at(7).light);
    check(game.shockTarget()==7 && !crane.state,"No crane target");
    draw("crane-switch");
    match.update(1.f/60,{.fire=true});
    check(crane.state && crane.wake>game.elapsed && !crane.visible,"No crane wait");
    walkTo(2600,-5405);walkTo(2460,-5390);
    facePoint({2745,-5140,322});
    draw("crane-moving");
    match.pause();auto when=game.elapsed;
    for(int i=0;i<120;i++)match.update(1.f/60,{});
    check(game.elapsed==when && !crane.visible,"Paused crane advanced");match.start();
    while(game.elapsed-crane.started<8.1f && game.health)match.update(1.f/60,{});
    facePoint({2575,-5232,263});draw("crane-release");
    while(game.elapsed-crane.started<9.18f && game.health)match.update(1.f/60,{});
    facePoint(game.map.penDrop.pos);draw("crane-impact");
    check(!crane.visible,"Premature pen drop");
    for(int i=0;i<28;i++)match.update(1.f/60,{});
    check(crane.visible && crane.usable && !game.nearPen(),"Missing memento or Beast pickup");
    for(auto cue:{t7::Cue::craneMove,t7::Cue::craneCreak,t7::Cue::craneRelease,t7::Cue::craneReturn,t7::Cue::crateImpact})
        check(count(game.sounds.begin(),game.sounds.end(),cue)==1,"Incorrect crane sound event");
    walkTo(2530,-5260);facePoint(game.map.penDrop.pos);
    check(!game.nearPen() && game.beast,"Beast could take the pen");
    match.update(1.f/60,{.interact=true});
    check(!game.beast && game.player.feet()==human,"Failed to return after crane release");
    walkTo(1118,-5331);walkTo(2264,-5332);walkTo(2530,-5260);
    facePoint(game.map.penDrop.pos);
    draw("pen");
    check(game.nearPen(),"Cannot pick up the pen");
    match.update(1.f/60,{.interact=true});
    check(game.hasPen && !game.nearPen() && game.flags.contains("memento_magician_found"),"Pen inventory failed");
    draw("pen-taken");
    auto guards=[&](){return count_if(game.enemies.begin(),game.enemies.end(),[](auto& e){return e.keeper && e.health>0;});};
    auto lookAtGuard=[&](int id) {
        for(auto& e:game.enemies)if(e.keeper && e.id==id && e.health>0) {
            facePoint(game.head(e));return;
        }
        throw runtime_error("Missing Keeper");
    };
    check(!guards(),"Premature Keeper");
    match.pause();for(int i=0;i<200;i++)match.update(1.f/60,{});
    check(!guards(),"Paused Keeper spawn");match.start();
    for(int i=0;i<162;i++)match.update(1.f/60,{});
    check(!guards(),"Keeper arrived before portal");
    for(int i=0;i<10;i++)match.update(1.f/60,{});
    check(guards()==2,"Missing Keeper pair");
    lookAtGuard(1);draw("keeper-spawn");
    for(int i=0;i<50;i++)match.update(1.f/60,{});
    lookAtGuard(1);draw("keeper-run");
    for(int i=0;i<180 && guards() && game.health;i++) {
        for(auto& e:game.enemies)if(e.keeper && e.health>0) {facePoint(game.head(e));break;}
        match.update(1.f/60,{.fire=i%15==0});
    }
    cout<<"Keeper guards "<<guards()<<", HP "<<game.health<<", kills "<<game.kills<<endl;
    check(game.health && !guards() && game.kills>=2 && game.hasPen,"Keeper fight failed");
    cout<<"PASS Junction crane, pause, release, impact, human Fountain Pen pickup"<<endl;
    // Run the full ritual from a fresh solo spawn, including the gate
    // purchase. Clear round one so the last walker cannot block the truck.
    game.selectDistrict(0);match.start();
    check(!game.hasPen && !crane.state && !crane.visible && !game.flags.contains("memento_magician_found"),
          "Crane survived restart");
    for(int i=0;i<2000 && game.health && game.kills<6;i++) {
        float closest=1e4f;
        for(auto& e:game.enemies)if(e.health>0) {
            auto h=game.head(e),eye=game.camera.eye;
            float distance=hypot(h[0]-eye[0],h[1]-eye[1]);
            if(distance<closest){closest=distance;facePoint(h);}
        }
        match.update(1.f/60,{.fire=closest<170 && game.kills>0,.melee=closest<55 && !game.kills});
    }
    check(game.kills==6 && game.health && game.points>=750,"Failed to earn Junction access");
    game.camera.pitch=game.camera.yaw=0;
    for(int i=0;i<440 && game.health && !game.atGate();i++)
        match.update(1.f/60,{.forward=1,.sprint=true,.reload=i==0});
    int wallet=game.points;
    check(game.atGate() && game.atGate()->cost==750,"Missing first ritual gate");
    match.update(1.f/60,{.interact=true});
    check(game.points==wallet-750 && game.activeZones.contains("zone_junction_start"),"Unpaid ritual route");
    walkTo(1118,-5331);
    approachQuest(nearest,false);
    human=game.player.feet();
    match.update(1.f/60,{.interact=true});
    approachQuest(game.map.crateTrigger,true);
    match.update(1.f/60,{.melee=true});
    check(game.crateBroken,"Failed to expose key on crane route");
    walkTo(1118,-5331);walkTo(2264,-5332);
    // Power both mechanisms on one charge. The crane must finish even
    // when we leave Junction during its wait.
    walkTo(2600,-5405);walkTo(2750,-5410);facePoint(game.map.boxes.at(7).light);
    match.update(1.f/60,{.fire=true});
    walkTo(2600,-5405);walkTo(2264,-5332);
    check(game.hookTarget()<0,"Grapple locked when facing away");
    auto faceHook=[&] {
        auto p=game.camera.eye,d=game.map.hooks.at(8).pos;
        game.camera.yaw=atan2(d[1]-p[1],d[0]-p[0]);
        game.camera.pitch=atan2(d[2]-p[2],hypot(d[0]-p[0],d[1]-p[1]));
    };
    faceHook();
    check(game.hookTarget()==8,"Junction grapple lock failed");
    draw("grapple-lock");
    sound.play(game);
    match.update(1.f/60,{.aim=true});
    check(game.pulling==8,"Grapple launch rejected");
    for(int i=0;i<32;i++)match.update(1.f/60,{});
    check(!game.player.grounded() && game.player.feet()[2]>200,"No grapple lift");
    draw("grapple-flight");
    match.pause();auto air=game.player.feet();
    for(int i=0;i<60;i++)match.update(1.f/60,{});
    check(air==game.player.feet(),"Grapple advanced during pause");match.start();
    for(int i=0;i<68;i++)match.update(1.f/60,{});
    auto landed=game.player.feet();
    check(game.pulling<0 && game.beast && game.player.grounded() && landed[2]>375 && landed[2]<390 &&
          game.mag==8 && game.scripts.beastCharges==2,"Grapple did not land on balcony");
    for(auto cue:{t7::Cue::grappleFire,t7::Cue::grappleHit,t7::Cue::grapplePull,t7::Cue::grappleRetract})
        check(find(game.sounds.begin(),game.sounds.end(),cue)!=game.sounds.end(),"Missing grapple event");
    sound.play(game);
    game.camera.pitch=0;game.camera.yaw=3.14159265f;
    for(int i=0;i<30;i++)match.update(1.f/60,{.forward=1});
    check(game.player.feet()[0]<landed[0]-24,"Stuck after grapple");
    draw("grapple-landed");
    // Double back up the second flight, enter the magician's room
    // and follow the upper passage to the alley's stair switch.
    walkTo(1970,-5485);walkTo(1970,-5390);walkTo(2144,-5390);
    walkTo(2144,-5680);walkTo(1970,-5800);walkTo(1790,-5910);
    walkTo(1550,-5800);walkTo(1310,-5830);
    draw("magician");
    walkTo(1280,-5670);walkTo(898,-5670);walkTo(898,-5520);
    walkTo(610,-5520);walkTo(585,-5585);walkTo(407,-5585);walkTo(407,-5370);
    auto circuit=game.scripts.stairSwitch.at("start");
    auto d=game.map.boxes.at(circuit).light,p=game.camera.eye;
    game.camera.yaw=atan2(d[1]-p[1],d[0]-p[0]);
    game.camera.pitch=atan2(d[2]-p[2],hypot(d[0]-p[0],d[1]-p[1]));
    draw("stairs-switch");
    check(game.shockTarget()==int(circuit),"Cannot target the magician stair box");
    match.update(1.f/60,{.fire=true});
    check(game.flags.contains("power_on14"),"Missing magician power signal");
    match.update(1.f/60,{.interact=true});
    check(!game.beast && game.player.feet()==human && game.hookTarget()<0,"Bad return from grapple");
    cout<<"PASS Junction grapple, airborne pause, balcony walk and return at "<<landed[2]<<endl;
    walkTo(890,-5276);
    draw("stairs-opening");
    for(int i=0;i<140;i++)match.update(1.f/60,{});
    check(game.flags.contains("connect_start_to_magician"),"No magician connection");
    draw("stairs-open");
    walkTo(762,-5276);walkTo(442,-5276);
    check(game.player.feet()[2]>250,"Failed to climb Starting Alley stairs");
    draw("stairs-landing");
    cout<<"PASS balcony through magician room, Beast shock and human stair climb"<<endl;
    check(crane.visible,"Crane did not finish outside Junction");
    walkTo(762,-5276);walkTo(890,-5276);walkTo(1118,-5331);
    approachQuest(game.map.keyPos,true);
    match.update(1.f/60,{.interact=true});
    check(game.hasKey,"Missing key on crane route");
    walkTo(1118,-5331);
    walkTo(2264,-5332);walkTo(2530,-5260);facePoint(game.map.penDrop.pos);
    match.update(1.f/60,{.interact=true});
    check(game.hasPen,"No pen after stair unlock");
    walkTo(2264,-5332);walkTo(1118,-5331);walkTo(890,-5276);walkTo(762,-5276);walkTo(442,-5276);
    walkTo(407,-5370);walkTo(407,-5585);walkTo(585,-5585);walkTo(610,-5520);
    walkTo(898,-5520);walkTo(898,-5670);walkTo(1280,-5670);walkTo(1310,-5830);
    walkTo(1550,-5800);walkTo(1550,-5875);facePoint(game.map.ritualTrigger);
    check(game.atMagicianTable(),"Magician's pedestal unreachable");
    draw("table");
    match.update(1.f/60,{.interact=true});
    check(game.penPlaced && !game.hasPen && game.tableAction()==7 &&
          game.flags.contains("ritual_magician_ready") && !game.flags.contains("ritual_magician_complete"),
          "Magician placement failed");
    draw("table-pen");
    cout<<"PASS carry Fountain Pen upstairs, place it and signal ritual readiness"<<endl;
    match.update(1.f/60,{.interact=true});
    auto& ritual=game.scripts.ritual;
    check(ritual.active && !game.hasKey && !game.atMagicianTable() && game.inRitualRoom(),"Ritual did not start");
    using t7::Cue;
    std::vector<Cue> keySounds;
    auto fightAtTable=[&](auto aimAt) {
        float closest=1e4f;
        for(auto& e:game.enemies)if(e.health>0) {
            auto h=game.head(e),eye=game.camera.eye;
            float d=hypot(hypot(h[0]-eye[0],h[1]-eye[1]),h[2]-eye[2]);
            if(d>=closest || d>380 || d<1)continue;
            auto dir=h;
            for(int j=0;j<3;j++)dir[j]=(h[j]-eye[j])/d;
            if(game.player.trace(eye,dir,d)<d-6)continue;
            closest=d;aimAt(h);
        }
        // Keep ammunition for the next portal. Use the knife at close
        // range during a reload, and avoid firing into the stage walls.
        bool knife=closest<63 && (game.reload>0 || !game.mag);
        match.update(1.f/60,{.fire=!knife && closest<380,.reload=closest>380 && game.mag<4,.melee=knife});
    };
    for(int i=0;i<1700 && game.health;i++) {
        for(auto cue:game.sounds)
            if(cue==Cue::ritualStart || cue==Cue::ritualEnd || cue==Cue::ritualDeath ||
               cue==Cue::keyRecombine || cue==Cue::keyPoof)keySounds.push_back(cue);
        if(i==0 || i==55 || i==1290 || i==1370 || i==1650) {
            auto expected=i==55?Cue::ritualHum:i>=1370?Cue::wormLoop:Cue::count;
            check(game.ritualLoopSound()==expected,"Ritual audio out of sync");
        }
        sound.play(game);
        if(i==55 || i==315 || i==1270 || i==1370 || i==1650) {
            auto p=game.map.ritualTrigger;p[2]+=i==1650?0:i==55?6:83;
            facePoint(p);draw(i==55?"ritual-start":i==315?"ritual-loop":i==1270?"ritual-end":
                              i==1370?"worm-reveal":"gateworm");
        }
        if(i==90) {
            float progress=ritual.progress;auto n=game.enemies.size();
            match.pause();
            for(int j=0;j<120;j++)match.update(1.f/60,{});
            check(progress>0 && progress==ritual.progress && n==game.enemies.size(),"Ritual advanced while paused");
            sound.ambience(0);
            match.start();
        }
        fightAtTable(facePoint);
    }
    facePoint(game.map.ritualTrigger);
    cout<<"Ritual "<<ritual.event<<" progress "<<ritual.progress<<" HP "<<game.health
        <<" ammo "<<game.mag<<"/"<<game.reserve<<" kills "<<game.kills<<endl;
    check(game.health && ritual.complete && ritual.relic && game.hasKey && game.tableAction()==8 &&
          game.flags.contains("ritual_magician_complete") && !game.flags.contains("ritual_in_progress"),
          "Missing ritual reward");
    match.update(1.f/60,{.interact=true});
    check(game.hasWorm && !ritual.relic && !game.atMagicianTable() && game.ritualLoopSound()==t7::Cue::count,
          "Gateworm collection failed");
    check(keySounds==std::vector<Cue>{Cue::ritualStart,Cue::ritualEnd,Cue::ritualDeath,Cue::keyRecombine,Cue::keyPoof},
          "Incorrect key sequence");
    sound.play(game);
    draw("gateworm-taken");
    cout<<"PASS defend magician ritual, pause, return key and collect Gateworm, HP "<<game.health<<endl;
    game.selectDistrict(0);match.start();
    check(!game.hasWorm && !game.hasKey && !game.scripts.ritual.complete,"Ritual survived reset");
    game.camera.yaw=3.14159265f;
    draw("stairs-closed");
    check(!game.flags.contains("connect_start_to_magician"),"Stair flag survived restart");
    game.camera.yaw=0;
    check(spawn!=title,"Start screen did not clear");
    game.kick=.09f;
    check(draw("fire")!=spawn,"Missing fire animation");
    game.kick=0;game.reload=.88f;
    check(draw("cylinder")!=spawn,"Missing reload animation");
    game.reload=0;game.aim=1;
    draw("aim");
    game.aim=0;
    for(int i=0;i<480;i++) match.update(1.f/60,{});
    check(game.alive()>=2 && game.health==100,"Spawn pacing failed");
    auto wave=draw("wave");
    check(spawn!=wave,"Missing enemy draw");
    match.pause();
    float now=game.elapsed;
    for(int i=0;i<60;i++)match.update(1.f/60,{.fire=true});
    check(now==game.elapsed && game.mag==8,"Simulation advanced during pause");
    match.start();
    check(draw("resume")==wave,"Resume changed the scene");
    for(int i=0;i<1200 && game.health;i++)match.update(1.f/60,{});
    check(match.screen==Screen::dead,"No damage from idle route");
    draw("dead");
    match.start();
    check(game.health==100 && game.alive()==0 && game.points==500 && game.kills==0 && game.mag==8 &&
          game.reserve==32 && game.round==1 && draw("restart")==spawn,"Restart did not restore spawn");
    cout<<"PASS enemy approach, pause, damage, death and restart"<<endl;
    float worldStart=game.camera.eye[0];
    for(int i=0;i<110;i++)match.update(1.f/60,{.forward=1,.jump=i==35});
    check(game.camera.eye[0]>worldStart+260 && game.player.grounded(),"Walk and jump in combat failed");
    for(int i=0;i<1450 && game.health;++i)match.update(1.f/60,{});
    check(match.screen==Screen::dead,"Enemies lost the moving player");
    match.start();
    cout<<"PASS pursuit after moving and jumping down the alley"<<endl;
    for(int i=0;i<100;++i)match.update(1.f/60,{.forward=1});
    for(int i=0;i<132;++i)match.update(1.f/60,{.right=1});
    for(int i=0;i<12;++i)match.update(1.f/60,{.forward=1});
    auto machine=game.map.revive;
    game.camera.yaw=atan2(machine[1]-game.camera.eye[1],machine[0]-game.camera.eye[0]);
    game.camera.pitch=-.18f;
    draw("machine-off");
    check(game.atRevive() && game.points==500,"Cannot reach Quick Revive");
    match.update(1.f/60,{.interact=true});
    check(!game.quickRevive && !game.revivePowered() && game.points==500,"Unpowered purchase");
    match.start();
    approachQuest(nearest,false);
    match.update(1.f/60,{.interact=true});
    for(int i=0;i<55;i++)match.update(1.f/60,{});
    auto face=[&](t7::Vec p) {
        auto eye=game.camera.eye;
        float x=p[0]-eye[0],y=p[1]-eye[1];
        game.camera.yaw=atan2(y,x);game.camera.pitch=atan2(p[2]-eye[2],hypot(x,y));
    };
    int index=14;
    auto box=game.map.boxes.at(index).light;
    face(box);
    check(game.shockTarget()==index,"No alley transformer from basin");
    game.camera.yaw+=1;
    match.update(1.f/60,{.fire=true});
    check(!game.revivePowered(),"Off-target lightning powered a switch");
    face(box);
    for(int i=0;i<52;i++)match.update(1.f/60,{.forward=1});
    face(box);draw("switch");
    match.pause();
    match.update(1.f/60,{.fire=true});
    check(!game.revivePowered(),"Paused shock");
    match.start();
    match.update(1.f/60,{.fire=true});
    check(game.revivePowered() && game.flags.contains("power_on1") && game.mag==8,"No switch activation");
    check(find(game.sounds.begin(),game.sounds.end(),t7::Cue::machineStart)!=game.sounds.end(),
          "Missing transformer sound");
    sound.play(game);
    for(int i=0;i<15;i++)match.update(1.f/60,{});
    draw("switch-shock");
    for(int i=0;i<48;i++)match.update(1.f/60,{});
    check(game.transformerVolume()>.7f,"No nearby transformer ambience");
    sound.play(game);
    draw("switch-on");
    check(game.shockTarget()==-1,"Powered switch still targeted");
    match.update(1.f/60,{.interact=true});
    check(!game.beast && game.revivePowered() && game.transformerVolume()<.3f,"Bad switch state on return");
    sound.play(game);
    machine[2]+=48;
    for(int i=0;i<200 && !game.atRevive();i++) {
        face(machine);match.update(1.f/60,{.forward=1});
    }
    check(game.atRevive(),"Cannot return to Quick Revive");
    draw("machine");
    match.update(1.f/60,{.interact=true});
    check(game.quickRevive && !game.atRevive() && !game.points,"Perk purchase failed");
    for(int i=0;i<2300 && !game.recovery && game.health;i++)match.update(1.f/60,{});
    check(game.recovery>0 && !game.quickRevive && game.revivesUsed==1,"Quick Revive did not activate");
    check(find(game.sounds.begin(),game.sounds.end(),t7::Cue::reviveOpen)!=game.sounds.end(),"Missing down cue");
    sound.play(game);
    for(int i=0;i<120;i++)match.update(1.f/60,{.fire=true});
    draw("reviving");
    match.pause();
    float paused=game.recovery;
    for(int i=0;i<60;i++)match.update(1.f/60,{});
    check(game.recovery==paused,"Recovery advanced while paused");
    match.start();
    for(int i=0;i<190;i++)match.update(1.f/60,{});
    check(!game.recovery && game.health==100 && game.mag==8 && game.revivesUsed==1,"Recovery failed");
    check(find(game.sounds.begin(),game.sounds.end(),t7::Cue::reviveClose)!=game.sounds.end(),"Missing recovery cue");
    sound.play(game);
    for(int i=0;i<1800 && game.health;i++)match.update(1.f/60,{});
    check(match.screen==Screen::dead,"Consumed perk activated twice");
    match.start();
    check(!game.quickRevive && !game.revivesUsed && !game.revivePowered() && game.health==100,"Perk carried into new match");
    check(game.transformerVolume()==0,"Transformer active after restart");
    sound.play(game);
    cout<<"PASS Beast shock, Quick Revive power, purchase, down, pause, recovery, death and restart"<<endl;
    match.update(1.f/60,{.interact=true});
    check(!game.ownsBurst && game.points==500,"Wall buy available across the street");
    for(int i=0;i<146;i++)match.update(1.f/60,{.forward=1});
    game.camera.yaw=-1.5707963f;
    for(int i=0;i<28;i++)match.update(1.f/60,{.forward=1});
    check(game.atWall(),"Cannot reach the RK5");
    draw("wall");
    match.update(1.f/60,{.interact=true});
    check(game.burst && game.mag==15 && !game.points,"RK5 purchase failed");
    game.camera.yaw=0;
    for(int i=0;i<20;i++)match.update(1.f/60,{});
    draw("rk5");
    game.aim=1;
    draw("rk5-aim");
    game.aim=0;
    for(int i=0;i<30;i++)match.update(1.f/60,{.fire=i==0});
    check(game.mag==12,"Burst did not fire three shots");
    match.update(1.f/60,{.swapGun=true});
    check(!game.burst && game.mag==8 && game.reserve==32,"Lost holstered pistol");
    for(int i=0;i<20;i++)match.update(1.f/60,{});
    match.update(1.f/60,{.swapGun=true});
    check(game.burst && game.mag==12 && game.reserve==120,"Lost RK5 ammo");
    game.reset();
    cout<<"PASS walk to wall, purchase RK5, fire a burst and switch both ways"<<endl;
    // Fire into the sky until auto-reload, then purchase and spend ammo.
    game.camera.pitch=1.25f;
    for(int i=0;i<96;i++)match.update(1.f/60,{.fire=i%12==0});
    check(game.mag==0 && game.reload>0 && game.kills==0,"Empty cylinder did not reload");
    for(int i=0;i<110;i++)match.update(1.f/60,{});
    check(game.mag==8 && game.reserve==24,"Reload accounting failed");
    match.update(1.f/60,{.supply=true});
    check(game.points==0 && game.reserve==64,"Supply purchase failed");
    match.update(1.f/60,{.supply=true});
    check(game.points==0 && game.reserve==64,"Duplicate purchase");
    cout<<"PASS firing, empty cylinder, auto-reload and supply purchase"<<endl;
    game.reset();
    for(int i=0;i<480 && game.health;i++)match.update(1.f/60,{.forward=1});
    match.update(1.f/60,{.interact=true});
    check(game.atGate() && game.points==500,"Unaffordable gate opened");
    game.reset();
    // The bot changes only look direction and controls. No position edits,
    // health overrides, spawned targets or scripted kills.
    bool slash=false,killed=false,reloaded=false;
    game.camera.pitch=0;
    for(int frame=0;frame<3600 && game.round<3 && game.health;frame++) {
        t7::Input in;
        float best=1e6f;
        for(auto& e:game.enemies) if(e.health>0) {
            auto eye=game.camera.eye;
            auto aim=game.round==1?e.feet:game.head(e);
            float x=aim[0]-eye[0],y=aim[1]-eye[1],z=aim[2]+(game.round==1?47:0)-eye[2];
            float d=hypot(x,y);
            if(d>=best)continue;
            best=d;
            game.camera.yaw=atan2(y,x);game.camera.pitch=atan2(z,d);
        }
        if(!game.kills) in.melee=best<49 && !game.knife;
        else if(best<280) {
            in.aim=best>125;
            in.fire=frame%13==0;
        } else in.reload=game.mag<6;
        int before=game.kills;
        match.update(1.f/60,in);
        sound.play(game);
        if(game.kills>before && in.melee)slash=true;
        if(game.kills>before && in.fire && !killed){draw("kill");killed=true;}
        if(game.reload>.7f && game.reload<.81f && !reloaded){draw("reload");reloaded=true;}
        if(frame%240==0)cout<<"t "<<int(game.elapsed)<<" round "<<game.round<<" hp "<<game.health
             <<" enemies "<<game.alive()<<" kills "<<game.kills<<" ammo "<<game.mag<<"/"<<game.reserve<<endl;
    }
    check(game.round==3 && game.kills==14 && game.health>0 && killed && slash && reloaded,
          "Combat route did not complete two rounds with melee, reload and gun kills");
    draw("third");
    cout<<"PASS round 3, "<<game.kills<<" kills, "<<game.points<<" points, "<<game.health<<" HP"<<endl;
    int earned=game.points;
    check(earned>=1750,"Not enough earned points for both gates");
    game.camera.yaw=game.camera.pitch=0;
    vector<double> costs;
    for(int i=0;i<480 && game.health;i++) {
        auto t=SDL_GetPerformanceCounter();
        match.update(1.f/60,{.forward=1});
        costs.push_back(1000.*(SDL_GetPerformanceCounter()-t)/SDL_GetPerformanceFrequency());
    }
    sort(costs.begin(),costs.end());
    cout<<"Alley simulation ms p99 "<<costs.at(costs.size()*99/100)<<" worst "<<costs.back()<<endl;
    cout<<"Approach "<<game.camera.eye[0]<<" "<<game.camera.eye[1]<<" hp "<<game.health<<endl;
    draw("gate");
    bool reached=game.atGate() && game.atGate()->cost==750 && game.player.feet()[0]<1980;
    if(reached) {
        match.update(1.f/60,{.interact=true});
        check(game.points==earned-750 && !game.atGate() && game.activeZones.contains("zone_junction_start"),"Bad Junction purchase");
        for(int i=0;i<110;i++)match.update(1.f/60,{.forward=1});
        cout<<"Crossing "<<game.camera.eye[0]<<" "<<game.camera.eye[1]<<" hp "<<game.health<<endl;
        draw("crossing");
        reached=game.camera.eye[0]>2090;
        // Continue on foot around the corner and across the former false clip plane.
        game.camera.yaw=1.570796327f;
        for(int i=0;i<150 && game.player.feet()[1]<-5000;++i)match.update(1.f/60,{.forward=1});
        game.camera.yaw=3.14159265f;
        for(int i=0;i<90 && game.player.feet()[0]>2080;++i)match.update(1.f/60,{.forward=1});
        game.camera.yaw=1.570796327f;
        for(int i=0;i<390 && !game.atGate();++i)match.update(1.f/60,{.forward=1});
        auto door=game.atGate();
        check(door && door->cost==1000 && door->flag==game.scripts.waits.at("canal").required.at(0),"Canals gate unreachable");
        match.update(1.f/60,{.interact=true});
        for(int i=0;i<180;++i)match.update(1.f/60,{.forward=1});
        check(!game.closed(*door) && game.points==earned-1750 && game.health>0 && game.player.feet()[1]>-4100,
              "Canals crossing failed");
        check(game.scripts.waits.at("canal").required.size()==2 &&
              game.scripts.instructions>game.map.program.instructions &&
              game.activeZones.contains("zone_canal_A"),"Gate did not wake Canals script");
        cout<<"PASS earned route from alley through Junction into Canals, "<<game.points<<" left"<<endl;
        draw("canals");
    }
    // Earn a drop using only normal shots and reloading. The bag is randomized.
    match.start();
    for(int i=0;i<6400 && game.health && game.drops.empty();++i) {
        t7::Input in;
        float best=1e6f;
        for(auto& e:game.enemies)if(e.health>0) {
            auto pos=game.camera.eye,head=game.head(e);
            float x=head[0]-pos[0],y=head[1]-pos[1],d=hypot(x,y);
            if(d>=best)continue;
            best=d;
            game.camera.yaw=atan2(y,x);game.camera.pitch=atan2(head[2]-pos[2],d);
        }
        if(best<280){in.aim=best>125;in.fire=i%13==0;}
        else in.reload=game.mag<6;
        match.update(1.f/60,in);
    }
    check(game.drops.size()==1 && game.health && game.points>2500,"Missing earned drop");
    auto drop=game.drops.front();
    auto eye=game.camera.eye;
    float dx=drop.pos[0]-eye[0],dy=drop.pos[1]-eye[1];
    game.camera.yaw=atan2(dy,dx);game.camera.pitch=atan2(drop.pos[2]+38-eye[2],hypot(dx,dy));
    match.pause();
    for(int i=0;i<60;++i)match.update(1.f/60,{.forward=1});
    check(game.drops.at(0).lifespan==drop.lifespan,"Drop expired during pause");
    match.start();
    for(int i=0;i<140 && !game.drops.empty() && game.health;++i) {
        if(i==48) {
            eye=game.camera.eye;
            game.camera.pitch=atan2(drop.pos[2]+38-eye[2],hypot(drop.pos[0]-eye[0],drop.pos[1]-eye[1]));
            draw("drop");
        }
        match.update(1.f/60,{.forward=1});
    }
    map<string,int> ids{{"full_ammo",1},{"double_points",2},{"insta_kill",3},{"nuke",4}};
    check(game.drops.empty() && game.pickupId==ids.at(drop.type) && game.pickupMessage>0,"Drop collection failed");
    sound.play(game);
    draw("collected");
    cout<<"PASS earned "<<drop.type<<" on round "<<game.round<<", walked to it and collected it"<<endl;
    match.start();
    for(auto& [key,id]:ids) {
        auto p=game.player.feet();
        p[0]+=110;
        game.drops={{key,p}};
        game.camera.yaw=0;game.camera.pitch=-.18f;
        draw("model-"+key);
        game.drops.front().pos=game.player.feet();
        match.update(1.f/60,{});
        check(game.pickupId==id,"Incorrect pickup notice");
    }
    game.round=5;
    draw("combined");
    float timer=game.doublePoints;
    match.pause();
    for(int i=0;i<60;i++)match.update(1.f/60,{});
    check(timer>29 && game.doublePoints==timer && game.instaKill>29,"Timer changed during pause");
    match.start();
    int hits=0;
    for(int i=1;i<=5;++i) {
        game.selectDistrict(i);
        match.screen=Screen::playing;
        game.reset();
        auto start=game.player.feet();
        for(int tick=0;tick<150;++tick)match.update(1.f/60,{.forward=tick<30?1.f:0.f});
        auto end=game.player.feet();
        auto moved=hypot(end[0]-start[0],end[1]-start[1]);
        cout<<"Moved "<<moved<<" ";
        check(moved>20,"District movement blocked");
        cout<<game.districts[i]<<" nodes "<<game.nodes()<<" entries "<<game.entryPoints().size()
            <<" pos "<<start[0]<<","<<start[1]<<","<<start[2]<<" alive "<<game.alive()<<flush;
        draw("district"+to_string(i));
        for(int tick=0;tick<1400 && game.health==100;tick++)match.update(1.f/60,{});
        cout<<" hp "<<game.health<<endl;
        if(game.health<100)hits++;
    }
    check(reached && hits==5,"Gate crossing or district pursuit failed");
    cout<<"PASS Junction purchase, five district starts and pursuit"<<endl;
    // Start at the upper Canals basin. From here the entire route uses
    // normal player inputs, including the turn at the foot of the stairs.
    game.selectDistrict(2);match.screen=Screen::playing;game.reset();
    t7::Vec basinFloor{1954.58f,-1902.09f,257};
    check(game.player.stand(basinFloor),"No floor at Canals basin");
    game.player.reset(basinFloor);game.camera.eye=game.player.eye();face({1965,-1843,290});
    match.update(1.f/60,{.interact=true});
    for(int j=0;j<50;j++)match.update(1.f/60,{});
    walkTo(2140,-1950);walkTo(2200,-2490);walkTo(1910,-2480);walkTo(1910,-2350);
    walkTo(1675,-2350);walkTo(1580,-2445);walkTo(1480,-2420);
    walkTo(1667,-2238);walkTo(1845,-2238);walkTo(1939,-2180);
    face(game.map.boxes.at(9).light);
    check(game.beast && game.shockTarget()==9,"Canals switch unreachable");
    draw("canals-switch");
    match.update(1.f/60,{.fire=true});
    auto& grate=game.scripts.grate;
    check(grate.started>0 && game.flags.contains(grate.signal),"No Canals signal");
    auto clearance=[&](){return game.player.trace({1440,-3490,132},{1,0,0},50);};
    check(abs(clearance()-16)<.01f,"Missing closed grate");
    for(int j=0;j<30;j++)match.update(1.f/60,{});
    float halfway=grate.offset(game.elapsed);
    match.pause();
    for(int j=0;j<90;j++)match.update(1.f/60,{});
    check(abs(halfway+32)<.1f && grate.offset(game.elapsed)==halfway,"Grate moved during pause");
    match.start();
    walkTo(1845,-2238);walkTo(1667,-2238);walkTo(1480,-2420);
    walkTo(1280,-2630);walkTo(1210,-2800);walkTo(1320,-2940);walkTo(1360,-3496);
    face(game.map.canalOrigin);
    check(game.beast && game.player.grounded() && abs(game.player.feet()[2]-104)<2 &&
          grate.offset(game.elapsed)==-64 && clearance()>25,"Canals opening blocked");
    draw("canals-open");
    check(game.nearBadge(),"Cannot hit the detective crate");
    match.update(1.f/60,{.melee=true});
    auto& badge=game.scripts.badge;
    check(badge.started>0 && !badge.visible,"Incorrect crate damage");
    match.pause();
    for(int j=0;j<20;j++)match.update(1.f/60,{});
    check(!badge.visible,"Badge dropped during pause");
    match.start();
    for(int j=0;j<12;j++)match.update(1.f/60,{});
    draw("canals-smash");
    check(badge.visible && !game.nearBadge() && !game.hasBadge,"Beast could pick up the badge");
    check(count(game.sounds.begin(),game.sounds.end(),t7::Cue::bigBreak)==1,"Wrong crate break sound");
    match.update(1.f/60,{.interact=true});
    check(!game.beast && game.player.feet()==basinFloor,"Failed to return to Canals basin");
    walkTo(2140,-1950);walkTo(2200,-2490);walkTo(1910,-2480);walkTo(1910,-2350);
    walkTo(1675,-2350);walkTo(1580,-2445);walkTo(1480,-2420);
    walkTo(1280,-2630);walkTo(1210,-2800);walkTo(1320,-2940);walkTo(1360,-3496);
    walkTo(1410,-3496);face(game.map.badgeDrop.pos);
    draw("badge");
    check(game.nearBadge(),"Cannot reach the badge");
    match.update(1.f/60,{.interact=true});
    check(game.hasBadge && !badge.visible && !game.nearBadge() && game.flags.contains("memento_detective_found") &&
          !game.hasPen && !game.scripts.crane.visible,"Bad detective pickup");
    for(int j=0;j<175;j++)match.update(1.f/60,{});
    check(count_if(game.enemies.begin(),game.enemies.end(),[](auto& e){return e.keeper && e.health>0;})==2,
          "Missing Canals Keepers");
    face(game.map.badgeSpawns.front().pos);
    draw("badge-taken");
    cout<<"PASS Canals basin, grate, crate, detective badge and Keepers"<<endl;
    // Start a separate route at the upper basin with the previously
    // collected badge. Run its pickup callbacks before the movement test.
    game.reset();
    check(game.scripts.shockBox(9,2,"zombie_beast_lightning_dwl",1) &&
          game.scripts.breakBadgeCrate(3) && game.scripts.advanceBadge(3.2f),"Badge setup");
    game.scripts.takeBadge(4);game.hasBadge=true;
    game.elapsed=12; // The original ambush has finished.
    game.player.reset(basinFloor);game.camera.eye=game.player.eye();face({1965,-1843,290});
    match.update(1.f/60,{.interact=true});
    for(int i=0;i<70;i++)match.update(1.f/60,{});
    walkTo(1950,-2050);walkTo(1190,-2050);
    face(game.map.hooks.at(9).pos);
    check(game.hookTarget()==9,"Ruby Rabbit grapple occluded");
    match.update(1.f/60,{.aim=true});
    for(int i=0;i<120;i++)match.update(1.f/60,{});
    check(game.player.grounded() && abs(game.player.feet()[2]-640)<2,"Ruby Rabbit landing");
    walkTo(1390,-1765);walkTo(1450,-1750);walkTo(1450,-1220);
    walkTo(1950,-1220);walkTo(1950,-1445);walkTo(1530,-1445);
    walkTo(1530,-1220);walkTo(1940,-1220);walkTo(1940,-1470);
    walkTo(1750,-1470);walkTo(1750,-1715);walkTo(1662,-1715);
    int rubyBox=game.scripts.stairSwitch.at("brothel");
    face(game.map.boxes.at(rubyBox).light);
    check(game.beast && game.shockTarget()==rubyBox,"Ruby Rabbit transformer unreachable");
    match.update(1.f/60,{.fire=true});
    for(int i=0;i<310;i++)match.update(1.f/60,{});
    check(game.flags.contains("connect_canal_to_brothel"),"No Ruby Rabbit stairs");
    if(game.beast)match.update(1.f/60,{.interact=true});
    check(!game.beast && game.player.feet()==basinFloor,"Ruby Rabbit return");
    walkTo(1950,-2050);walkTo(1370,-2050);walkTo(1370,-1940);
    walkTo(1750,-1940);walkTo(1750,-1470);walkTo(1940,-1470);
    walkTo(1940,-1220);walkTo(1530,-1220);walkTo(1530,-1445);walkTo(1755,-1465);
    face(game.map.detectiveTrigger);
    draw("ruby-table");
    check(game.tableAction()==11 && !game.atMagicianTable(),"Detective ritual table unreachable");
    match.update(1.f/60,{.interact=true});
    check(!game.hasBadge && game.badgePlaced && game.flags.contains("ritual_detective_ready") &&
          game.scripts.badge.ritualState==1 && game.scripts.crane.ritualState==0,"Badge registration failed");
    draw("ruby-badge");
    check(game.tableAction()==9,"Detective ritual skipped the key requirement");
    // The route starts in Canals practice. Supply the key from the
    // separately exercised Starting Alley pickup for the defense test.
    game.hasKey=true;
    match.update(1.f/60,{.interact=true});
    auto& detective=game.scripts.detectiveRitual;
    check(detective.active && !game.hasKey && game.inRitualRoom(),"Ruby Rabbit defense failed to start");
    for(int i=0;i<1700 && game.health;i++) {
        if(i==380 || i==1270 || i==1650) {
            auto p=game.map.detectiveTrigger;
            if(i!=1650)p[2]+=83;
            face(p);draw(i==380?"ruby-partner":i==1270?"ruby-end":"ruby-worm");
        }
        fightAtTable(face);
    }
    face(game.map.detectiveTrigger);
    cout<<"Ruby Rabbit "<<detective.event<<" "<<detective.progress<<" HP "<<game.health
        <<" kills "<<game.kills<<endl;
    check(game.health && detective.complete && detective.relic && game.hasKey && game.tableAction()==8 &&
          game.flags.contains("ritual_detective_complete") && !game.scripts.ritual.complete,
          "Missing detective reward");
    // Returning for this reward after visiting the other room must
    // still play the local sound, and taking it must stop the loop.
    game.scripts.currentSite=t7::MapProgram::Site::Magician;
    check(game.ritualLoopSound()==t7::Cue::wormLoop,"Silent detective reward after changing sites");
    match.update(1.f/60,{.interact=true});
    check(game.hasDetectiveWorm && !game.hasWorm && !detective.relic && !game.tableAction() &&
          game.ritualLoopSound()==t7::Cue::count,
          "Wrong detective Gateworm inventory");
    cout<<"PASS Ruby Rabbit grapple, two flights down, stair release, human climb and badge placement"<<endl;
    game.selectDistrict(0);match.screen=Screen::playing;
    game.reset();
    check(!game.hasBadge && game.scripts.badge.started<0 && game.scripts.badgeAmbush.start<0 &&
          !game.flags.contains("memento_detective_found"),"Canals quest survived restart");
    check(game.scripts.waits.size()==3 && game.scripts.instructions==game.map.program.instructions &&
          game.scripts.districtFields==game.map.program.districtFields,"District script state leaked across matches");
    for(int i=0;i<450;++i)match.update(1.f/60,{});
    glFinish();
    auto start=SDL_GetPerformanceCounter();
    for(int i=0;i<120;++i) {
        match.update(1.f/60,{.right=i<30?.25f:0});
        actors.draw(scene,game,w,h);
        hud.draw(game,match.screen,w,h);
        SDL_GL_SwapWindow(display.window);
    }
    glFinish();
    double time=double(SDL_GetPerformanceCounter()-start)/SDL_GetPerformanceFrequency();
    cout<<"120 combat frames at "<<120/time<<" FPS (hidden 1280x720)"<<endl;
}
