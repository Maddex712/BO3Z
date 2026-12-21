#include "solo.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>
using namespace std;

namespace t7 {
namespace {
constexpr float dt=1.f/60;
float distance(Vec a,Vec b) {return hypot(a[0]-b[0],a[1]-b[1]);}
Vec delta(Vec a,Vec b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
float dot(Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
void decay(float& v){v=max(0.f,v-dt);}
}

Solo::Solo(Walker& w,const World& world,const Retail& source):player(w),assets(source),spawn(world.spawns.at(0)) {
    player.reset(spawn);
    wall=world.wallBuy;
    auto origin=player.feet();
    // Flood only the ground layer connected to the start alley. Candidate
    // edges must support a standing player halfway across as well.
    constexpr int nx=65,ny=27;
    int grid[ny][nx]{};
    for(int y=0;y<ny;++y) for(int x=0;x<nx;++x) {
        Vec p{origin[0]+(x-19)*20,origin[1]+(y-11)*20,origin[2]};
        if(!player.stand(p)) continue;
        grid[y][x]=1+int(cells.size());
        cells.push_back({p,{}});
        for(auto [a,b]:{pair{x-1,y},pair{x,y-1},pair{x-1,y-1},pair{x+1,y-1}}) {
            if(a<0 || a>=nx || b<0 || !grid[b][a]) continue;
            int i=grid[b][a]-1;
            auto q=cells[i].p;
            if(abs(q[2]-p[2])>16) continue;
            Vec mid{(p[0]+q[0])*.5f,(p[1]+q[1])*.5f,(p[2]+q[2])*.5f};
            if(!player.stand(mid) || abs(mid[2]-q[2])>16 || abs(mid[2]-p[2])>16) continue;
            cells[i].edges.push_back(int(cells.size())-1);
            cells.back().edges.push_back(i);
        }
    }
    if(cells.empty()) throw runtime_error("No walkable alley");
    for(auto& c:cells) c.next=0;
    navigate();
    for(auto p:world.entrances) {
        auto door=cells[nearest(p)].p;
        if(find(doors.begin(),doors.end(),door)==doors.end()) doors.push_back(door);
    }
    if(doors.empty()) throw runtime_error("No starting zone enemy spawns");
    reset();
}
int Solo::nearest(Vec p) const {
    int best=-1;
    float d=1e9f;
    for(int i=0;i<int(cells.size());++i) {
        auto& c=cells[i];
        if(c.next<0) continue;
        auto u=delta(p,c.p);
        float score=dot(u,u);
        if(score<d){d=score;best=i;}
    }
    return best;
}
void Solo::navigate() {
    int i=nearest(player.feet());
    if(goal==i) return;
    goal=i;
    for(auto& c:cells) c.next=-1;
    using Step=pair<float,int>;
    priority_queue<Step,vector<Step>,greater<Step>> q;
    vector<float> cost(cells.size(),1e9f);
    cost[i]=0;
    cells[i].next=i;
    q.emplace(0,i);
    while(!q.empty()) {
        auto [d,a]=q.top();q.pop();
        if(d>cost[a]) continue;
        for(int j:cells[a].edges) {
            float next=d+distance(cells[a].p,cells[j].p);
            if(next>=cost[j]) continue;
            cells[j].next=a;cost[j]=next;q.emplace(next,j);
        }
    }
}
void Solo::reset() {
    player.reset(spawn);
    camera={player.eye(),0,0};
    round=1;kills=serial=0;points=500;health=100;remaining=6;mag=8;reserve=32;
    reload=kick=hit=hurt=knife=aim=bob=pace=nextRound=outside=elapsed=0;
    cooldown=healDelay=invincible=accumulator=0;
    pending={};lethal=headshot=false;
    ownsBurst=burst=false;otherMag=otherReserve=queued=0;
    announcement=3;spawnDelay=.65f;
    enemies.clear();sounds={Cue::round};
    navigate();
}
bool Solo::atWall() const {
    auto q=delta(wall,camera.eye);
    float d=distance(wall,camera.eye);
    return d<96 && abs(q[2])<50 && q[0]*cos(camera.yaw)+q[1]*sin(camera.yaw)>d*.55f;
}
void Solo::swapGun() {
    swap(otherMag,mag);swap(otherReserve,reserve);
    burst=!burst;
    queued=0;reload=kick=0;cooldown=.28f;
    sounds.push_back(Cue::buy);
}
int Solo::alive() const {
    return count_if(enemies.begin(),enemies.end(),[](auto& e){return e.health>0;});
}
Vec Solo::head(const Enemy& e) const {
    auto [x,y,z]=assets.head(e.id,e.stride,e.windup);
    return {e.feet[0]+x*cos(e.yaw)-y*sin(e.yaw),e.feet[1]+x*sin(e.yaw)+y*cos(e.yaw),e.feet[2]+z};
}
void Solo::fight(bool slash) {
    float y=camera.yaw,p=camera.pitch;
    Vec d{cos(y)*cos(p),sin(y)*cos(p),sin(p)};
    float range=slash?76:1600;
    Enemy* victim=nullptr;
    bool head=false;
    for(auto& e:enemies) if(e.health>0) {
        for(auto [z,r]:{pair{65.f,6.f},pair{52.f,11.f},pair{38.f,10.f},pair{23.f,9.f},pair{9.f,8.f}}) {
            Vec v=delta(e.feet,camera.eye);
            v[2]+=z;
            if(z==65)v=delta(this->head(e),camera.eye);
            float a=dot(v,d);
            float disc=r*r-dot(v,v)+a*a;
            if(slash) disc+=16*16;
            if(a<=0 || disc<0) continue;
            float t=max(.01f,a-sqrt(disc));
            if(t>=range) continue;
            victim=&e;head=z==65;range=t;
        }
    }
    if(!victim || player.trace(camera.eye,d,range)<range) return;
    victim->health-=slash?150:burst?(head?240:80):(head?210:64);
    victim->hurt=.14f;
    hit=.18f;headshot=head && !slash;lethal=victim->health<=0;
    if(lethal) {
        kills++;
        points+=slash?130:head?100:60;
        sounds.push_back(Cue::kill);
    } else {points+=10;sounds.push_back(Cue::hit);}
}
void Solo::pursue(Enemy& e) {
    decay(e.hurt);decay(e.cooldown);
    if(e.health<=0){e.fall+=dt;return;}
    Vec p=player.feet();
    float gap=distance(p,e.feet);
    auto visible=[&] {
        Vec v=delta(p,e.feet),o=e.feet;o[2]+=46;
        float n=sqrt(dot(v,v));
        if(n<.01f) return true;
        for(float& x:v)x/=n;
        return player.trace(o,v,n)>=n;
    };
    if(e.windup>0) {
        decay(e.windup);
        if(!e.windup && gap<55 && !invincible && abs(p[2]-e.feet[2])<55 && visible()) {
            health=max(0,health-34);
            hurt=.55f;healDelay=3.5f;invincible=.42f;
            sounds.push_back(health?Cue::hurt:Cue::death);
        }
        return;
    }
    if(gap<43 && visible()) {
        e.yaw=atan2(p[1]-e.feet[1],p[0]-e.feet[0]);
        if(!e.cooldown){e.windup=.39f;e.cooldown=1.2f;sounds.push_back(Cue::swing);}
        return;
    }
    int node=nearest(e.feet);
    Vec target=cells[cells[node].next].p;
    if(node==goal || (gap<65 && visible())) target=p;
    auto v=delta(target,e.feet);
    float norm=max(.1f,hypot(v[0],v[1]));
    float speed=min(124,45+7*round+(e.id%3)*4)*(e.hurt>0?.3f:1.f);
    float dx=v[0]/norm,dy=v[1]/norm;
    for(auto& other:enemies) if(&other!=&e && other.health>0) {
        float space=distance(other.feet,e.feet);
        if(space>0 && space<27) {
            float w=(27-space)/27/space;
            dx+=(e.feet[0]-other.feet[0])*w;
            dy+=(e.feet[1]-other.feet[1])*w;
        }
    }
    float step=speed*dt/max(1.f,hypot(dx,dy));
    Vec next=e.feet;
    next[0]+=step*dx;next[1]+=step*dy;
    // Follow cell centers when avoidance steers the group into scenery.
    if(!player.stand(next)) {
        next=e.feet;
        auto path=delta(cells[node].p,e.feet);
        if(distance(e.feet,cells[node].p)<2) path=v;
        float k=min(1.f,speed*dt/max(.01f,hypot(path[0],path[1])));
        next[0]+=path[0]*k;next[1]+=path[1]*k;
        if(!player.stand(next)) next=e.feet;
    }
    float travel=distance(next,e.feet);
    e.stuck=travel<.1f?e.stuck+dt:0;
    if(e.stuck>1) {next=cells[node].p;e.stuck=0;}
    float turn=atan2(v[1],v[0])-e.yaw;
    e.yaw+=clamp(atan2(sin(turn),cos(turn)),-.12f,.12f);
    e.stride+=travel*.096f;
    e.feet=next;
}
void Solo::tick(Input input) {
    if(!health) return;
    elapsed+=dt;
    decay(hurt);decay(healDelay);decay(invincible);decay(hit);decay(announcement);
    decay(cooldown);decay(kick);decay(knife);
    if(!healDelay) health=min(100,health+1);
    if(reload>0) {
        const auto& clip=burst?(mag?assets.burstReload:assets.burstEmpty):assets.reload;
        float before=1-reload/1.65f;
        decay(reload);
        for(auto [time,event]:clip.events)
            if(before<time && time<=1-reload/1.65f)sounds.push_back(event);
        if(!reload) {int n=min(capacity()-mag,reserve);mag+=n;reserve-=n;}
    }
    if(input.interact && atWall()) {
        if(!ownsBurst && points>=500) {
            points-=500;ownsBurst=true;otherMag=15;otherReserve=120;
            swapGun();
        } else if(ownsBurst && points>=250 && (burst?reserve:otherReserve)<120) {
            (burst?reserve:otherReserve)=120;
            points-=250;sounds.push_back(Cue::buy);
        }
    } else if(input.swapGun && ownsBurst && !cooldown) swapGun();
    if(input.supply && points>=500 && reserve<stock()) {
        reserve=stock();points-=500;sounds.push_back(Cue::buy);
    }
    if(input.melee && !cooldown) {
        queued=0;reload=0;knife=.45f;cooldown=.52f;sounds.push_back(Cue::swing);fight(true);
    } else if((input.fire || queued) && !cooldown && !reload) {
        if(mag) {
            if(!queued)queued=burst?min(mag,3):1;
            --queued;mag--;cooldown=queued?.06f:burst?.24f:.16f;
            kick=.135f;sounds.push_back(burst?Cue::burstShot:Cue::shot);fight(false);
        } else {cooldown=.25f;sounds.push_back(Cue::empty);}
    }
    if((input.reload || (!mag && !cooldown)) && reserve && mag<capacity() && !reload && !knife && !queued) {
        reload=1.65f;
    }
    aim+=clamp(float(input.aim && !reload && !knife)-aim,-.12f,.12f);
    camera.zoom=1+.32f*aim;
    float y=camera.yaw,f=input.forward,r=input.right;
    float speed=(aim>.1f?104:input.sprint && f>0 && !reload?267:165)/max(1.f,hypot(f,r));
    auto was=player.feet();
    float vx=speed*(cos(y)*f+sin(y)*r),vy=speed*(sin(y)*f-cos(y)*r);
    for(auto& e:enemies) if(e.health>0) {
        float d=distance(was,e.feet);
        if(d<.001f || d>30)continue;
        float nx=(was[0]-e.feet[0])/d,ny=(was[1]-e.feet[1])/d;
        float inward=vx*nx+vy*ny;
        if(inward<0 && d+inward*dt<25) {vx-=nx*inward;vy-=ny*inward;}
    }
    player.move(dt,vx,vy,input.jump);
    float len=distance(player.feet(),was);
    bob+=len*.065f;pace+=.2f*(min(1.f,len/3)-pace);
    camera.eye=player.eye();
    navigate();
    outside=distance(player.feet(),cells[goal].p)>48?outside+dt:0;
    if(outside>4){player.reset(spawn);camera.eye=player.eye();outside=0;navigate();}
    for(auto& e:enemies) {pursue(e);if(!health)return;}
    erase_if(enemies,[](auto& e){return e.fall>2.35f;});
    if(!remaining && !alive()) {
        if(!nextRound) nextRound=5;
        decay(nextRound);
        if(!nextRound) {
            round++;remaining=min(48,4+round*2);announcement=3;spawnDelay=.35f;
            reserve=min(stock(),reserve+16);sounds.push_back(Cue::round);
        }
    }
    decay(spawnDelay);
    if(remaining && !spawnDelay && alive()<9) {
        auto spawnPoint=doors[(serial+1)%doors.size()];
        for(auto door:doors) if(distance(player.feet(),spawnPoint)<180 &&
            distance(player.feet(),door)>distance(player.feet(),spawnPoint)) spawnPoint=door;
        Vec v=delta(player.feet(),spawnPoint);
        Enemy e{spawnPoint,serial++,100+min(round-1,50)*40};
        e.yaw=atan2(v[1],v[0]);
        enemies.push_back(e);
        --remaining;spawnDelay=max(.7f,2.45f-round*.13f);
        sounds.push_back(Cue::growl);
    }
}
void Solo::advance(float seconds,Input in) {
    pending.jump|=in.jump;pending.melee|=in.melee;pending.fire|=in.fire;
    pending.supply|=in.supply;pending.reload|=in.reload;
    pending.interact|=in.interact;pending.swapGun|=in.swapGun;
    accumulator+=clamp(seconds,0.f,.25f);
    while(accumulator>=dt) {
        in.jump=pending.jump;in.melee=pending.melee;in.fire=pending.fire;
        in.supply=pending.supply;in.reload=pending.reload;
        in.interact=pending.interact;in.swapGun=pending.swapGun;
        tick(in);
        pending={};
        accumulator-=dt;
    }
}
}
