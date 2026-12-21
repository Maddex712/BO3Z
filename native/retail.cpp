#include "retail.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
namespace t7 {
namespace {
using namespace std;
void check(bool ok,const char* text) {if(!ok)throw runtime_error(text);}
template<typename T> T read(span<const uint8_t> bytes,size_t offset) {
    check(offset<=bytes.size() && sizeof(T)<=bytes.size()-offset,"Truncated asset");
    T x;
    memcpy(&x,bytes.data()+offset,sizeof(x));
    return x;
}
Bytes zone(int fd,size_t expected) {
    Bytes data;data.reserve(expected);
    streamPatch(fd,[&](span<const uint8_t> part){
        check(data.size()+part.size()<=expected,"Unexpected zone revision");
        data.insert(data.end(),part.begin(),part.end());
    });
    check(data.size()==expected,"Incomplete zone");
    return data;
}
Quat unit(Quat q) {
    float n=0;for(float f:q)n+=f*f;
    check(n>.001f && n<4,"Invalid rotation");
    for(float& f:q)f/=sqrt(n);
    return q;
}
Quat conjugate(Quat q){return {-q[0],-q[1],-q[2],q[3]};}
Quat mul(Quat p,Quat q) {
    auto [x,y,z,w]=p;
    auto [a,b,c,d]=q;
    return {w*a+x*d+y*c-z*b,w*b+y*d+z*a-x*c,w*c+z*d+x*b-y*a,w*d-x*a-y*b-z*c};
}
Vec rotate(Quat q,Vec v) {
    auto r=mul(mul(q,{v[0],v[1],v[2],0}),conjugate(q));
    return {r[0],r[1],r[2]};
}
void global(Pose& p,const vector<Joint>& rig){
    for(size_t i=0;i<rig.size();i++){
        auto& j=p[i];
        j.rotation=unit(j.rotation);
        if(!i) continue;
        auto& a=p[rig[i].parent];
        j.rotation=unit(mul(a.rotation,j.rotation));
        j.translation=rotate(a.rotation,j.translation);
        for(int k=0;k<3;k++)j.translation[k]+=a.translation[k];
    }
}
// Frame numbers, key values and per-track counts have independent cursors.
// This build stores full quaternion keys as four binary16 components.
Clip decodeClip(const vector<Joint>& rig,const Bytes& b,const vector<string>& names,
                string name,size_t start,size_t delta,const Pose* rest=nullptr) {
    bool burst=rig.size()==125,beast=rest && (rig.size()==107 || rig.size()==75);
    bool box=rest && rig.size()==3;
    bool cargo=rest && rig.size()==273,crane=rest && rig.size()==31;
    bool ritual=rest && rig.size()==45;
    bool stair=rest && (rig.size()==73 || rig.size()==104 || cargo || crane || ritual);
    bool reveal=rest && (rig.size()==295 || rig.size()==40);
    bool key=rest && (rig.size()==41 || box || stair || rig.size()==130 || reveal);
    check((key || beast || rig.size()==(rest?(burst?125:126):105)) && start>=240 && start+name.size()<b.size() && string_view((char*)b.data()+start,name.size())==name,
          "Unsupported animation revision");
    auto u16=[&](size_t p){return read<uint16_t>(b,p);};
    auto u32=[&](size_t p){return read<uint32_t>(b,p);};
    auto n=read<array<uint16_t,10>>(b,start-200);
    auto last=u16(start-216);
    int channels=n[9];
    int expected=stair || reveal || rig.size()==130?int(rig.size())-1:key?(box?2:1):rest?(burst?117:121):108;
    check(n[1]==(crane || (ritual && last==60)?2:0) &&
          n[3]==(crane?4:ritual?(last==210?2:last==50?8:1):rig.size()==104?1:0) &&
          (beast?(channels>=75 && channels<=194):channels==expected) && n[0]+n[1]+n[2]+n[3]+n[4]==channels &&
          n[5]+n[6]+n[7]+n[8]==channels && last && last<=560,"Unsupported XAnim tracks");
    size_t ids=start+name.size()+1;
    vector<int> mapped(channels,-1);
    vector<bool> hasTrack(rig.size());
    for(int i=0;i<channels;i++) {
        auto& label=names.at(u32(ids+i*4));
        for(size_t j=0;j<rig.size();++j) if(rig[j].name==label) {
            mapped[i]=int(j);hasTrack[j]=true;
        }
    }
    size_t keys=ids+4*channels+16*b.at(start-48)+delta;
    size_t counts=keys+u32(start-228),floats=counts+2*u32(start-236);
    size_t words=floats+4*u32(start-224),small=words+2*u32(start-176);
    const auto endKeys=counts,endCounts=floats,endFloats=words,endWords=small,endSmall=small+u32(start-240);
    check(endSmall<=b.size(),"Bad XAnim stream");
    Pose bind(rig.size());
    for(size_t i=0;i<rig.size();i++)bind[i]={rig[i].rotation,rig[i].offset};
    Clip clip{read<float>(b,start-168),vector<Pose>(last+1,bind),{}};
    if(rest) {
        static const map<string,Cue> notify{
            {"fly_38_open_cylinder",Cue::load},{"fly_38_latch",Cue::latch},
            {"fly_38_shells_out",Cue::shellsOut},{"fly_38_shells_in",Cue::shellsIn},
            {"fly_38_cyclinder_close",Cue::close},{"fly_triton_mag_out",Cue::magOut},
            {"fly_triton_mag_in",Cue::burstLoad},{"fly_triton_slide_back",Cue::slideBack},
            {"fly_triton_slide_forward",Cue::slideForward},
            {"amb_zod_stairs_gate_latch",Cue::stairLatch},{"amb_zod_stairs_gate_left",Cue::stairLeft},
            {"amb_zod_stairs_gate_right",Cue::stairRight},{"amb_zod_stairs_open",Cue::step0},
            {"zmb_crane_move_1",Cue::craneMove},{"zmb_crane_move_2",Cue::craneReturn},
            {"zmb_crane_arm_creak",Cue::craneCreak},{"zmb_crane_arm_release",Cue::craneRelease},
            {"zmb_crane_box_smash",Cue::crateImpact},{"zmb_bm_interaction_crate_large",Cue::bigBreak},
            {"zmb_zod_ritual_key_end",Cue::ritualEnd},{"zmb_zod_ritual_key_recombine",Cue::keyRecombine},
            {"zmb_zod_ritual_key_poof",Cue::keyPoof}
        };
        for(unsigned i=0;i<b.at(start-48);i++) {
            size_t event=ids+4*channels+16*i;
            if(names.at(u32(event))!="sound")continue;
            auto it=notify.find(names.at(u32(event+8)));
            if(it==notify.end())continue;
            float t=read<float>(b,event+4);
            check(t>=0 && t<=1,"Invalid XAnim sound timing");
            auto cue=it->second;
            if(cue==Cue::step0)cue=Cue(int(cue)+int(clip.events.size()%6));
            clip.events.emplace_back(t,cue);
        }
    }
    auto quat=[&](size_t off){
        Quat q;
        for(int k=0;k<4;k++)q[k]=halfFloat(u16(off+k*2));
        return unit(q);
    };
    if(cargo && last==355) {
        // XAnim delta part. The crate travels in the crane link's local
        // space, independently of the bone tracks that break it apart.
        size_t root=ids+4*channels+16*b.at(start-48);
        size_t rotations=root+64+8*(1+u16(root+24));
        check(last==355 && rotations+16+10*(1+u16(rotations))==keys,"Bad crate trajectory");
        auto base=read<Vec>(b,root+32),scale=read<Vec>(b,root+44);
        for(bool angle:{false,true}) {
            size_t header=angle?rotations:root+24;
            unsigned count=1+u16(header);
            size_t times=header+(angle?16:40),values=times+count*2;
            auto frame=[&](int k){return u16(times+2*k);};
            check(count>1 && !frame(0) && frame(count-1)==last,"Bad crate delta keys");
            unsigned k=0;
            for(unsigned f=0;f<=last;++f) {
                while(k+2<count && frame(k+1)<f)++k;
                float a=frame(k),z=frame(k+1);
                check(a<=f && z>=f && a<z,"Unordered crate keys");
                float t=(f-a)/(z-a);
                auto& joint=clip.frames[f][0];
                if(angle) {
                    auto q=quat(values+8*k),r=quat(values+8*k+8);
                    for(int j=0;j<4;j++)joint.rotation[j]=q[j]*(1-t)+r[j]*t;
                } else for(int j=0;j<3;j++) {
                    auto p=values+6*k+2*j;
                    joint.translation[j]=base[j]+scale[j]*(u16(p)*(1-t)+u16(p+6)*t);
                }
            }
        }
    }
    if(rest) {
        check(rest->size()==rig.size(),"Invalid bind pose");
        bind=*rest;
        for(size_t i=0;i<rig.size();++i)bind[i].rotation=unit(bind[i].rotation);
    } else global(bind,rig);
    auto interpolate=[&](auto evaluate) {
        unsigned count=u16(counts)+1;counts+=2;
        // Long clips interleave 16-bit frame numbers with the key
        // counts. The byte stream still stores translation bone indices.
        auto frame=[&](unsigned k)->unsigned{return last<256?b.at(keys+k):u16(counts+2*k);};
        check(count>=2 && count<=last+1u && frame(0)==0 && frame(count-1)==last,
              "Unsupported XAnim timeline");
        unsigned k=0;
        for(unsigned f=0;f<=last;f++){
            while(k+2<count && frame(k+1)<f)++k;
            float a=frame(k),z=frame(k+1);
            check(z>a,"Invalid XAnim frame order");
            evaluate(clip.frames[f],k,(f-a)/(z-a));
        }
        if(last<256)keys+=count;
        else counts+=2*count;
        return count;
    };
    for(int i=0;i<channels;++i) {
        int j=mapped[i];
        if(i<n[0]) {
            // An identity rotation channel overrides the bind orientation.
            // The broken crate boards share a rotated storage pose.
            if(cargo && j>=0)for(auto& pose:clip.frames)pose[j].rotation={0,0,0,1};
            continue;
        }
        if(i<n[0]+n[1]+n[2]) {
            bool axial=i<n[0]+n[1];
            auto rotation=[&](unsigned k) {
                if(!axial)return quat(words+k*8);
                return unit({0,0,halfFloat(u16(words+k*4)),halfFloat(u16(words+k*4+2))});
            };
            unsigned count=interpolate([&](Pose& pose,unsigned k,float t){
                if(j<0)return;
                auto a=rotation(k),z=rotation(k+1);
                float dot=0;
                for(int c=0;c<4;c++)dot+=a[c]*z[c];
                for(int c=0;c<4;c++)a[c]=a[c]*(1-t)+z[c]*(dot<0?-t:t);
                pose[j].rotation=unit(a);
            });
            words+=count*(axial?4:8);
        } else if(i<n[0]+n[1]+n[2]+n[3]) {
            Quat q=unit({0,0,halfFloat(u16(counts)),halfFloat(u16(counts+2))});
            counts+=4;
            if(j>=0)for(auto& pose:clip.frames)pose[j].rotation=q;
        } else {
            if(j>=0)for(auto& pose:clip.frames)pose[j].rotation=quat(counts);
            counts+=8;
        }
    }
    for(int i=0;i<channels;i++) {
        int index;
        if(channels>255){index=u16(counts);counts+=2;}
        else index=b.at(keys++);
        check(index<channels,"Invalid translation bone");
        int j=mapped[index];
        if(i<n[5]+n[6]) {
            auto base=read<Vec>(b,floats),scale=read<Vec>(b,floats+12);floats+=24;
            auto sample=[&](unsigned k){return i<n[5]?b.at(small+k):u16(words+k*2);};
            unsigned count=interpolate([&](Pose& pose,unsigned k,float t){
                if(j<0)return;
                for(int c=0;c<3;c++)
                    pose[j].translation[c]=rig[j].offset[c]+base[c]+scale[c]*((1-t)*sample(k*3+c)+t*sample(k*3+3+c));
            });
            if(i<n[5])small+=count*3;
            else words+=count*6;
        } else if(i<n[5]+n[6]+n[7]) {
            auto offset=read<Vec>(b,floats);
            if(j>=0)for(auto& pose:clip.frames)for(int k=0;k<3;k++)pose[j].translation[k]+=offset[k];
            floats+=12;
        }
    }
    check(keys==endKeys && counts==endCounts && floats==endFloats && words==endWords && small==endSmall,
          "XAnim key stream size mismatch");
    for(auto& pose:clip.frames) {
        global(pose,rig);
        for(size_t j=0;j<rig.size();j++) {
            if(rest && !hasTrack[j] && j<110 && j>0) {
                pose[j]=pose[rig[j].parent];
                continue;
            }
            auto& t=pose[j];
            t.rotation=mul(t.rotation,conjugate(bind[j].rotation));
            auto offset=rotate(t.rotation,bind[j].translation);
            // The reload clip moves spent cases and hidden bullets far outside the view.
            float limit=rest && (rig[j].name.starts_with("tag_spent") ||
                                 rig[j].name=="tag_bullets_animate")?10000.f:(cargo || crane)?1200.f:500.f;
            for(int k=0;k<3;k++) {
                t.translation[k]-=offset[k];
                if(!isfinite(t.translation[k]) || abs(t.translation[k])>=limit)
                    throw runtime_error("Invalid animated joint in "+name+" "+rig[j].name+" "+to_string(t.translation[k]));
            }
        }
    }
    return clip;
}
}
const Pose& Clip::sample(float fraction) const {
    return frames.at(size_t(clamp(fraction,0.f,1.f)*(frames.size()-1)+.5f));
}
Retail::RitualFrame Retail::ritualFrame(const World& world,const MapProgram::Ritual& state,float time) const {
    RitualFrame frame;
    auto loop=[](const Clip& clip,float age)->const Pose& {
        return clip.sample(fmod(max(0.f,age)/clip.duration(),1.f));
    };
    const float age=time-state.started;
    const float ending=time-state.outcomeAt+ritualEnd.duration();
    const Pose* master=&ritualStart.frames.front();
    if(state.complete) {
        master=ending<ritualEnd.duration()?&ritualEnd.sample(ending/ritualEnd.duration()):
               &loop(ritualIdle,time-state.outcomeAt);
        if(ending<keyVanish)frame.key=master;
    } else if(state.active) {
        float cycle=age-ritualStart.duration();
        master=cycle<0?&ritualStart.sample(age/ritualStart.duration()):
               cycle<ritualLoop.duration()?&ritualLoop.sample(cycle/ritualLoop.duration()):
               &loop(ritualFast,cycle-ritualLoop.duration());
        frame.key=master;
    }
    // A skin palette maps bind-space positions. Reconstruct the absolute
    // joint transform before attaching a second animated model to it.
    auto compose=[](const PoseJoint& parent,const PoseJoint& local) {
        auto v=rotate(parent.rotation,local.translation);
        for(int k=0;k<3;k++)v[k]+=parent.translation[k];
        return PoseJoint{unit(mul(parent.rotation,local.rotation)),v};
    };
    auto tag=[&](size_t i) {return compose(master->at(i),world.ritualRig.bind.at(i));};
    auto attach=[&](Pose& result,const Pose& pose,int index) {
        auto anchor=tag(index);
        result.reserve(pose.size());
        for(auto& j:pose)result.push_back(compose(anchor,j));
    };
    // zm_zod_quest.csc links both rewards to tag_ritual_drop. The victim
    // appears 150 ms after the opening clip, linked to tag_char_jnt.
    if(!state.complete && (!state.active || age<ritualStart.duration()))frame.pen.push_back(tag(12));
    bool detective=state.site==MapProgram::Site::Detective;
    const auto& intro=detective?partnerIntro:victimIntro;
    const auto& idle=detective?partnerLoop:victimLoop;
    const auto& outro=detective?partnerOutro:victimOutro;
    float start=age-ritualStart.duration()-.15f;
    float cycle=start-intro.duration();
    if((state.active && start>=0) || (state.complete && ending<victimExit)) {
        const Pose& current=state.complete?outro.sample(ending/outro.duration()):
                            cycle<0?intro.sample(start/intro.duration()):loop(idle,cycle);
        float blend=state.complete?ending/.4f:cycle<0?1.f:cycle/.2f;
        if(blend>=1)attach(frame.victim,current,3);
        else {
            // Crossfade around each joint's bind pivot, so rotating a limb
            // doesn't swing its origin around the base of the pedestal.
            const Pose& from=state.complete?loop(idle,cycle):intro.frames.back();
            float t=clamp(blend,0.f,1.f);
            auto anchor=tag(3);
            frame.victim.reserve(current.size());
            for(size_t i=0;i<current.size();++i) {
                auto& bind=(detective?world.partnerRig:world.victimRig).bind[i];
                auto a=compose(from[i],bind),b=compose(current[i],bind);
                float dot=0;
                for(int k=0;k<4;k++)dot+=a.rotation[k]*b.rotation[k];
                for(int k=0;k<4;k++)a.rotation[k]=a.rotation[k]*(1-t)+b.rotation[k]*(dot<0?-t:t);
                a.rotation=unit(mul(unit(a.rotation),conjugate(bind.rotation)));
                auto offset=rotate(a.rotation,bind.translation);
                for(int k=0;k<3;k++)a.translation[k]=a.translation[k]*(1-t)+b.translation[k]*t-offset[k];
                frame.victim.push_back(compose(anchor,a));
            }
        }
    } else if(state.complete && (state.outcomePC || state.relic) && ending>=wormReveal()) {
        attach(frame.worm,loop(wormIdle,ending),12);
    }
    return frame;
}
const Pose& Retail::keeperPose(float travel,float swing) const {
    if(swing>0)return keeperAttack.sample(1-swing/keeperAttack.duration());
    return keeperRun.sample(fmod(travel/keeperTravel,1.f));
}
Vec Retail::keeperAim(float travel,float swing) const {
    auto& joint=keeperPose(travel,swing).at(70);
    auto pos=rotate(joint.rotation,keeperHead);
    for(int k=0;k<3;k++)pos[k]+=joint.translation[k];
    return pos;
}
const Pose& Retail::pose(int id,float stride,float windup,float fall) const {
    if(fall>0)return death.sample(fall/2.26f);
    if(windup>0)return attack.sample(1-windup/.39f);
    auto& clip=(id&1)?alternate:walk;
    return clip.sample(fmod(stride/(id&1?12.f:16.f),1.f));
}
Vec Retail::head(int id,float stride,float windup) const {
    auto& joint=pose(id,stride,windup,0)[39];
    auto pos=rotate(joint.rotation,{1,0,65});
    for(int i=0;i<3;i++)pos[i]+=joint.translation[i];
    return pos;
}
Pose Retail::anchorClaw(const ViewModel& rig,const Pose& clip,Vec target,float reach) const {
    // Each animation is authored at a fixed distance. Fit the main chain
    // to the world anchor in view space, retaining the clip's curls and
    // keeping all three articulated claws together at the flash joint.
    constexpr unsigned chain[]={4,9,14,19,24,29,34,39,44,49,54,59,64,69,74,79,81,83,85,87,89,90,91,92,93,94};
    Pose out=clip;
    auto joint=[&](unsigned i) {
        Vec p=rotate(clip[i].rotation,rig.bind[i].translation);
        for(int k=0;k<3;k++)p[k]+=clip[i].translation[k];
        return p;
    };
    Vec base=joint(chain[0]),tip=joint(94);
    reach=clamp(reach,0.f,1.f);
    // The bind chain runs along +X. Turn each cross section to face
    // the new tangent so the bent source pose cannot fold it inside out.
    Vec axis{};
    for(int k=0;k<3;k++)axis[k]=target[k]-base[k];
    float length=hypot(axis[0],axis[1],axis[2]);
    if(length<1)return out;
    for(auto& x:axis)x/=length;
    Quat facing=axis[0]<-.997f?Quat{0,0,1,0}:unit({0,-.5f*axis[2],.5f*axis[1],.5f+.5f*axis[0]});
    auto set=[&](unsigned i,Quat q,Vec end) {
        auto orig=clip[i].rotation;
        float dot=0;
        for(int k=0;k<4;k++)dot+=orig[k]*q[k];
        for(int k=0;k<4;k++)q[k]=lerp(orig[k],dot<0?-q[k]:q[k],reach);
        auto& result=out[i];
        result.rotation=unit(q);
        Vec pivot=rotate(result.rotation,rig.bind[i].translation),p=joint(i);
        for(int k=0;k<3;k++)result.translation[k]=lerp(p[k],end[k],reach)-pivot[k];
    };
    for(unsigned j=0;j<size(chain);++j) {
        float t=float(j)/(size(chain)-1);
        Vec p=joint(chain[j]);
        for(int k=0;k<3;k++) {
            float bend=p[k]-lerp(base[k],tip[k],t);
            p[k]=lerp(base[k],target[k],t*t)+.13f*bend;
        }
        set(chain[j],facing,p);
    }
    auto adjust=mul(facing,conjugate(clip[94].rotation));
    for(unsigned i=95;i<rig.rig.size();++i) {
        Vec p=joint(i);
        for(int k=0;k<3;k++)p[k]-=tip[k];
        p=rotate(adjust,p);
        for(int k=0;k<3;k++)p[k]+=target[k];
        set(i,mul(adjust,clip[i].rotation),p);
    }
    return out;
}
Retail::Retail(const World& world,int commonFd,int uiFd) {
    auto& right=world.beastRig[0].rig;
    check(right.size()==107 && right[4].name=="tag_tentacle_main_01" &&
          right[93].name=="tag_tentacle_main_25" && right[94].name=="tag_flash","Invalid grapple arm");
    auto b=zone(commonFd,80628036);
    const auto names=scriptNames(b);
    walk=decodeClip(world.rig,b,names,"ai_zombie_walk_v1",0x2b56d97,90);
    alternate=decodeClip(world.rig,b,names,"ai_zombie_walk_v2",0x2b63674,111);
    attack=decodeClip(world.rig,b,names,"ai_zombie_walk_attack_v1",0x2bbf641,209);
    death=decodeClip(world.rig,b,names,"ai_zombie_death_v2",0x2bcf6e2,279);
    auto view=[&](string name,size_t start) {
        auto& m=world.bloodhound;
        return decodeClip(m.rig,m.tracks,m.names,
                          "vm_38_special_"+name,start-0x7cb8400,0,&m.bind);
    };
    idle=view("idle",0x7cb8583);
    fire=view("fire",0x7cb90d7);
    reload=view("reload_empty",0x7cba6d0);
    auto triton=[&](string name,size_t start) {
        auto& m=world.rk5;
        return decodeClip(m.rig,m.tracks,m.names,"vm_triton_"+name,start-0x19b02500,0,&m.bind);
    };
    burstIdle=triton("idle",0x19b0260f);
    burstFire=triton("fire",0x19b030f7);
    burstReload=triton("reload",0x19b06fcc);
    burstEmpty=triton("reload_empty",0x19b0bb0d);
    melee=triton("gunbutt_swipe",0x19b0426b);
    for(int i=0;i<2;++i) {
        auto& m=world.beastRig[i];
        auto clip=[&](string suffix,size_t at,size_t extra=0) {
            return decodeClip(m.rig,world.beastRig[0].tracks,m.names,"vm_zod_tentacles_"+suffix,
                              at-0x5416700,extra,&m.bind);
        };
        beastIdle[i]=i?clip("left_idle",0x55ce22e,32):clip("right_idle",0x5422305);
        beastStrike[i]=clip("lunge_out",0x54709e6);
        beastRaise[i]=clip("raise",0x547dc94);
        beastRun[i]=clip("sprint_loop",0x54aec08);
        if(i)beastShock=clip("left_shock_out",0x55f9c99);
        else {
            grappleOut=clip("grapple_out",0x5468286);
            grapplePull=clip("grapple_pull",0x545644c);
            grappleIn=clip("grapple_in",0x545f933);
        }
    }
    auto& keyRitual=world.ritualRig;
    auto keyClip=[&](string action,size_t pos,size_t delta) {
        return decodeClip(keyRitual.rig,keyRitual.tracks,keyRitual.names,
                          "p7_fxanim_zm_zod_redemption_key_ritual_"+action+"_anim",
                          pos-0x6e9c000,delta,&keyRitual.bind);
    };
    ritualStart=keyClip("start",0x6e9cd0f,36);
    ritualLoop=keyClip("loop",0x6ea0195,52);
    ritualFast=keyClip("loop_fast",0x6ea143d,68);
    ritualEnd=keyClip("end",0x6ea4587,36);
    ritualIdle=keyClip("end_idle",0x6ea9e09,36);
    auto sacrifice=[&](auto& victim,string action,size_t pos) {
        return decodeClip(victim.rig,world.victimRig.tracks,victim.names,
                          "ai_zombie_zod_ritual_sacrifice_"+action,pos-0x6eaa100,36,&victim.bind);
    };
    victimIntro=sacrifice(world.victimRig,"intro",0x6eaa2d9);
    victimLoop=sacrifice(world.victimRig,"loop",0x6f3858d);
    victimOutro=sacrifice(world.victimRig,"outro",0x6f4df47);
    partnerIntro=sacrifice(world.partnerRig,"intro",0x6eaa2d9);
    partnerLoop=sacrifice(world.partnerRig,"loop",0x6f3858d);
    partnerOutro=sacrifice(world.partnerRig,"outro",0x6f4df47);
    auto& worm=world.wormRig;
    wormIdle=decodeClip(worm.rig,worm.tracks,worm.names,"ai_zombie_zod_gateworm_idle_loop",
                        0x6f79a0f-0x6f79000,36,&worm.bind);
    // The key controls both the sound loop and the client's flag::set events.
    auto markers=[&](size_t offset,const Clip& clip) {
        auto& bytes=keyRitual.tracks;
        auto name=[&](size_t at)->const string& {return keyRitual.names.at(read<unsigned>(bytes,at));};
        auto end=find(bytes.begin()+offset,bytes.end(),0);
        check(end!=bytes.end(),"Missing key animation name");
        size_t notes=(end-bytes.begin())+1+read<uint16_t>(bytes,offset-182)*4;
        for(unsigned i=0;i<bytes.at(offset-48);i++) {
            auto at=notes+i*16;
            auto& kind=name(at);
            float time=read<float>(bytes,at+4)*clip.duration();
            if(kind=="call client script function on level") {
                auto& flag=name(at+12);
                if(flag=="set_ritual_finished_flag")victimExit=time;
                if(flag=="set_ritual_key_vanish_flag")keyVanish=time;
            } else if(kind=="start looping sound" && name(at+8)=="zmb_zod_ritual_key_loop")humStart=time;
            else if(kind=="stop looping sound" && name(at+8)=="zmb_zod_ritual_key_loop")humStop=time;
        }
    };
    markers(0x6e9cd0f-0x6e9c000,ritualStart);
    markers(0x6ea4587-0x6e9c000,ritualEnd);
    check(humStart>0 && humStart<ritualStart.duration() && humStop>0 && humStop<victimExit &&
          wormReveal()<keyVanish && keyVanish<ritualEnd.duration(),"Missing ritual markers");
    auto& keeper=world.keeperRig;
    keeperHead=keeper.bind.at(70).translation;
    constexpr size_t run=0xefafb58-0xef9e000,attackAt=0xef9edd5-0xef9e000;
    keeperRun=decodeClip(keeper.rig,keeper.tracks,keeper.names,"ai_zombie_zod_keeper_run_v1",run,90,&keeper.bind);
    keeperAttack=decodeClip(keeper.rig,keeper.tracks,keeper.names,"ai_zombie_zod_keeper_attack_v3",attackAt,36,&keeper.bind);
    auto notesAt=[&](size_t at){return at+strlen((const char*)keeper.tracks.data()+at)+1+4*read<uint16_t>(keeper.tracks,at-182);};
    auto melee=notesAt(attackAt);
    check(keeper.names.at(read<unsigned>(keeper.tracks,melee+8))=="zombie_melee","Missing Keeper melee note");
    keeperStrike=read<float>(keeper.tracks,melee+4)*keeperAttack.duration();
    auto motion=notesAt(run)+16*keeper.tracks.at(run-48);
    keeperTravel=read<float>(keeper.tracks,motion+44)*65535.f;
    check(keeperTravel>100 && keeperTravel<400 && keeperStrike>0 && keeperStrike<keeperAttack.duration(),
          "Invalid Keeper timing");
    auto& arm=world.craneRig;
    auto& crate=world.cargoRig;
    crane=decodeClip(arm.rig,world.boxRig.tracks,arm.names,"p7_fxanim_zm_zod_crane_crate_anim",
                     0x83f41ae - 0x834f000,36,&arm.bind);
    cargo=decodeClip(crate.rig,world.boxRig.tracks,crate.names,"p7_fxanim_zm_zod_crate_breakable_03_junction_anim",
                     0x84060b8-0x834f000,2240,&crate.bind);
    canalBreak=decodeClip(crate.rig,crate.tracks,crate.names,"p7_fxanim_zm_zod_crate_breakable_03_canal_anim",
                          0xf1e237a-0xf1e2000,36,&crate.bind);
    check(crane.events.size()==4 && cargo.events.size()==1 && canalBreak.events.size()==1,"Missing crate events");
    // Propagate the hide/show notes through the shared rig for each clip.
    auto visibility=[&](const Bytes& tracks,size_t clipName,auto& result) {
        size_t ids=find(tracks.begin()+clipName,tracks.end(),0)-tracks.begin()+1;
        size_t notes=ids+4*read<uint16_t>(tracks,clipName-182);
        vector<pair<float,float>> visible(crate.rig.size(),{0,2});
        for(unsigned i=0;i<tracks.at(clipName-48);i++) {
            size_t p=notes+16*i;
            auto& action=crate.names.at(read<unsigned>(tracks,p));
            if(action!="hide bone" && action!="show offhand" && action!="show bone")continue;
            auto& joint=crate.names.at(read<unsigned>(tracks,p+8));
            auto t=read<float>(tracks,p+4);
            for(size_t j=0;j<crate.rig.size();j++)if(crate.rig[j].name==joint) {
                if(action=="hide bone")visible[j].second=t;
                else visible[j]={t,2};
            }
        }
        for(size_t i=1;i<visible.size();i++) {
            auto parent=visible[crate.rig[i].parent];
            visible[i].first=max(visible[i].first,parent.first);
            visible[i].second=min(visible[i].second,parent.second);
        }
        size_t start=0;
        for(auto count:world.cargo.counts) {
            auto interval=visible.at(world.cargo.skin.at(world.cargo.indices.at(start)).joints[0]);
            for(unsigned j=0;j<count;j++) {
                auto& skin=world.cargo.skin.at(world.cargo.indices.at(start++));
                for(int k=0;k<4;k++)if(skin.weights[k])
                    check(interval==visible.at(skin.joints[k]),"Ambiguous crate visibility");
            }
            result.push_back(interval);
        }
    };
    visibility(world.boxRig.tracks,0x84060b8-0x834f000,cargoVisibility);
    visibility(crate.tracks,0xf1e237a-0xf1e2000,canalVisibility);
    auto& stair=world.stairRig;
    auto& gate=world.grillRig;
    stairsOpen=decodeClip(stair.rig,world.boxRig.tracks,stair.names,"p7_fxanim_zm_zod_mechanical_stairs_open_anim",
                          0x838a9da-0x834f000,36,&stair.bind);
    grillOpen=decodeClip(gate.rig,gate.tracks,gate.names,"p7_fxanim_zm_zod_gate_scissor_short_open_anim",
                         0x5cc4b33-0x5cc4900,36,&gate.bind);
    auto& clipMesh=world.stairClip;
    for(size_t i=0;i<clipMesh.vertices.size();i++) {
        auto& skin=clipMesh.skin.at(i);
        Vec p{};
        for(int k=0;k<4;k++)if(skin.weights[k]) {
            auto& joint=stairsOpen.frames.back().at(skin.joints[k]);
            auto v=rotate(joint.rotation,clipMesh.vertices[i].position);
            for(int j=0;j<3;j++)p[j]+=(v[j]+joint.translation[j])*(skin.weights[k]/255.f);
        }
        stairFloor.push_back(p);
    }
    auto& box=world.boxRig;
    boxStart=decodeClip(box.rig,box.tracks,box.names,"p7_fxanim_zm_zod_power_box_start_anim",
                        0x844f959-0x834f000,36,&box.bind);
    boxIdle=decodeClip(box.rig,box.tracks,box.names,"p7_fxanim_zm_zod_power_box_idle_anim",
                       0x844f6d3-0x834f000,36,&box.bind);
    auto& key=world.keyRig;
    keyIdle=decodeClip(key.rig,key.tracks,key.names,"p7_fxanim_zm_zod_summoning_key_idle_anim",
                       0x6e96eac-0x6e96d00,36,&key.bind);
    auto take=[&](string suffix){hud[suffix]=inlineImage("uie_t7_zm_hud_"+suffix,b);};
    hud.emplace("grapple",world.hookIcon);
    for(int i=1;i<=5;i++)take("rnd_mrk"+to_string(i)+"def");
    for(int i=0;i<=9;i++)take("rnd_nmbr"+to_string(i));
    for(auto key:{"panel_ammo","panel_rnd","ammo_elmclipamo","ammo_elmttlamo"})take(key);
    for(auto key:{"revive_skull","revive_ringmiddle","revive_ringtop","revive_glow"})take(key);
    auto ui=zone(uiFd,1415932);
    string_view data((char*)ui.data(),ui.size());
    string name="fonts/refrigeratordeluxe-regular.ttf";
    size_t p=data.find(name+'\0');
    check(p!=data.npos,"Missing display typeface");
    p+=name.size()+1;
    auto be=[&](size_t at,int count) {
        size_t n=0;
        for(int i=0;i<count;i++)n=n*256+ui.at(p+at+i);
        return n;
    };
    auto tables=be(4,2);
    check(be(0,4)==65536 && tables>0 && tables<=128,"Invalid display typeface");
    size_t size=12+tables*16;
    for(size_t i=0;i<tables;i++)size=max(size,be(20+16*i,4)+be(24+16*i,4));
    size=(size+3)&~size_t(3);
    check(size<=ui.size()-p,"Truncated display typeface");
    font.assign(ui.begin()+p,ui.begin()+p+size);
}

// SoundPool and SDL_mixer both accept a bounded FLAC slice. Reject other
// bank layouts and leave unmapped events silent.
vector<Sample> samples(int fd,int levelFd) {
    struct stat s{};
    check(fstat(fd,&s)==0 && s.st_size>2048,"Invalid Zombies sound bank");
    auto block=[&](uint64_t offset,size_t n) {
        Bytes b(n);
        check(offset<=uint64_t(s.st_size) && n<=s.st_size-offset &&
              pread(fd,b.data(),n,offset)==ssize_t(n),"Short sound bank read");
        return b;
    };
    auto header=block(0,64);
    unsigned count=read<unsigned>(header,20);
    auto table=read<uint64_t>(header,40);
    check(read<unsigned>(header,0)==0x23585532 && read<unsigned>(header,4)==15 &&
          read<unsigned>(header,8)==36 && count==3271,"Unsupported zm_common sound bank");
    vector<Sample> result;
    auto add=[&](unsigned row,string label) {
        auto name=block(s.st_size-(count-row)*128ull,128);
        auto data=block(table+row*36ull,36);
        string actual(name.begin(),find(name.begin(),name.end(),0));
        auto offset=read<uint64_t>(data,16);
        auto length=read<unsigned>(data,4);
        check(actual.find(label)!=string::npos && offset<table && length<=table-offset &&
              length>42 && length<8*1024*1024 && block(offset,4)==Bytes{'f','L','a','C'},
              "Unexpected Zombies sound entry");
        // FLAC STREAMINFO packs the channel count and total sample count
        // into a big-endian word. Android SoundPool expands to signed 16-bit.
        auto info=block(offset,26);
        check((info[4]&127)==0,"Missing FLAC stream information");
        uint64_t stream=0;
        for(int i=18;i<26;i++)stream=(stream<<8)|info[i];
        auto channels=1+((stream>>41)&7);
        auto frames=stream&0xfffffffffull;
        result.push_back({actual,offset,length,fd==levelFd,2*frames*channels});
    };
    // Indices match Cue. The revolver uses the shared pistol report tail.
    add(2551,"wpn_pistol_decay_ext");
    add(911,"fly_38_hammer_back");
    add(910,"fly_38_cylinder_open");
    add(1361,"flesh_00");
    add(2972,"zombie_head_00");
    add(3222,"swipe_00");
    add(2469,"swing_00");
    result.push_back({});
    add(164,"chr_death_impact");
    add(3069,"amb_00");
    add(3261,"common\\accept");
    add(2574,"wpn_pistol_burst.");
    add(921,"fly_triton_mag_in_01");
    add(909,"fly_38_cylinder_latch");
    add(913,"fly_38_shells_out");
    add(912,"fly_38_shells_in");
    add(908,"fly_38_cylinder_close");
    add(922,"fly_triton_mag_out_02");
    add(923,"fly_triton_slide_back_01");
    add(924,"fly_triton_slide_forward_01");
    add(177,"chr\\revive\\open.");
    add(176,"chr\\revive\\close.");
    add(3227,"powerups\\common\\grab.");
    add(3229,"powerups\\common\\spawn.");
    add(3231,"double\\off\\off_00");
    add(3232,"instakill\\instakill_00");
    add(3234,"maxammo\\max_ammo_00");
    add(3235,"nuke\\nuke_flash");
    fd=levelFd;
    check(fstat(fd,&s)==0 && s.st_size>2048,"Missing Shadows of Evil sound bank");
    header=block(0,64);
    count=read<unsigned>(header,20);table=read<uint64_t>(header,40);
    check(read<unsigned>(header,0)==0x23585532 && read<unsigned>(header,4)==15 &&
          read<unsigned>(header,8)==36 && count==996,"Unsupported zm_zod sound bank");
    add(619,"beastmode\\1straise.");
    add(626,"crate_small_break.");
    add(627,"shock_charge.");
    add(660,"beastmode_melee_00.");
    add(646,"grapple_fire_00.");
    add(648,"grapple_imp_00.");
    add(651,"grapple_pullin_00.");
    add(653,"grapple_retract.");
    add(665,"machine_start.");
    add(664,"machine_loop.");
    add(893,"unlatch.");
    add(885,"gate_left.");
    add(886,"gate_right.");
    for(int i=0;i<6;i++)add(887+i,"stair_open_0"+to_string(i)+".");
    add(689,"crane_move_1.");
    add(687,"crane_arm_sway.");
    add(686,"crane_arm_open.");
    add(690,"crane_move_2.");
    add(688,"crane_box_impact.");
    add(789,"relic_pickup.");
    add(804,"ritual_piece_place.");
    add(754,"portal_spawn_0.");
    add(749,"portal_end_0.");
    add(464,"keeper_attack.");
    add(482,"vox_death_0.");
    add(803,"ritual_key_start.");
    add(801,"ritual_key_end.");
    add(793,"barrier_up_00.");
    add(792,"barrier_down.");
    add(791,"worm_pickup.");
    add(799,"ritual_death.");
    add(802,"ritual_key_loop.");
    add(797,"key_recombine.");
    add(796,"key_poof.");
    add(790,"worm_lp.");
    add(625,"crate_big_break.");
    check(result.size()==size_t(Cue::count),"Incomplete cue table");
    return result;
}
}
