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
    // Queries use the same solid triangles and brush hulls as the player.
    float trace(Vec start,Vec unitDirection,float range) const;
    float shotTrace(Vec start,Vec unitDirection,float range) const;
    bool stand(Vec& feet);
    bool clearPull(Vec start,Vec end) const;
    void pull(Vec feet,bool landed);
    void reset(Vec spawn);
    void breakCrate(bool broken);
    void moveGrate(float offset);
    void stairs(const std::vector<Vec>& openPose,const std::set<std::string>& flags);
    void move(float seconds,float vx,float vy,bool jump=false);
};
}
