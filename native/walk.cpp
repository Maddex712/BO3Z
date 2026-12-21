#include "walk.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace t7 {
namespace {
using namespace std;
constexpr float radius=14, height=70, step=16, gravity=800, tick=1.f/120;
struct Triangle { Vec a,b,c; };
Vec sub(Vec a,Vec b) {return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
float det(Vec a,Vec b) {return a[0]*b[1]-a[1]*b[0];}
float square(float x){return x*x;}
int cell(float x) {return int(floor(x/64));}
uint64_t key(int x,int y) {return (uint64_t(uint32_t(x))<<32)|uint32_t(y);}
bool solid(const Material& m) {
    if(m.overlay || m.hidden) return false;
    for(auto tag:{"decal","foliage","newspaper","grass_","puddle","raindrops","wire_","cable_","fxanim"})
        if(m.name.find(tag)!=string::npos) return false;
    return true;
}
// Clip the triangle to the player's vertical span before projecting its edges.
// This leaves head clearance below arches and permits stepping over low risers.
int clip(const Vec* in,int n,Vec* out,float plane,bool above) {
    int count=0;
    for(int i=0;i<n;i++) {
        Vec a=in[i],b=in[(i+1)%n];
        bool ia=above?a[2]>=plane:a[2]<=plane;
        bool ib=above?b[2]>=plane:b[2]<=plane;
        if(ia) out[count++]=a;
        if(ia!=ib) {
            float t=(plane-a[2])/(b[2]-a[2]);
            out[count++]={a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,plane};
        }
    }
    return count;
}
struct Ref {unsigned index,transform;};
struct Contact {Triangle tri;bool flat;};
}
struct Walker::Impl {
    const World& w;
    unordered_map<uint64_t,vector<Ref>> grid;
    unordered_map<uint64_t,vector<Ref>> stairGrid;
    vector<Triangle> stairFaces;
    void stairs(const vector<Vec>& pose,const set<string>& flags) {
        cache=false;
        stairFaces.clear();stairGrid.clear();
        auto face=[&](Vec a,Vec b,Vec c) {
            Ref r{unsigned(stairFaces.size()),~1u};
            stairFaces.push_back({a,b,c});
            int x0=cell(min({a[0],b[0],c[0]})-32),x1=cell(max({a[0],b[0],c[0]})+32);
            int y0=cell(min({a[1],b[1],c[1]})-32),y1=cell(max({a[1],b[1],c[1]})+32);
            for(int x=x0;x<=x1;x++)for(int y=y0;y<=y1;y++)stairGrid[key(x,y)].push_back(r);
        };
        auto transform=[](const World::Placement& t,Vec v)->Vec {
            float c=cos(t.yaw),s=sin(t.yaw);
            return {t.pos[0]+c*v[0]-s*v[1],t.pos[1]+s*v[0]+c*v[1],t.pos[2]+v[2]};
        };
        for(auto& [_,stair]:w.stairs) {
            if(!flags.contains(stair.flag)) {
                // Use the closed scissor gate's full span, including the
                // gaps between bars. The animated treads are below ground.
                for(auto& gate:stair.gates) {
                    Vec a=transform(gate,{-64,0,-2}),b=transform(gate,{64,0,-2});
                    Vec c=transform(gate,{64,0,56}),d=transform(gate,{-64,0,56});
                    face(a,b,c);face(a,c,d);
                }
                continue;
            }
            auto& ids=w.stairClip.indices;
            auto point=[&](size_t i){return transform(stair.base,pose.at(ids.at(i)));};
            for(size_t i=0;i<ids.size();i+=3)face(point(i),point(i+1),point(i+2));
        }
    }
    // Large walls and sky-facing floors cover too many fine cells. Keep
    // them in 1024-unit buckets with the same apron as the 64-unit grid.
    unordered_map<uint64_t,vector<Ref>> coarse;
    // Index instance bounds once. Expand their triangles into collision
    // cells only in the tiles visited by the player, AI or a shot trace.
    struct Tile {
        vector<const Surface*> props;
        mutable unordered_map<uint64_t,vector<Ref>> cells;
        mutable uint64_t last=0;
    };
    unordered_map<uint64_t,Tile> tiles;
    mutable uint64_t serial=0;
    mutable vector<const Tile*> active;
    template<class F> void visit(int x,int y,F fn) const {
        auto k=key(x,y);
        auto step=stairGrid.find(k);
        if(step!=stairGrid.end())for(auto ref:step->second)fn(ref);
        auto it=grid.find(k);
        if(it!=grid.end())for(auto ref:it->second)fn(ref);
        auto large=coarse.find(key(int(floor(x/16.f)),int(floor(y/16.f))));
        if(large!=coarse.end())for(auto ref:large->second)fn(ref);
        int tx=int(floor(x/4.f)),ty=int(floor(y/4.f));
        auto found=tiles.find(key(tx,ty));
        if(found==tiles.end())return;
        auto& tile=found->second;
        if(!tile.last) {
            if(active.size()>=64) {
                auto old=min_element(active.begin(),active.end(),[](auto a,auto b){return a->last<b->last;});
                (*old)->cells.clear();(*old)->last=0;
                active.erase(old);
            }
            active.push_back(&tile);
            for(auto s:tile.props)for(unsigned i=s->first;i<s->first+s->count;i+=3) {
                Ref r{i,s->transform};
                auto [a,b,c]=triangle(r);
                int x0=max(tx*4,cell(min({a[0],b[0],c[0]})-32));
                int y0=max(ty*4,cell(min({a[1],b[1],c[1]})-32));
                int x1=min(tx*4+3,cell(max({a[0],b[0],c[0]})+32));
                int y1=min(ty*4+3,cell(max({a[1],b[1],c[1]})+32));
                for(int i=x0;i<=x1;i++)for(int j=y0;j<=y1;j++) tile.cells[key(i,j)].push_back(r);
            }
        }
        tile.last=++serial;
        auto props=tile.cells.find(k);
        if(props!=tile.cells.end())for(auto r:props->second)
            if(!broken || !w.keyCrate.contains(r.transform))fn(r);
    }
    vector<Triangle> brushFaces;
    vector<bool> solidFace;
    vector<Contact> local;
    Vec pos{},spawn{},anchor{};
    float grateOffset=0;
    size_t grateFirst=0,grateEnd=0;
    float vz=0,remainder=0;
    bool grounded=false,cache=false,broken=false;
    Vec vertex(unsigned i,unsigned transform) const {
        auto p=w.vertices[w.indices[i]].position;
        if(!transform) return p;
        const auto& m=w.transforms[transform];
        Vec r=m.origin;
        if(transform==w.canalTransform)r[2]+=grateOffset;
        for(int j=0;j<3;j++) r[j]+=m.x[j]*p[0]+m.y[j]*p[1]+m.z[j]*p[2];
        return r;
    }
    Triangle triangle(Ref ref) const {
        auto [i,t]=ref;
        if(t==~0u) {
            auto tri=brushFaces[i];
            if(i>=grateFirst && i<grateEnd) {
                tri.a[2]+=grateOffset;tri.b[2]+=grateOffset;tri.c[2]+=grateOffset;
            }
            return tri;
        }
        if(t==~1u) return stairFaces[i];
        return {vertex(i,t),vertex(i+1,t),vertex(i+2,t)};
    }
    explicit Impl(const World& world):w(world) {
        auto insert=[&](Ref r){
                auto [a,b,c]=triangle(r);
                int x0=cell(min({a[0],b[0],c[0]})-32),x1=cell(max({a[0],b[0],c[0]})+32);
                int y0=cell(min({a[1],b[1],c[1]})-32),y1=cell(max({a[1],b[1],c[1]})+32);
                if((x1-x0+1)*(y1-y0+1)>100) {
                    for(int x=int(floor(x0/16.f));x<=int(floor(x1/16.f));x++)
                        for(int y=int(floor(y0/16.f));y<=int(floor(y1/16.f));y++)coarse[key(x,y)].push_back(r);
                    return;
                }
                for(int x=x0;x<=x1;x++) for(int y=y0;y<=y1;y++) grid[key(x,y)].push_back(r);
        };
        for(auto& s:w.surfaces) {
            if(!solid(w.materials.at(s.object==~0u?s.material:s.object))) continue;
            if(s.transform) {
                auto bucket=[](float v){return int(floor(v/256.f));};
                for(int x=bucket(s.lo[0]-40);x<=bucket(s.hi[0]+40);x++)
                    for(int y=bucket(s.lo[1]-40);y<=bucket(s.hi[1]+40);y++)
                        tiles[key(x,y)].props.push_back(&s);
            } else for(unsigned i=s.first;i<s.first+s.count;i+=3) insert({i,0});
        }
        bool solidBrush=true;
        auto face=[&](Vec a,Vec b,Vec c) {
            solidFace.push_back(solidBrush);
            brushFaces.push_back({a,b,c});
            insert({unsigned(brushFaces.size()-1),~0u});
        };
        for(size_t index=0;index<w.brushes.size();index++) {
            auto& brush=w.brushes[index];
            if(index==w.canalBrush)grateFirst=brushFaces.size();
            solidBrush=brush.solid;
            auto& r=brush.rim;
            auto top=[&](Vec v){v[2]=brush.hi[2];return v;};
            for(size_t i=0;i<r.size();i++) {
                Vec a=r[i],b=r[(i+1)%r.size()];
                face(a,b,top(a));face(b,top(a),top(b));
                if(i>0 && i+1<r.size()) {
                    face(r[0],a,b);face(top(r[0]),top(a),top(b));
                }
            }
            if(index==w.canalBrush)grateEnd=brushFaces.size();
        }
    }
    float trace(Vec start,Vec d,float range,bool shot=false) const {
        auto cross=[](Vec a,Vec b)->Vec {
            return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],det(a,b)};
        };
        auto dot=[](Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
        auto test=[&](Ref ref) {
            // Player clip volumes constrain locomotion, not weapon traces.
            if(shot && ref.transform==~0u && !solidFace[ref.index])return;
            auto [a,b,c]=triangle(ref);
            auto u=sub(b,a),v=sub(c,a),h=cross(d,v);
            float denom=dot(u,h);
            if(abs(denom)<1e-6f) return;
            auto t=sub(start,a);
            float s=dot(t,h)/denom;
            if(s<0 || s>1) return;
            auto q=cross(t,u);
            float b2=dot(d,q)/denom;
            if(b2<0 || s+b2>1) return;
            float distance=dot(v,q)/denom;
            if(distance>.001f && distance<range) range=distance;
        };
        uint64_t previous=0;
        // Each grid cell includes a 32-unit apron, so a stride <=32 cannot
        // miss a triangle at a corner or at the endpoint.
        for(float t=0;t<=range;t+=32) {
            auto k=key(cell(start[0]+d[0]*t),cell(start[1]+d[1]*t));
            if(t && previous==k) continue;
            previous=k;
            visit(cell(start[0]+d[0]*t),cell(start[1]+d[1]*t),test);
        }
        return range;
    }
    void refresh(Vec pos) {
        if(cache && abs(pos[0]-anchor[0])<12 && abs(pos[1]-anchor[1])<12 &&
           abs(pos[2]-anchor[2])<32) return;
        local.clear();
        anchor=pos;
        cache=true;
        auto add=[&](Ref ref){
            auto [a,b,c]=triangle(ref);
            if(min({a[2],b[2],c[2]})>pos[2]+115 || max({a[2],b[2],c[2]})<pos[2]-90) return;
            for(int j=0;j<2;j++)
                if(min({a[j],b[j],c[j]})>pos[j]+32 || max({a[j],b[j],c[j]})<pos[j]-32) return;
            auto u=sub(b,a),v=sub(c,a);
            float nz=det(u,v),nx=u[1]*v[2]-u[2]*v[1],ny=u[2]*v[0]-u[0]*v[2];
            if(square(nx)+square(ny)+square(nz)<1e-10f) return;
            local.push_back({{a,b,c},square(nz)>=square(nx)+square(ny)});
        };
        visit(cell(pos[0]),cell(pos[1]),add);
    }
    // Sample the footprint, not just its center, at ledges and stair edges.
    float level(Vec p,float lo,float hi,bool down) const {
        float best=down?-1e6f:1e6f;
        for(auto& contact:local) {
            if(!contact.flat) continue;
            const auto& [a,b,c]=contact.tri;
            if(max({a[2],b[2],c[2]})<lo || min({a[2],b[2],c[2]})>hi) continue;
            auto u=sub(b,a),v=sub(c,a);
            float determinant=det(u,v);
            for(auto offset: {Vec{},Vec{9,0,0},Vec{-9,0,0},Vec{0,9,0},Vec{0,-9,0}}) {
                auto q=sub(sub(p,offset),a);
                float s=det(q,v)/determinant,t=det(u,q)/determinant;
                if(s<-.0001f || t<-.0001f || s+t>1.0001f) continue;
                float z=a[2]+s*u[2]+t*v[2];
                if(z>=lo && z<=hi) best=down?max(z,best):min(z,best);
            }
        }
        return best;
    }
    void slide(Vec& p,float bottom) const {
        for(int pass=0;pass<5;pass++) {
            float best=radius*radius,dx=0,dy=0;
            for(auto& contact:local) {
                if(contact.flat) continue;
                auto& [a,b,c]=contact.tri;
                if(max({a[2],b[2],c[2]})<bottom || min({a[2],b[2],c[2]})>p[2]+height) continue;
                Vec tri[3]={a,b,c},tmp[6],poly[6];
                int count=clip(tri,3,tmp,bottom,true);
                count=clip(tmp,count,poly,p[2]+height,false);
                for(int i=0;i<count;i++) {
                    Vec v=sub(poly[(i+1)%count],poly[i]),q=sub(p,poly[i]);
                    float t=clamp((v[0]*q[0]+v[1]*q[1])/max(1e-9f,square(v[0])+square(v[1])),0.f,1.f);
                    float x=q[0]-v[0]*t,y=q[1]-v[1]*t,d=square(x)+square(y);
                    if(d<best && d>1e-10f) {best=d;dx=x;dy=y;}
                }
            }
            if(best>=radius*radius) break;
            float adjust=(radius+.001f)/sqrt(best)-1;
            p[0]+=dx*adjust;p[1]+=dy*adjust;
        }
    }
    void reset(Vec start) {
        pos=spawn=start;
        cache=false;
        refresh(pos);
        float floorZ=level(pos,pos[2]-64,pos[2]+2,true);
        if(floorZ<-99999) throw runtime_error("No walkable floor under spawn");
        pos[2]=floorZ;
        grounded=true;
        vz=0;remainder=0;
    }
    void advance(float vx,float vy) {
        refresh(pos);
        Vec next=pos;
        next[0]+=vx*tick;next[1]+=vy*tick;
        float lift=grounded?step:0;
        slide(next,pos[2]+lift+.05f);
        if(abs(next[0]-pos[0])>6 || abs(next[1]-pos[1])>6) next=pos;
        // Some storefronts end at a gap in the render mesh. Keep an unsupported
        // step from taking the player into the void, allowing motion along it.
        auto support=[&](Vec q){return level(q,pos[2]-90,pos[2]+lift+.05f,true)>-1e5f;};
        if(!support(next)) {
            Vec x{next[0],pos[1],pos[2]},y{pos[0],next[1],pos[2]};
            next=support(x)?x:(support(y)?y:pos);
        }
        float ceiling=level(next,pos[2]+height-.05f,pos[2]+height+step+5,false);
        float floorZ=level(next,pos[2]-32,pos[2]+lift+.05f,true);
        if(floorZ+height>ceiling) {next=pos;floorZ=pos[2];}
        vz=max(-750.f,vz-gravity*tick);
        float z=pos[2]+vz*tick;
        if(z+height>ceiling) {z=ceiling-height;vz=min(vz,0.f);}
        if(vz<=0 && z<=floorZ+(grounded?step:0)) {
            z=floorZ;grounded=true;vz=0;
        } else grounded=false;
        next[2]=z;
        pos=next;
        if(pos[2]<spawn[2]-1200) reset(spawn);
    }
};
Walker::Walker(const World& w):impl(make_unique<Impl>(w)){reset(w.spawns.at(0));}
Walker::~Walker()=default;
void Walker::moveGrate(float offset) {
    if(impl->grateOffset==offset)return;
    // The brush only travels vertically. Its indexed XY cells stay valid.
    impl->grateOffset=offset;
    impl->cache=false;
}
void Walker::breakCrate(bool broken) {
    impl->broken=broken;impl->cache=false;
}
void Walker::stairs(const vector<Vec>& pose,const set<string>& flags){impl->stairs(pose,flags);}
void Walker::reset(Vec p){impl->reset(p);}
Vec Walker::feet() const{return impl->pos;}
Vec Walker::eye() const{auto p=feet();p[2]+=60;return p;}
bool Walker::grounded() const{return impl->grounded;}
bool Walker::clearPull(Vec start,Vec end) const {
    auto d=sub(end,start);
    float len=hypot(d[0],d[1],d[2]);
    if(len<.01f)return true;
    for(auto& v:d)v/=len;
    // Sweep the player's center and both shoulders along the pull.
    float side=(radius-2)/max(.001f,hypot(d[0],d[1]));
    for(float z:{5.f,height*.5f,height-3})for(float s:{0.f,side,-side}) {
        Vec p{start[0]-s*d[1],start[1]+s*d[0],start[2]+z};
        if(impl->trace(p,d,len)<len-.01f)return false;
    }
    return true;
}
void Walker::pull(Vec p,bool landed) {
    impl->pos=p;impl->grounded=landed;
    impl->vz=impl->remainder=0;
}
float Walker::trace(Vec p,Vec d,float range) const{return impl->trace(p,d,range);}
float Walker::shotTrace(Vec p,Vec d,float range) const{return impl->trace(p,d,range,true);}
bool Walker::stand(Vec& p) {
    impl->refresh(p);
    auto q=p;
    q[2]=impl->level(p,p[2]-24,p[2]+step,true);
    if(q[2]<p[2]-24 || impl->level(q,q[2]+step,q[2]+height,false)<q[2]+height) return false;
    impl->slide(q,q[2]+step+.05f);
    if(hypot(q[0]-p[0],q[1]-p[1])>.5f) return false;
    p=q;
    return true;
}
void Walker::move(float seconds,float vx,float vy,bool jump) {
    if(jump && impl->grounded){impl->vz=255;impl->grounded=false;}
    impl->remainder+=clamp(seconds,0.f,.25f);
    while(impl->remainder>=tick) {
        impl->remainder-=tick;
        impl->advance(clamp(vx,-330.f,330.f),clamp(vy,-330.f,330.f));
    }
}
}
