#pragma once
#include "world.h"
namespace t7 {
class Walker {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Walker(const World& world);
    ~Walker();
    Vec feet() const;
    Vec eye() const;
    bool grounded() const;
    void reset(Vec spawn);
    void move(float seconds,float vx,float vy,bool jump=false);
};
}
