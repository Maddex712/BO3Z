#pragma once
#include "solo.h"
#include "retail.h"

namespace t7 {
class Actors {
    struct Impl;
    std::unique_ptr<Impl> impl;
    const Retail& assets;
public:
    Actors(const World&,const Catalog&,const Retail&);
    void panels(const Solo&,int width,int height);
    ~Actors();
    void draw(Scene&,const Solo&,int width,int height,bool textures=true);
};
}
