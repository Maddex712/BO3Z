#pragma once
#include "world.h"
#include <span>
namespace t7 {
// Coordinates are in map units, yaw and pitch are in radians.
struct Camera { Vec eye; float yaw=0,pitch=0,zoom=1; };
unsigned sceneProgram(const char* vertex,const char* fragment);
class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    // Requires a current GLES3 context throughout its lifetime.
    Scene(const World& world,const Catalog& catalog);
    ~Scene();
    unsigned draw(const Camera& camera,int width,int height,bool textured=true,
                  const std::function<void(float,float)>& actors={},std::span<const Vec> pickupLights={},
                  bool crateBroken=false,bool restart=false,bool reviveOn=false,const Vec* ritual=nullptr,
                  float grateOffset=0);
    size_t textures() const;
};
}
