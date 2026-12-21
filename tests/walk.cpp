#include "walk.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace t7;

void box(World& w,Vec a,Vec b) {
    w.brushes.push_back({a,b,{a,{b[0],a[1],a[2]},{b[0],b[1],a[2]},{a[0],b[1],a[2]}}});
}
void near(float value,float expected,const char* test,float tolerance=.1f) {
    if(!std::isfinite(value) || std::abs(value-expected)>tolerance)
        throw std::runtime_error(std::string(test)+" got "+std::to_string(value));
}
int main() try {
    World w;
    w.spawns={{0,0,16}};
    box(w,{-250,-250,-8},{250,250,0});
    box(w,{80,-150,0},{81,150,110});
    box(w,{-120,-25,0},{-45,25,12});
    box(w,{-30,60,78},{30,120,100});
    box(w,{38,-120,0},{39,-80,110});
    w.brushes.back().solid=false;
    Walker player(w);
    near(player.trace({0,-100,60},{1,0,0},200),38,"player clip blocks movement");
    near(player.shotTrace({0,-100,60},{1,0,0},200),80,"lightning stops at solid wall beyond player clip");
    near(player.feet()[2],0,"spawn");
    near(player.trace(player.eye(),{1,0,0},200),80,"bullet stops at wall");
    near(player.trace(player.eye(),{0,-1,0},200),200,"clear shot");
    Vec inside{77,0,0},platform{-80,0,0};
    if(player.stand(inside) || !player.stand(platform)) throw std::runtime_error("Bad AI clearance");
    near(platform[2],12,"navigation floor");
    player.move(.25f,330,0);
    near(player.feet()[0],66,"thin wall");
    player.move(.25f,180,150);
    near(player.feet()[0],66,"slide x");
    near(player.feet()[1],37.5,"slide y",1.4);
    player.reset(w.spawns[0]);
    player.move(.25f,-250,0);
    near(player.feet()[2],12,"step up");
    player.move(.25f,250,0);
    near(player.feet()[2],0,"step down");
    player.reset({0,90,16});
    player.move(.08f,0,0,true);
    if(player.feet()[2]>8.001f) throw std::runtime_error("Ceiling penetration");
    player.reset(w.spawns[0]);
    player.move(.25f,0,0,true);
    near(player.feet()[2],38,"jump",1.5f);
    for(int i=0;i<5;i++) player.move(.1f,0,0);
    near(player.feet()[2],0,"landing");
    for(int i=0;i<20;i++) player.move(.2f,0,-300);
    near(player.feet()[1],-259,"edge guard",3);
    if(!player.grounded()) throw std::runtime_error("Lost ground at edge");
    std::cout<<"PASS spawn, thin wall, slide, steps, ceiling, jump, landing and edge guard\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
