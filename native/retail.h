#pragma once
#include "world.h"
#include <map>
namespace t7 {
enum class Cue { shot,empty,load,hit,kill,hurt,swing,round,death,growl,buy,burstShot,burstLoad,
                 latch,shellsOut,shellsIn,close,magOut,slideBack,slideForward,reviveOpen,reviveClose,
                 grab,drop,doubleOff,instaKill,maxAmmo,nuke,beastStart,smash,zap,lunge,count };
static_assert(int(Cue::count)<=32,"Android sound events must fit in one jint");
struct Clip {
    float fps{};
    std::vector<Pose> frames;
    std::vector<std::pair<float,Cue>> events;
    const Pose& sample(float fraction) const;
};
struct Retail {
    Clip walk,alternate,attack,death;
    std::array<Clip,2> beastIdle,beastStrike,beastRaise,beastRun;
    Clip beastShock,keyIdle;
    Clip idle,fire,reload,burstIdle,burstFire,burstReload,burstEmpty,melee;
    Bytes font;
    std::map<std::string,Texture> hud;
    Retail(const World&,int commonFd,int uiFd);
    const Pose& pose(int id,float stride,float windup,float fall) const;
    Vec head(int id,float stride,float windup) const;
};
struct Sample {std::string name; uint64_t offset; unsigned length;bool level=false;};
std::vector<Sample> samples(int fd,int levelFd);
}
