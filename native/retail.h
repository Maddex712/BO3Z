#pragma once
#include "world.h"
#include <map>
namespace t7 {
enum class Cue { shot,empty,load,hit,kill,hurt,swing,round,death,growl,buy,burstShot,burstLoad,
                 latch,shellsOut,shellsIn,close,magOut,slideBack,slideForward,reviveOpen,reviveClose,
                 grab,drop,doubleOff,instaKill,maxAmmo,nuke,beastStart,smash,zap,lunge,
                 grappleFire,grappleHit,grapplePull,grappleRetract,machineStart,machineLoop,
                 stairLatch,stairLeft,stairRight,step0,step1,step2,step3,step4,step5,
                 craneMove,craneCreak,craneRelease,craneReturn,crateImpact,memento,place,
                 portalStart,portalEnd,keeperHit,keeperDeath,ritualStart,ritualEnd,barrierUp,barrierDown,worm,ritualDeath,
                 ritualHum,keyRecombine,keyPoof,wormLoop,bigBreak,count };
static_assert(int(Cue::count)<=96,"Android sound events must fit in three jints");
struct Clip {
    float fps{};
    std::vector<Pose> frames;
    std::vector<std::pair<float,Cue>> events;
    float duration() const {return (frames.size()-1)/fps;}
    const Pose& sample(float fraction) const;
};
struct Retail {
    Clip walk,alternate,attack,death;
    std::array<Clip,2> beastIdle,beastStrike,beastRaise,beastRun;
    Clip beastShock,keyIdle,boxStart,boxIdle,stairsOpen,grillOpen,crane,cargo;
    Clip canalBreak;
    std::vector<std::pair<float,float>> cargoVisibility,canalVisibility;
    std::vector<Vec> stairFloor;
    Clip grappleOut,grapplePull,grappleIn,keeperRun,keeperAttack;
    Clip ritualStart,ritualLoop,ritualFast,ritualEnd,ritualIdle;
    Clip victimIntro,victimLoop,victimOutro,wormIdle;
    Clip partnerIntro,partnerLoop,partnerOutro;
    float victimExit=0,keyVanish=0,humStart=0,humStop=0;
    float wormReveal() const {return victimExit+.25f;}
    struct RitualFrame {
        const Pose* key=nullptr;
        Pose victim,worm,pen;
    };
    RitualFrame ritualFrame(const World& world,const MapProgram::Ritual& state,float time) const;
    Vec keeperHead{};
    float keeperStrike=0,keeperTravel=0;
    const Pose& keeperPose(float travel,float swing) const;
    Vec keeperAim(float travel,float swing) const;
    Clip idle,fire,reload,burstIdle,burstFire,burstReload,burstEmpty,melee;
    Bytes font;
    std::map<std::string,Texture> hud;
    Retail(const World&,int commonFd,int uiFd);
    const Pose& pose(int id,float stride,float windup,float fall) const;
    Vec head(int id,float stride,float windup) const;
    Pose anchorClaw(const ViewModel& rig,const Pose& clip,Vec target,float reach) const;
};
struct Sample {
    std::string name;
    uint64_t offset;
    unsigned length;
    bool level=false;
    uint64_t pcmBytes=0;
};
std::vector<Sample> samples(int fd,int levelFd);
}
