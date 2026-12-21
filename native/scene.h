#pragma once
#include "world.h"
namespace t7 {
// Coordinates are in map units, yaw and pitch are in radians.
struct Camera { Vec eye; float yaw=0,pitch=0; };
class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    // Requires a current GLES3 context throughout its lifetime.
    Scene(const World& world,const Catalog& catalog);
    ~Scene();
    unsigned draw(const Camera& camera,int width,int height,bool textured=true);
    size_t textures() const;
};
}
