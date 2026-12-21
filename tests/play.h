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
inline void soloTest(Display& display,t7::Scene& scene,Match& match,t7::Actors& actors,Hud& hud,int bank) {
    auto& game=match.game;
    Sound sound(SDL_GetCurrentAudioDriver()!=nullptr ||
                (getenv("SDL_AUDIODRIVER") && string_view(getenv("SDL_AUDIODRIVER"))=="dummy"),bank);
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
    game.reset();
    for(int i=0;i<480 && game.health;i++)match.update(1.f/60,{.forward=1});
    cout<<"Approach "<<game.camera.eye[0]<<" "<<game.camera.eye[1]<<" hp "<<game.health<<endl;
    draw("gate");
    bool reached=game.atGate() && game.atGate()->cost==750 && game.player.feet()[0]<1980;
    if(reached) {
        match.update(1.f/60,{.interact=true});
        check(game.atGate() && game.points==500,"Unaffordable gate opened");
        game.points=750;
        match.update(1.f/60,{.interact=true});
        check(game.points==0 && !game.atGate() && game.activeZones.contains("zone_junction_start"),"Bad Junction purchase");
        for(int i=0;i<110;i++)match.update(1.f/60,{.forward=1});
        cout<<"Crossing "<<game.camera.eye[0]<<" "<<game.camera.eye[1]<<" hp "<<game.health<<endl;
        draw("crossing");
        reached=game.camera.eye[0]>2090;
        // Continue on foot around the corner and across the former false
        // clip plane. Supply only the price of the second gate.
        game.camera.yaw=1.570796327f;
        for(int i=0;i<150 && game.player.feet()[1]<-5000;++i)match.update(1.f/60,{.forward=1});
        game.camera.yaw=3.14159265f;
        for(int i=0;i<90 && game.player.feet()[0]>2080;++i)match.update(1.f/60,{.forward=1});
        game.camera.yaw=1.570796327f;
        for(int i=0;i<390 && !game.atGate();++i)match.update(1.f/60,{.forward=1});
        auto door=game.atGate();
        check(door && door->cost==1000 && door->flag==game.map.program.waits.at("canal"),"Canals gate unreachable");
        game.points=door->cost;
        match.update(1.f/60,{.interact=true});
        for(int i=0;i<180;++i)match.update(1.f/60,{.forward=1});
        check(!game.closed(*door) && game.points==0 && game.health>0 && game.player.feet()[1]>-4100,
              "Canals crossing failed");
        cout<<"PASS paid route from alley through Junction into Canals"<<endl;
        draw("canals");
    }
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
    game.selectDistrict(0);match.screen=Screen::playing;
    game.reset();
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
