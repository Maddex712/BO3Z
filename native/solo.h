#pragma once
#include "scene.h"
#include "walk.h"
#include "retail.h"
#include <set>
#include <random>

namespace t7 {
struct Input {
    float forward=0,right=0;
    bool sprint=false,jump=false,fire=false,aim=false,reload=false,melee=false,supply=false;
    bool interact=false,swapGun=false;
};
struct Enemy {
    Vec feet;
    int id,health;
    float yaw=0,stride=0,windup=0,cooldown=0,hurt=0,fall=0,stuck=0;
    bool keeper=false,defender=false;
};
struct Solo {
    struct Drop {
        std::string type;
        Vec pos;
        float lifespan=30;
    };
    std::vector<Drop> drops;
    float doublePoints=0,instaKill=0,pickupMessage=0;
    int pickupId=0;
    static constexpr const char* pickupNames[]={"","MAX AMMO","DOUBLE POINTS","INSTA-KILL","NUKE"};
    Walker& player;
    Camera camera;
    std::vector<Enemy> enemies;
    std::vector<Cue> sounds;
    int round=1,kills=0,points=500,remaining=6,mag=8,reserve=32,health=100;
    float reload=0,kick=0,hit=0,hurt=0,knife=0,aim=0,bob=0,pace=0;
    float nextRound=0,announcement=0,elapsed=0;
    bool lethal=false,headshot=false;
    bool ownsBurst=false,burst=false;
    Vec wall{};
    int capacity() const {return burst?15:8;}
    int stock() const {return burst?120:64;}
    bool atWall() const;
    bool atRevive() const;
    bool revivePowered() const;
    int shockTarget() const;
    float transformerVolume() const;
    Cue ritualLoopSound() const;
    int basin() const;
    bool nearKey() const;
    bool nearPen() const;
    bool nearBadge() const;
    bool hasBadge=false,badgePlaced=false,hasDetectiveWorm=false;
    bool atDetectiveTable() const;
    bool facingTable(Vec trigger) const;
    bool atMagicianTable() const;
    bool hasPen=false,penPlaced=false,hasWorm=false;
    bool inRitualRoom(MapProgram::Site site) const;
    bool inRitualRoom() const {return inRitualRoom(scripts.currentSite);}
    int tableAction() const;
    bool beast=false,crateBroken=false,hasKey=false;
    float transformed=0,shock=0;
    int hookTarget() const;
    int pulling=-1;
    float pullTime=0,travelTime=0;
    static constexpr float castTime=.35f,retractTime=.33f;
    static constexpr float beastTime=25;
    bool quickRevive=false;
    int revivesUsed=0;
    static constexpr float recoveryTime=5;
    float recovery=0;
    const World& map;
    MapProgram scripts;
    std::set<std::string> flags,activeZones;
    int district=0;
    static constexpr const char* districts[]={"STARTING ALLEY","JUNCTION","CANALS","WATERFRONT","FOOTLIGHT","SUBWAY"};
    const Gate* atGate() const;
    bool closed(const Gate& g) const {return !flags.contains(g.flag);}
    void selectDistrict(int value);
    Solo(Walker&,const World&,const Retail&);
    Vec head(const Enemy&) const;
    void reset();
    void advance(float seconds,Input input);
    size_t nodes() const {return cells.size();}
    const std::vector<Vec>& entryPoints() const {return doors;}
    int alive() const;
private:
    const Retail& assets;
    std::minstd_rand rng;
    std::vector<std::string> bag;
    int dropsThisRound=0,earned=0;
    float dropStep=0,nextDrop=0;
    void score(int base);
    void dropAt(Vec p);
    void updatePickups();
    Vec humanFeet{};
    Camera humanView{};
    unsigned manaTicks=0;
    Vec pullStart{},pullTop{},pullEnd{};
    bool aimHeld=false;
    bool startPull(int hook);
    void advancePull();
    std::set<int> usedBasins;
    void endBeast();
    bool beastInput(Input& input);
    void collect(const std::string& type);
    struct Cell { Vec p; std::vector<int> edges; int next=-1; };
    struct Search {
        static constexpr int half=15,side=2*half+1;
        int ids[side][side]{};
        std::vector<std::pair<int,int>> queue;
        std::vector<Cell> cells;
        size_t cursor=0;
    } search;
    float retry=0;
    std::vector<Cell> cells;
    std::vector<Vec> doors;
    Vec spawn,anchor{};
    bool alley=true;
    void buildAlley();
    void startArea();
    void beginSearch();
    void advanceSearch(size_t budget);
    void activate(const std::string& flag);
    void entrances();
    bool blocked(Vec a,Vec b) const;
    int serial=0,goal=-1;
    int otherMag=0,otherReserve=0,queued=0;
    void swapGun();
    float cooldown=0,spawnDelay=0,healDelay=0,invincible=0,accumulator=0;
    Input pending{};
    void navigate();
    int nearest(Vec p) const;
    void tick(Input input);
    void fight(bool slash);
    void updateAmbush(float previous,const MapProgram::Ambush& ambush,
                      const std::vector<World::Placement>& points);
    std::vector<int> defenseBag;
    void spawnKeeper(World::Placement portal,int index,bool defender);
    void updateRitual(float previous);
    void pursue(Enemy& e);
};
}
