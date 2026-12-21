#pragma once
#include "solo.h"

namespace t7 {
class Actors {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Actors(const World&,const Catalog&);
    ~Actors();
    void draw(Scene&,const Solo&,int width,int height,bool textures=true);
};
}
