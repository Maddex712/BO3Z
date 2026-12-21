#include "solo.h"
#include <algorithm>
#include <chrono>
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

Solo::Solo(Walker& w,const World& world,const Retail& source):player(w),map(world),assets(source),spawn(world.spawns.at(0)) {
    wall=world.wallBuy;
    rng.seed(unsigned(chrono::steady_clock::now().time_since_epoch().count()));
    for(auto& [key,pickup]:map.program.pickups)
        if(!map.powerModels.contains(pickup.model))throw runtime_error("Missing registered model for "+key);
    reset();
}
void Solo::buildAlley() {
    alley=true;cells.clear();goal=-1;
    player.reset(spawn);
    anchor=player.feet();
    auto origin=anchor;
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
    entrances();
    if(doors.empty())throw runtime_error("No alley entrances");
}
void Solo::activate(const string& flag) {
    if(!flags.insert(flag).second)return;
    bool triggered;
    do {
        triggered=false;
        for(auto& [cause,effect]:scripts.triggers)
            if(flags.contains(cause))triggered|=flags.insert(effect).second;
    } while(triggered);
    scripts.resumeDistricts(flags);
    bool changed=true;
    while(changed) {
        changed=false;
        for(auto& link:scripts.links)
            if(link.enabled && flags.contains(link.flag) && activeZones.contains(link.from))
                changed|=activeZones.insert(link.to).second;
    }
}
const Gate* Solo::atGate() const {
    for(auto& gate:map.gates)if(closed(gate)) {
        auto v=delta(gate.pos,camera.eye);
        if(abs(v[2]+50)<68 && distance(camera.eye,gate.pos)<108 &&
           v[0]*cos(camera.yaw)+v[1]*sin(camera.yaw)>0)return &gate;
    }
    return nullptr;
}
bool Solo::blocked(Vec a,Vec b) const {
    for(auto& gate:map.gates) {
        auto v=delta(b,gate.pos);
        if(abs(v[0])>88 || abs(v[1])>88 || v[2]>98 || v[2]<-69 || !closed(gate))continue;
        float x=cos(gate.yaw),y=sin(gate.yaw);
        if(abs(x*v[0]+y*v[1])>78)continue;
        auto u=delta(a,gate.pos);
        float before=x*u[1]-y*u[0],after=x*v[1]-y*v[0];
        if(before*after<=0 || (abs(after)<16 && abs(before)>abs(after)))return true;
    }
    return false;
}
void Solo::selectDistrict(int value) {
    if(value<0 || value>=6)throw runtime_error("Unknown district");
    district=value;
}
void Solo::entrances() {
    doors.clear();
    auto add=[&](Vec p){
        if(find(doors.begin(),doors.end(),p)==doors.end())doors.push_back(p);
    };
    if(alley) {
        for(auto p:map.entrances)add(cells[nearest(p)].p);
    } else {
        for(auto& spot:map.spawnLocations) {
            if(!activeZones.contains(spot.name) || distance(anchor,spot.pos)>950)continue;
            auto p=cells[nearest(spot.pos)].p;
            if(distance(p,anchor)>145 && abs(spot.pos[2]-p[2])<180)add(p);
        }
        // A floor can have no nearby boarding window. Project the closest
        // active entrance onto the reachable perimeter rather than losing a wave.
        if(doors.empty()) {
            float best=1e9f;
            Vec candidate=anchor;
            for(auto& spot:map.spawnLocations)if(activeZones.contains(spot.name)) {
                for(auto& c:cells)if(c.next>=0 && distance(c.p,anchor)>95) {
                    auto v=delta(c.p,spot.pos);float d=dot(v,v);
                    if(d<best){best=d;candidate=c.p;}
                }
            }
            if(best<1e9f)add(candidate);
        }
    }
}
void Solo::beginSearch() {
    // Grow from the current floor so stairs can change height and the
    // subway doesn't attach to the street above it.
    auto root=player.feet();
    search.queue.clear();search.cells.clear();search.cursor=0;
    retry=.12f;
    if(!player.stand(root))return;
    for(auto& row:search.ids)fill(begin(row),end(row),0);
    search.queue.emplace_back(Search::half,Search::half);
    search.cells.push_back({root,{},0});
    search.ids[Search::half][Search::half]=1;
}
void Solo::advanceSearch(size_t budget) {
    // Keep pursuit on the previous connected grid until its replacement
    // is complete. A gate purchase restarts the search with new flags.
    if(search.queue.empty())return;
    auto& queue=search.queue;
    auto& local=search.cells;
    auto& ids=search.ids;
    constexpr int half=Search::half,side=Search::side;
    auto root=local.front().p;
    for(auto& i=search.cursor;i<queue.size() && budget;++i,--budget) {
        auto [x,y]=queue[i];
        for(auto [dx,dy]:{pair{1,0},pair{-1,0},pair{0,1},pair{0,-1}}) {
            int a=x+dx,b=y+dy;
            if(a<0 || b<0 || a>=side || b>=side)continue;
            auto from=local[i].p;
            int other=ids[b][a]-1;
            if(other>=0 && other<=int(i))continue;
            Vec p{root[0]+(a-half)*24,root[1]+(b-half)*24,from[2]};
            if(other>=0)p=local[other].p;
            else if(!player.stand(p))continue;
            if(abs(from[2]-p[2])>16 || blocked(from,p))continue;
            Vec mid{(from[0]+p[0])/2,(from[1]+p[1])/2,(from[2]+p[2])/2};
            if(!player.stand(mid)||abs(mid[2]-p[2])>16||abs(mid[2]-from[2])>16)continue;
            if(other<0) {
                other=local.size();ids[b][a]=other+1;
                local.push_back({p,{},0});queue.emplace_back(a,b);
            }
            local[i].edges.push_back(other);local[other].edges.push_back(i);
        }
    }
    if(search.cursor<queue.size())return;
    queue.clear();
    if(local.size()<10 && !cells.empty()){retry=.25f;return;}
    cells.swap(local);goal=-1;anchor=root;alley=false;navigate();entrances();
    for(auto& e:enemies)if(e.health>0) {
        auto p=cells[nearest(e.feet)].p;
        if(distance(p,e.feet)>72 || abs(p[2]-e.feet[2])>45) {
            // Memento guards are independent of the normal wave budget.
            if(e.keeper)continue;
            e.health=0;e.fall=3;remaining++;
        }
    }
}
void Solo::startArea() {
    static constexpr const char* names[]={"zone_start","zone_junction_start","zone_canal_A",
                                         "zone_slums_B","zone_theater_A","zone_subway_north"};
    auto zone=names[district];
    search.queue.clear();search.cells.clear();retry=0;
    scripts=map.program;
    player.moveGrate(0);
    flags.clear();activeZones={zone};
    player.stairs(assets.stairFloor,flags);
    for(auto& name:scripts.initial)activeZones.insert(name);
    if(!district) {
        player.reset(spawn);
        if(!alley || cells.empty())buildAlley();
        else {goal=-1;navigate();entrances();}
        return;
    }
    // Practice starts are selected before a fresh match. The normal start
    // always charges the gate costs and never warps to another district.
    for(auto& door:map.gates)activate(door.flag);
    activate("connect_subway_to_junction");
    for(auto& area:map.volumes)if(area.name==zone) {
        for(int ring=1;ring<=3;++ring)for(int d=40;d<=240;d+=20)for(int j=ring==1?0:1;j<=8;j++) {
            auto p=area.pos;p[2]-=d;
            if(j){p[0]+=cos(j*.785398f)*96*ring;p[1]+=sin(j*.785398f)*96*ring;}
            if(!player.stand(p))continue;
            player.reset(p);cells.clear();beginSearch();advanceSearch(Search::side*Search::side);
            if(cells.size()>115 && !doors.empty())return;
        }
    }
    throw runtime_error("No connected floor for selected district");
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
    player.breakCrate(false);
    enemies.clear();startArea();
    camera={player.eye(),0,0};
    if(district) {
        // Prefer a wide view along a walkable route over a nearby wall.
        float best=-1;
        for(int i=0;i<24;i++) {
            float a=i*.26179939f,score=0;
            for(float delta:{-.36f,0.f,.36f}) {
                Vec dir{cos(a+delta),sin(a+delta),0};
                score+=player.trace(camera.eye,dir,680);
            }
            auto p=player.feet();
            for(int j=0;j<12;j++){
                p[0]+=cos(a)*14;p[1]+=sin(a)*14;
                if(!player.stand(p))break;
                score+=125;
            }
            if(score>best){best=score;camera.yaw=a;}
        }
    }
    round=1;kills=serial=0;points=500;health=100;remaining=6;mag=8;reserve=32;
    reload=kick=hit=hurt=knife=aim=bob=pace=nextRound=elapsed=0;
    cooldown=healDelay=invincible=accumulator=0;
    pending={};lethal=headshot=false;
    recovery=0;revivesUsed=0;quickRevive=false;
    beast=crateBroken=hasKey=hasPen=penPlaced=hasWorm=hasBadge=badgePlaced=hasDetectiveWorm=false;
    defenseBag.clear();
    pulling=-1;aimHeld=false;pullTime=travelTime=0;
    usedBasins.clear();transformed=shock=0;manaTicks=0;
    drops.clear();bag.clear();
    doublePoints=instaKill=pickupMessage=0;
    dropsThisRound=earned=pickupId=0;
    nextDrop=dropStep=scripts.settings.at("zombie_powerup_drop_increment");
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
bool Solo::revivePowered() const {
    for(auto& box:scripts.switches)if(box.light && box.light==map.reviveCircuit)return true;
    return false;
}
bool Solo::atRevive() const {
    if(quickRevive || recovery || revivesUsed>=3 || !scripts.revivePrice)return false;
    auto q=delta(map.revive,camera.eye);
    float d=distance(map.revive,camera.eye);
    if(d>=92 || abs(q[2]+56)>42 || q[0]*cos(camera.yaw)+q[1]*sin(camera.yaw)<d*.65f)return false;
    q[2]+=50;
    float length=sqrt(dot(q,q));
    if(length<1)return false;
    for(auto& v:q)v/=length;
    return player.trace(camera.eye,q,length)>length-36;
}
int Solo::basin() const {
    if(beast || recovery || !scripts.beastCharges || !player.grounded())return -1;
    for(size_t i=0;i<map.basins.size();++i) {
        auto p=map.basins[i];p[2]+=39;
        auto v=delta(p,camera.eye);
        float d=sqrt(dot(v,v));
        if(d>=90 || abs(v[2])>48 || usedBasins.contains(int(i)) ||
           v[0]*cos(camera.yaw)+v[1]*sin(camera.yaw)<distance(p,camera.eye)*.55f)continue;
        if(d<1)return int(i);
        for(auto& x:v)x/=d;
        if(player.trace(camera.eye,v,d)>d-21)return int(i);
    }
    return -1;
}
bool Solo::nearKey() const {
    if(recovery || hasKey || (beast?crateBroken:!scripts.keyVisible))return false;
    auto target=crateBroken?map.keyPos:map.crateTrigger;
    if(crateBroken)target[2]+=9.5f;
    auto v=delta(target,camera.eye);
    float d=sqrt(dot(v,v));
    if(d<1 || d>88 || blocked(player.feet(),target))return false;
    for(auto& x:v)x/=d;
    float y=camera.yaw,p=camera.pitch;
    return dot(v,{cos(y)*cos(p),sin(y)*cos(p),sin(p)})>.74f && player.trace(camera.eye,v,d)>d-24;
}
bool Solo::nearPen() const {
    if(beast || recovery || !scripts.crane.usable || !scripts.crane.visible)return false;
    auto v=delta(map.penDrop.pos,camera.eye);
    float d=sqrt(dot(v,v));
    if(d<1 || d>96 || blocked(player.feet(),map.penDrop.pos))return false;
    for(float& f:v)f/=d;
    float y=camera.yaw,p=camera.pitch;
    return dot(v,{cos(y)*cos(p),sin(y)*cos(p),sin(p)})>.70f && player.trace(camera.eye,v,d)>d-8;
}
bool Solo::nearBadge() const {
    if(recovery || hasBadge)return false;
    auto target=map.badgeDrop.pos;
    if(beast) {
        auto& grate=scripts.grate;
        if(scripts.badge.started>=0 || grate.started<0 || elapsed<grate.started+grate.duration)return false;
        target=map.badgeTrigger;
        target[0]-=map.badgeHalf[0]; // Face exposed by the grate.
    } else if(!scripts.badge.visible || !scripts.badge.usable)return false;
    auto v=delta(target,camera.eye);
    float d=sqrt(dot(v,v));
    if(d<1 || d>(beast?112:96) || blocked(player.feet(),target))return false;
    for(float& f:v)f/=d;
    float y=camera.yaw,p=camera.pitch;
    return dot(v,{cos(y)*cos(p),sin(y)*cos(p),sin(p)})>.70f && player.trace(camera.eye,v,d)>d-8;
}
bool Solo::inRitualRoom(MapProgram::Site site) const {
    bool ruby=site==MapProgram::Site::Detective;
    auto p=delta(player.feet(),ruby?map.detectiveCenter:map.defenseCenter);
    if(ruby) {
        for(auto& part:map.detectiveVolume) {
            bool inside=true;
            for(int i=0;i<3;i++)if(abs(p[i]-part.center[i])>part.half[i])inside=false;
            for(auto& slab:part.slabs)if(abs(dot(p,slab.axis)-slab.center)>slab.half)inside=false;
            if(inside)return true;
        }
        return false;
    }
    for(int i=0;i<3;i++)if(abs(p[i])>map.defenseHalf[i])return false;
    return true;
}
int Solo::tableAction() const {
    if(atDetectiveTable())return hasBadge?11:scripts.detectiveRitual.relic?8:hasKey?7:9;
    if(!atMagicianTable())return 0;
    return hasPen?6:scripts.ritual.relic?8:hasKey?7:9;
}
bool Solo::atDetectiveTable() const {
    if(beast || recovery || (!hasBadge && !scripts.detectiveRitual.relic &&
       (!badgePlaced || scripts.badge.ritualState!=1 || scripts.detectiveRitual.outcomePC)))return false;
    return facingTable(map.detectiveTrigger);
}
bool Solo::atMagicianTable() const {
    if(beast || recovery || (!hasPen && !scripts.ritual.relic &&
       (!penPlaced || scripts.crane.ritualState!=1 || scripts.ritual.outcomePC)))return false;
    return facingTable(map.ritualTrigger);
}
bool Solo::facingTable(Vec trigger) const {
    auto v=delta(trigger,camera.eye);
    float d=sqrt(dot(v,v));
    if(d<1 || d>96 || abs(v[2])>64)return false;
    for(float& f:v)f/=d;
    float y=camera.yaw,p=camera.pitch;
    return dot(v,{cos(y)*cos(p),sin(y)*cos(p),sin(p)})>.74f && player.trace(camera.eye,v,d)>d-34;
}
void Solo::endBeast() {
    pulling=-1;aimHeld=false;
    beast=false;transformed=shock=knife=0;cooldown=.25f;
    player.reset(humanFeet);camera=humanView;camera.eye=player.eye();
    invincible=2;
    for(auto& e:enemies){e.windup=0;e.cooldown=1;}
    beginSearch();
}
int Solo::hookTarget() const {
    if(!beast || pulling>=0 || cooldown>0)return -1;
    Vec dir{cos(camera.yaw)*cos(camera.pitch),sin(camera.yaw)*cos(camera.pitch),sin(camera.pitch)};
    float best=.978f;
    int result=-1;
    for(int i=0;i<int(map.hooks.size());i++) {
        if(elapsed<scripts.hookReady.at(i))continue;
        auto v=delta(map.hooks[i].pos,camera.eye);
        float len=sqrt(dot(v,v));
        if(len<95 || len>1450)continue;
        for(auto& x:v)x/=len;
        float score=dot(v,dir);
        if(score>best && player.trace(camera.eye,v,len)>len-12) {
            best=score;result=i;
        }
    }
    return result;
}
float Solo::transformerVolume() const {
    if(!health)return 0;
    float gain=0;
    for(size_t i=0;i<map.boxes.size();i++) {
        auto& box=scripts.switches.at(i);
        if(!box.light)continue;
        float fade=clamp((elapsed-box.activated)*2.f,0.f,1.f);
        auto gap=delta(map.boxes[i].light,camera.eye);
        gain=max(gain,fade*(1.f-sqrt(dot(gap,gap))/350.f));
    }
    return gain;
}
int Solo::shockTarget() const {
    if(!beast || pulling>=0 || cooldown>0)return -1;
    Vec dir{cos(camera.yaw)*cos(camera.pitch),sin(camera.yaw)*cos(camera.pitch),sin(camera.pitch)};
    float best=440;
    int target=-1;
    for(size_t i=0;i<map.boxes.size();i++) {
        auto& state=scripts.switches.at(i);
        if(state.interact!=2 || elapsed<state.ready)continue;
        auto& b=map.boxes[i];
        auto v=delta(b.light,camera.eye);
        float len=sqrt(dot(v,v)),along=dot(v,dir);
        // Aim at the face of the box. Allow a small margin for stick input,
        // but trace to the actual fixture so corners still block the shot.
        if(along<=0 || len>=best || len<1 || len*len-along*along>27*27)continue;
        if(v[0]*cos(b.yaw)+v[1]*sin(b.yaw)>=0)continue;
        for(float& x:v)x/=len;
        if(player.shotTrace(camera.eye,v,len)<len-4)continue;
        best=len;target=int(i);
    }
    return target;
}
bool Solo::startPull(int hook) {
    auto& target=map.hooks.at(hook);
    pullStart=player.feet();
    // The target origin is above the walkway. Find the floor in the
    // direction of the approach, then check clearance over its lip.
    float a=atan2(pullStart[1]-target.pos[1],pullStart[0]-target.pos[0]);
    for(float r:{16.f,0.f,32.f,48.f}) {
        Vec p=target.pos;
        p[0]+=r*cos(a);p[1]+=r*sin(a);p[2]-=27;
        float down=player.trace(p,{0,0,-1},420);
        if(down>=420)continue;
        p[2]-=down;
        if(!player.stand(p))continue;
        for(float lift:{24.f,48.f,80.f,112.f}) {
            Vec top=p;
            top[2]+=lift;
            float len=distance(top,pullStart);
            float offset=min(.45f,32/max(len,1.f));
            for(int j=0;j<2;j++)top[j]+=offset*(pullStart[j]-p[j]);
            auto clear=[&](Vec from,Vec to) {
                int steps=1+int(distance(from,to)/24);
                Vec prev=from;
                for(int i=1;i<=steps;i++) {
                    Vec q;
                    for(int j=0;j<3;j++)q[j]=from[j]+(to[j]-from[j])*float(i)/steps;
                    if(blocked(prev,q))return false;
                    prev=q;
                }
                return player.clearPull(from,to);
            };
            if(!clear(top,p) || !clear(pullStart,top))continue;
            pulling=hook;pullEnd=p;pullTop=top;pullTime=0;pace=0;
            travelTime=clamp(hypot(len,top[2]-pullStart[2])/910.f,.4f,1.65f);
            sounds.push_back(Cue::grappleFire);
            return true;
        }
    }
    return false;
}
void Solo::advancePull() {
    float old=pullTime;
    pullTime+=dt;
    if(pullTime<castTime)return;
    if(old<castTime) {
        sounds.push_back(Cue::grappleHit);
        sounds.push_back(Cue::grapplePull);
    }
    bool landing=pullTime>=castTime+travelTime;
    if(landing && old<castTime+travelTime)sounds.push_back(Cue::grappleRetract);
    float t=landing?(pullTime-castTime-travelTime)/retractTime:(pullTime-castTime)/travelTime;
    float f=clamp(t,0.f,1.f);
    f=landing?f*f:f*f*(3-2*f);
    Vec from=landing?pullTop:pullStart,to=landing?pullEnd:pullTop;
    Vec p;
    for(int i=0;i<3;i++)p[i]=from[i]+(to[i]-from[i])*f;
    bool done=landing && t>=1;
    player.pull(done?pullEnd:p,done);
    camera.eye=player.eye();
    if(done) {
        pulling=-1;cooldown=.25f;beginSearch();
    }
}
bool Solo::beastInput(Input& in) {
    if(!beast && in.interact) {
        if(nearKey()) {
            hasKey=true;scripts.keyVisible=scripts.keyGlow=false;sounds.push_back(Cue::grab);in.interact=false;
        } else if(nearBadge()) {
            scripts.takeBadge(elapsed);hasBadge=true;activate(scripts.badge.found);
            sounds.push_back(Cue::memento);in.interact=false;
        } else if(nearPen()) {
            scripts.takePen(elapsed);hasPen=true;activate(scripts.crane.found);
            sounds.push_back(Cue::memento);in.interact=false;
        } else if(int action=tableAction()) {
            bool detective=atDetectiveTable();
            auto& state=detective?scripts.detectiveRitual:scripts.ritual;
            if(action==6 || action==11) {
                if(detective) {scripts.placeBadge();hasBadge=false;badgePlaced=true;}
                else {scripts.placePen();hasPen=false;penPlaced=true;}
                activate(detective?scripts.badge.ready:scripts.crane.ready);
                sounds.push_back(Cue::place);
            } else if(action==8) {
                state.relic=false;state.glow=0;
                (detective?hasDetectiveWorm:hasWorm)=true;
                sounds.push_back(Cue::worm);
            } else if(action==7) {
                scripts.startRitual(elapsed,assets.ritualEnd.duration(),
                    detective?MapProgram::Site::Detective:MapProgram::Site::Magician);
                defenseBag.clear();hasKey=false;
                activate("ritual_in_progress");
                sounds.push_back(Cue::ritualStart);sounds.push_back(Cue::barrierUp);
            }
            in.interact=false;
        } else if(int i=basin();i>=0) {
            humanFeet=player.feet();humanView=camera;humanView.zoom=1;
            usedBasins.insert(i);
            scripts.changeMana(1);scripts.changeCharges(-1);
            beast=true;manaTicks=0;transformed=shock=0;
            reload=aim=kick=knife=0;queued=0;cooldown=.65f;
            camera.zoom=1;in.interact=false;
            sounds.push_back(Cue::beastStart);
        }
    }
    if(!beast)return false;
    transformed+=dt;
    decay(shock);
    // The original monitor invokes the mana export every 50 ms.
    if(++manaTicks%3==0)scripts.changeMana(manaTicks==1500?-scripts.mana:-1.f/500);
    if(in.interact || scripts.manaEmpty) {
        endBeast();return true;
    }
    bool cast=in.aim && !aimHeld;
    aimHeld=in.aim;
    if(cast) {
        int hook=hookTarget();
        if(hook>=0)startPull(hook);
    }
    if(pulling>=0) {advancePull();return true;}
    if(!cooldown && in.melee) {
        knife=.8f;cooldown=.8f;sounds.push_back(Cue::lunge);
        if(nearKey()) {
            scripts.revealKey();crateBroken=true;player.breakCrate(true);sounds.push_back(Cue::smash);
        } else if(nearBadge()) {
            scripts.breakBadgeCrate(elapsed);
        } else fight(true);
    } else if(!cooldown && in.fire) {
        int target=shockTarget();
        shock=.8f;cooldown=.8f;sounds.push_back(Cue::zap);
        if(target>=0 && scripts.shockBox(target,elapsed,"zombie_beast_lightning_dwl",1)) {
            activate(scripts.switches[target].signal);
            sounds.push_back(Cue::machineStart);
        } else fight(false);
    }
    in.interact=in.swapGun=in.supply=in.fire=in.aim=in.melee=in.reload=false;
    return false;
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
    auto [x,y,z]=e.keeper?assets.keeperAim(e.stride,e.windup):assets.head(e.id,e.stride,e.windup);
    return {e.feet[0]+x*cos(e.yaw)-y*sin(e.yaw),e.feet[1]+x*sin(e.yaw)+y*cos(e.yaw),e.feet[2]+z};
}
void Solo::fight(bool slash) {
    float y=camera.yaw,p=camera.pitch;
    Vec d{cos(y)*cos(p),sin(y)*cos(p),sin(p)};
    float range=beast?(slash?112:440):(slash?76:1600);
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
    victim->health-=(beast || instaKill>0)?victim->health:slash?150:burst?(head?240:80):(head?210:64);
    victim->hurt=.14f;
    hit=.18f;headshot=head && !slash;lethal=victim->health<=0;
    if(lethal) {
        kills++;
        score(slash?130:head?100:60);
        if(!victim->keeper && scripts.currentRitual().powerups && earned>nextDrop)dropAt(victim->feet);
        sounds.push_back(victim->keeper?Cue::keeperDeath:Cue::kill);
    } else {score(10);sounds.push_back(Cue::hit);}
}
void Solo::score(int base) {
    int value=base*(doublePoints>0?2:1);
    points+=value;
    earned+=value;
}
void Solo::dropAt(Vec p) {
    if(dropsThisRound>=scripts.settings.at("zombie_powerup_drop_max_per_round"))return;
    if(bag.empty()) {
        for(auto& [key,def]:scripts.pickups)if(def.callback)bag.push_back(key);
        shuffle(bag.begin(),bag.end(),rng);
    }
    if(bag.empty())return;
    drops.push_back({bag.back(),p});
    bag.pop_back();++dropsThisRound;
    // Match the growth factor in the shared score monitor. Purchases
    // reduce the balance but never reduce the cumulative score.
    dropStep*=1.14f;
    nextDrop+=dropStep;
    sounds.push_back(Cue::drop);
}
void Solo::collect(const string& type) {
    const auto& def=scripts.pickups.at(type);
    // Bind the registered solo pickup handlers to the native combat state.
    switch(def.callback) {
    case 0xe72c77fa:
        reserve=stock();
        if(ownsBurst)otherReserve=burst?64:120;
        pickupId=1;sounds.push_back(Cue::maxAmmo);break;
    case 0x73857f09:
        doublePoints=float(def.duration);pickupId=2;break;
    case 0x325911de:
        instaKill=float(def.duration);pickupId=3;sounds.push_back(Cue::instaKill);break;
    case 0x576218b9:
        for(auto& enemy:enemies)if(enemy.health>0) {
            enemy.health=0;enemy.windup=enemy.fall=0;++kills;
        }
        score(400);
        pickupId=4;sounds.push_back(Cue::nuke);break;
    default:throw runtime_error("Unsupported power-up callback");
    }
    sounds.push_back(Cue::grab);
    pickupMessage=2;
}
void Solo::updatePickups() {
    bool doubling=doublePoints>0;
    decay(doublePoints);decay(instaKill);decay(pickupMessage);
    if(doubling && !doublePoints)sounds.push_back(Cue::doubleOff);
    erase_if(drops,[&](Drop& drop) {
        decay(drop.lifespan);
        if(!drop.lifespan)return true;
        auto p=player.feet();
        if(beast || recovery || distance(drop.pos,p)>48 || abs(drop.pos[2]-p[2])>42 || blocked(p,drop.pos))return false;
        auto v=delta(drop.pos,p);
        float d=sqrt(dot(v,v));
        if(d>1) {
            p[2]+=38;
            for(auto& x:v)x/=d;
            if(player.trace(p,v,d)<d-1)return false;
        }
        collect(drop.type);return true;
    });
}
void Solo::updateAmbush(float previous,const MapProgram::Ambush& a,
                        const vector<World::Placement>& points) {
    if(a.start<0 || previous>a.start+a.close)return;
    auto crosses=[&](float t){return previous<a.start+t && elapsed>=a.start+t;};
    if(crosses(a.open))sounds.push_back(Cue::portalStart);
    if(crosses(a.close))sounds.push_back(Cue::portalEnd);
    for(auto [time,index]:a.spawns)if(crosses(time)) {
        spawnKeeper(points.at(index),index,false);
    }
}
void Solo::spawnKeeper(World::Placement portal,int index,bool defender) {
    auto floor=portal.pos;
    // Junction portals are chest high. The defense points range from
    // floor height to above the stage, so trace those down to a landing.
    if(!defender)floor[2]-=48;
    for(int r=0;r<=64;r+=4)for(int j=0;j<(r?16:1);j++) {
        auto p=floor;
        float yaw=portal.yaw+j*.39269908f;
        p[0]+=r*cos(yaw);p[1]+=r*sin(yaw);
        for(int z=0;z<=(defender?128:0);z+=16) {
            p[2]=floor[2]-z;
            if(!player.stand(p))continue;
            Enemy guard{p,index,100+min(round-1,50)*40};
            guard.yaw=portal.yaw;guard.keeper=true;guard.defender=defender;
            enemies.push_back(guard);
            return;
        }
    }
    throw runtime_error("Keeper portal has no walkable exit");
}
Cue Solo::ritualLoopSound() const {
    const auto& r=scripts.currentRitual();
    if(!health)return Cue::count;
    if(r.active && elapsed-r.started>=assets.humStart)return Cue::ritualHum;
    if(r.complete && (r.outcomePC || r.relic)) {
        float ending=elapsed-r.outcomeAt+r.endDuration;
        if(ending<assets.humStop)return Cue::ritualHum;
    }
    // A reward left behind still makes sound when the player returns.
    auto audible=[&](const MapProgram::Ritual& rite,MapProgram::Site site) {
        return rite.complete && (rite.outcomePC || rite.relic) &&
               elapsed-rite.outcomeAt+rite.endDuration>=assets.wormReveal() && inRitualRoom(site);
    };
    if(audible(scripts.ritual,MapProgram::Site::Magician) ||
       audible(scripts.detectiveRitual,MapProgram::Site::Detective))return Cue::wormLoop;
    return Cue::count;
}
void Solo::updateRitual(float previous) {
    auto& r=scripts.currentRitual();
    bool detective=scripts.currentSite==MapProgram::Site::Detective;
    auto& points=detective?map.detectiveSpawns:map.defenseSpawns;
    if(!r.active && !r.outcomePC)return;
    bool defending=r.active;
    int living=count_if(enemies.begin(),enemies.end(),[](auto& e){return e.defender && e.health>0;});
    if(defenseBag.empty()) {
        for(size_t i=0;i<points.size();i++)defenseBag.push_back(int(i));
        shuffle(defenseBag.begin(),defenseBag.end(),rng);
    }
    scripts.advanceRitual(elapsed,inRitualRoom() && !recovery,round,living,defenseBag.back());
    if(r.spawn) {
        spawnKeeper(points.at(r.point),r.point,true);
        defenseBag.pop_back();
    }
    if(defending && !r.active) {
        erase_if(enemies,[](auto& e){return e.defender;});
        flags.erase("ritual_in_progress");
        sounds.push_back(Cue::barrierDown);
        if(r.complete) {
            activate(detective?"ritual_detective_complete":"ritual_magician_complete");
            (detective?badgePlaced:penPlaced)=false;
        }
    }
    // Remaining audio follows the key animation as the script waits.
    if(r.complete) {
        float start=r.outcomeAt-r.endDuration;
        auto emit=[&](float offset,Cue cue) {
            if(previous<start+offset && elapsed>=start+offset)sounds.push_back(cue);
        };
        for(auto [t,cue]:assets.ritualEnd.events)emit(t*r.endDuration,cue);
        emit(assets.victimExit,Cue::ritualDeath);
    }
    if(!r.active && !r.outcomePC)hasKey=true;
}
void Solo::pursue(Enemy& e) {
    decay(e.hurt);decay(e.cooldown);
    if(e.health<=0){e.fall+=dt;return;}
    if(beast){e.windup=0;return;}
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
        float previous=e.windup;
        decay(e.windup);
        float strike=e.keeper?assets.keeperAttack.duration()-assets.keeperStrike:0;
        if(previous>strike && e.windup<=strike && gap<55 && !invincible && abs(p[2]-e.feet[2])<55 && visible()) {
            health=max(0,health-34);
            hurt=.55f;healDelay=3.5f;invincible=.42f;
            if(!health && quickRevive) {
                quickRevive=false;++revivesUsed;
                sounds.push_back(Cue::reviveOpen);
                recovery=recoveryTime;health=1;
                aim=kick=knife=reload=0;queued=0;camera.zoom=1;
                for(auto& enemy:enemies)enemy.windup=0;
            }
            sounds.push_back(health?Cue::hurt:Cue::death);
        }
        return;
    }
    if(gap<43 && visible()) {
        e.yaw=atan2(p[1]-e.feet[1],p[0]-e.feet[0]);
        if(!e.cooldown) {
            e.windup=e.keeper?assets.keeperAttack.duration():.39f;e.cooldown=1.2f;
            sounds.push_back(e.keeper?Cue::keeperHit:Cue::swing);
        }
        return;
    }
    int node=nearest(e.feet);
    Vec target=cells[cells[node].next].p;
    if(node==goal || (gap<65 && visible())) target=p;
    auto v=delta(target,e.feet);
    float norm=max(.1f,hypot(v[0],v[1]));
    float speed=e.keeper?assets.keeperTravel/assets.keeperRun.duration():min(124,45+7*round+(e.id%3)*4);
    if(e.hurt>0)speed*=.3f;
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
    if(e.stuck>1) {
        if(!e.keeper || distance(e.feet,cells[node].p)<36)next=cells[node].p;
        e.stuck=0;
    }
    float turn=atan2(v[1],v[0])-e.yaw;
    e.yaw+=clamp(atan2(sin(turn),cos(turn)),-.12f,.12f);
    e.stride+=e.keeper?travel:travel*.096f;
    e.feet=next;
}
void Solo::tick(Input input) {
    if(!health) return;
    float beforeTick=elapsed;
    elapsed+=dt;
    updateAmbush(beforeTick,scripts.ambush,map.keeperSpawns);
    updateAmbush(beforeTick,scripts.badgeAmbush,map.badgeSpawns);
    if(scripts.badge.started>=0 && beforeTick<=scripts.badge.started+assets.canalBreak.duration()) {
        for(auto [t,cue]:assets.canalBreak.events) {
            float when=scripts.badge.started+t*assets.canalBreak.duration();
            if(when>=beforeTick && when<elapsed)sounds.push_back(cue);
        }
        scripts.advanceBadge(elapsed);
    }
    updateRitual(beforeTick);
    player.moveGrate(scripts.grate.offset(elapsed));
    if(scripts.crane.state) {
        float start=scripts.crane.started;
        for(auto clip:{&assets.crane,&assets.cargo})for(auto [t,cue]:clip->events) {
            float when=t*clip->duration();
            if(when>=beforeTick-start && when<elapsed-start)sounds.push_back(cue);
        }
        scripts.advanceCrane(elapsed);
    }
    // The opening clips start together. Release both gates and publish
    // the route to pathfinding only once every tread has settled.
    for(auto& [name,route]:map.stairs) {
        auto& box=scripts.switches.at(scripts.stairSwitch.at(name));
        if(!box.light || flags.contains(route.flag))continue;
        float age=elapsed-box.activated;
        for(auto clip:{&assets.grillOpen,&assets.stairsOpen}) {
            for(auto [t,cue]:clip->events) {
                float when=t*clip->duration();
                if(when>=beforeTick-box.activated && when<age)sounds.push_back(cue);
            }
        }
        if(age>=assets.stairsOpen.duration()) {
            activate(route.flag);
            player.stairs(assets.stairFloor,flags);
            if(player.grounded())beginSearch();
        }
    }
    updatePickups();
    decay(hurt);decay(healDelay);decay(invincible);decay(hit);decay(announcement);
    decay(cooldown);decay(kick);decay(knife);
    if(recovery>0) {
        decay(recovery);
        camera.eye=player.eye();
        camera.eye[2]-=37*min({1.f,(recoveryTime-recovery)*3,recovery*2});
        // Push the crowd back along the same walkable floor while down.
        for(auto& e:enemies) {
            if(e.health<=0){e.fall+=dt;continue;}
            auto away=delta(e.feet,player.feet());
            float d=distance(e.feet,player.feet());
            if(d<.01f || d>170)continue;
            auto p=e.feet;
            for(int j=0;j<2;j++)p[j]+=away[j]*dt*45/d;
            if(!blocked(e.feet,p) && player.stand(p)) {
                e.feet=p;e.yaw=atan2(away[1],away[0]);e.stride+=dt*4.3f;
            }
        }
        if(!recovery) {
            health=100;invincible=2;healDelay=0;
            sounds.push_back(Cue::reviveClose);
            for(auto& e:enemies)e.cooldown=1;
        }
        return;
    }
    if(beastInput(input))return;
    if(!healDelay) health=min(100,health+1);
    if(reload>0) {
        const auto& clip=burst?(mag?assets.burstReload:assets.burstEmpty):assets.reload;
        float before=1-reload/1.65f;
        decay(reload);
        for(auto [time,event]:clip.events)
            if(before<time && time<=1-reload/1.65f)sounds.push_back(event);
        if(!reload) {int n=min(capacity()-mag,reserve);mag+=n;reserve-=n;}
    }
    auto gate=input.interact?atGate():nullptr;
    if(gate) {
        if(points>=gate->cost) {
            points-=gate->cost;activate(gate->flag);sounds.push_back(Cue::buy);
            if(player.grounded())beginSearch();
        }
    } else if(input.interact && atRevive()) {
        if(revivePowered() && points>=scripts.revivePrice) {
            points-=scripts.revivePrice;quickRevive=true;sounds.push_back(Cue::buy);
        }
    } else if(input.interact && atWall()) {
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
    if(!beast && (input.reload || (!mag && !cooldown)) && reserve && mag<capacity() && !reload && !knife && !queued) {
        reload=1.65f;
    }
    aim+=clamp(float(input.aim && !reload && !knife)-aim,-.12f,.12f);
    camera.zoom=1+.32f*aim;
    float y=camera.yaw,f=input.forward,r=input.right;
    float speed=(beast?(input.sprint?355:250):aim>.1f?104:input.sprint && f>0 && !reload?267:165)/max(1.f,hypot(f,r));
    auto was=player.feet();
    float vx=speed*(cos(y)*f+sin(y)*r),vy=speed*(sin(y)*f-cos(y)*r);
    for(auto& e:enemies) if(e.health>0) {
        float d=distance(was,e.feet);
        if(d<.001f || d>30)continue;
        float nx=(was[0]-e.feet[0])/d,ny=(was[1]-e.feet[1])/d;
        float inward=vx*nx+vy*ny;
        if(inward<0 && d+inward*dt<25) {vx-=nx*inward;vy-=ny*inward;}
    }
    if(blocked(was,{was[0]+vx*dt,was[1]+vy*dt,was[2]})){vx=0;vy=0;}
    player.move(dt,vx,vy,input.jump);
    float len=distance(player.feet(),was);
    bob+=len*.065f;pace+=.2f*(min(1.f,len/3)-pace);
    camera.eye=player.eye();
    navigate();
    decay(retry);
    if(player.grounded() && search.queue.empty() && !retry &&
       (distance(player.feet(),anchor)>(alley?615:175) ||
        distance(player.feet(),cells[goal].p)>48 || abs(player.feet()[2]-cells[goal].p[2])>40))
        beginSearch();
    advanceSearch(7);
    for(auto& e:enemies) {pursue(e);if(!health || recovery)return;}
    erase_if(enemies,[](auto& e){return e.fall>2.35f;});
    int wave=count_if(enemies.begin(),enemies.end(),[](auto& e){return !e.keeper && e.health>0;});
    if(!remaining && !wave) {
        if(!nextRound) nextRound=5;
        decay(nextRound);
        if(!nextRound) {
            scripts.changeCharges(1);
            usedBasins.clear();
            round++;dropsThisRound=0;remaining=min(48,4+round*2);announcement=3;spawnDelay=.35f;
            reserve=min(stock(),reserve+16);sounds.push_back(Cue::round);
        }
    }
    decay(spawnDelay);
    if(remaining && !spawnDelay && wave<9 && !doors.empty()) {
        auto spawnPoint=doors[(serial+1)%doors.size()];
        for(auto door:doors) if(distance(player.feet(),spawnPoint)<180 &&
            distance(player.feet(),door)>distance(player.feet(),spawnPoint)) spawnPoint=door;
        Vec v=delta(player.feet(),spawnPoint);
        Enemy e{spawnPoint,serial++,100+min(round-1,50)*40};
        e.yaw=atan2(v[1],v[0]);
        enemies.push_back(e);
        --remaining;spawnDelay=scripts.spawnInterval(round);
        sounds.push_back(Cue::growl);
    }
}
void Solo::advance(float seconds,Input in) {
    pending.jump|=in.jump;pending.melee|=in.melee;pending.fire|=in.fire;
    pending.aim|=in.aim;
    pending.supply|=in.supply;pending.reload|=in.reload;
    pending.interact|=in.interact;pending.swapGun|=in.swapGun;
    accumulator+=clamp(seconds,0.f,.25f);
    while(accumulator>=dt) {
        in.jump=pending.jump;in.melee=pending.melee;in.fire=pending.fire;
        in.supply=pending.supply;in.reload=pending.reload;
        in.interact=pending.interact;in.swapGun=pending.swapGun;
        Input step=in;
        step.aim|=pending.aim;
        tick(step);
        pending={};
        accumulator-=dt;
    }
}
}
