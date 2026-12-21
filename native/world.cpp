#include "world.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace t7 {
namespace {
using namespace std;
void check(bool ok,const char* error) { if(!ok) throw runtime_error(error); }

// Decompressed stream offsets for one retail zone revision. No process addresses.
// Retain just the tables we consume, even when a block crosses table boundaries.
constexpr size_t entity=0x90e84dd, mats=0xf400000, header=0x10831709,
                 xyz=0x139fd393, uv=0x14dd3487, elements=0x16ee2b73,
                 surfaces=0x177396f1, finish=0x17862211;
struct Region {
    size_t base;
    Bytes data;
    Region(size_t start,size_t end):base(start),data(end-start){}
    void read(size_t pos,span<const uint8_t> chunk) {
        size_t a=max(base,pos), b=min(base+data.size(),pos+chunk.size());
        if(a<b) memcpy(data.data()+a-base,chunk.data()+a-pos,b-a);
    }
    template<typename T> T get(size_t at) const {
        check(data.size()>=sizeof(T) && at>=base && at-base<=data.size()-sizeof(T),"World read outside table");
        T x;
        memcpy(&x,data.data()+at-base,sizeof(x));
        return x;
    }
    string_view view() const {return {reinterpret_cast<const char*>(data.data()),data.size()};}
};

vector<Vec> starts(string_view text,World& world) {
    check(text.starts_with("maps/zm/zm_zod.d3dbsp"),"Wrong zone or unsupported zm_zod revision");
    text.remove_prefix(22);
    text=text.substr(0,text.find('\0'));
    vector<Vec> out;
    vector<Gate> barriers;
    map<string,World::Box> boxes;
    map<string,int> circuits;
    map<string,unsigned> parts;
    while(!text.empty()) {
        size_t end=text.find('}');
        if(end==string_view::npos) break;
        auto item=text.substr(0,end);
        text.remove_prefix(end+1);
        bool enemy=item.find("\"targetname\" \"zone_start_spawners\"")!=string_view::npos &&
                   item.find("\"script_noteworthy\" \"spawn_location\"")!=string_view::npos;
        bool burst=item.find("\"zombie_weapon_upgrade\" \"pistol_burst\"")!=string_view::npos;
        auto value=[&](string_view key)->string {
            string token="\""+string(key)+"\" \"";
            size_t p=item.find(token);
            if(p==string_view::npos)return {};
            p+=token.size();
            return string(item.substr(p,item.find('"',p)-p));
        };
        auto name=value("targetname"),note=value("script_noteworthy");
        if(name=="district_area" && !note.empty())world.districts.push_back(note);
        bool volume=note=="player_volume" && name.starts_with("zone_");
        bool entry=note=="spawn_location" && name.starts_with("zone_") && name.ends_with("_spawners");
        bool gate=name=="zombie_door" && value("classname")=="trigger_use";
        bool barrier=value("classname")=="zbarrier_zm_zod_gate_scissor";
        bool revive=name=="zm_perk_machine" && note=="specialty_quickrevive" && value("model")=="p7_zm_vending_revive";
        bool kiosk=name=="beast_mode_kiosk" && value("model")=="p7_zm_zod_beast_basin";
        bool hook=name=="grapple_target" && value("model")=="p7_zm_zod_beast_gargoyle";
        bool box=value("prefabname")=="powerbox";
        bool stair=name=="stair_staircase" || name=="stair_gate";
        bool pen=name=="memento_magician_drop_point" || name=="quest_ritual_item_placed_magician";
        bool table=name=="ritual_pedestal" && value("script_string")=="ritual_magician";
        bool useTable=name=="quest_ritual_usetrigger_magician";
        bool rubyUse=name=="quest_ritual_usetrigger_detective";
        bool rubyAnchor=name=="defend_area_detective";
        bool rubySpawn=name=="defend_area_spawn_point_detective" && note=="spawn_location";
        bool rubyVolume=name=="defend_area_volume_detective" && value("model")=="?85";
        bool scriptTable=name=="ritual_pedestal" && (value("script_string")=="ritual_detective" ||
                         value("script_string")=="ritual_femme");
        bool rubyCircle=name=="quest_ritual_magic_circle_on" && value("script_string")=="ritual_detective";
        bool defense=name=="defend_area_spawn_point_magician" && note=="spawn_location";
        bool center=name=="defend_area_volume_magician" && value("model")=="?68";
        bool anchor=name=="defend_area_magician";
        bool circle=name=="quest_ritual_magic_circle_on" && value("script_string")=="ritual_magician";
        bool keeper=name=="memento_spawn_point_magician" && note=="spawn_location";
        bool guard=name=="memento_spawn_point_detective" && note=="spawn_location";
        bool badge=name=="memento_detective_drop_point";
        bool cargo=value("scriptbundlename")=="p7_fxanim_zm_zod_crate_breakable_03_canal_bundle";
        bool smash=name=="memento_detective_drop" && note=="beast_melee_only" && value("model")=="?79";
        if(name=="ritual_zombie_spawner")
            check(value("classname")=="actor_spawner_zm_zod_redkeeper_zombie","Unknown ritual actor");
        bool crate=value("scriptbundlename")=="p7_fxanim_zm_zod_crate_breakable_03_start_bundle";
        bool unlock=name=="unlock_quest_key" && note=="beast_melee_only";
        bool key=name=="quest_key_pickup" && value("model")=="p7_fxanim_zm_zod_summoning_key_mod";
        auto fx=value("fxdef");
        bool omni=value("classname")=="build_light" && value("PRIMARY_TYPE")=="PRIMARY_OMNI";
        bool candle=fx.starts_with("light/fx_light_candle_");
        bool fire=fx.starts_with("light/fx_light_barrel_fire_");
        if(!stair && !box && !hook && !kiosk && !crate && !unlock && !key && !revive && !omni && !candle && !fire && !entry && !barrier && !gate && !volume &&
           !rubySpawn && !rubyVolume && !rubyUse && !scriptTable && !rubyCircle && !rubyAnchor &&
           !guard && !badge && !cargo && !smash &&
           !keeper && !pen && !table && !useTable && !burst && !defense && !center && !anchor &&
           !circle && name!="initial_spawn_points" && name!="quest_personal_item_canal_door")continue;
        auto p=item.find("\"origin\" \"");
        Vec v{};
        check(p!=string_view::npos && sscanf(string(item.substr(p+10,96)).c_str(),"%f %f %f",
              &v[0],&v[1],&v[2])==3,"Missing spawn coordinates");
        for(float x:v) check(isfinite(x) && abs(x)<50000,"Invalid spawn coordinates");
        if(name=="quest_personal_item_canal_door") {
            check(world.canalOrigin==Vec{} && value("model")=="*130","Unknown Canals grate");
            world.canalOrigin=v;
        } else if(useTable)world.ritualTrigger=v;
        else if(center)world.defenseCenter=v;
        else if(rubyUse)world.detectiveTrigger=v;
        else if(scriptTable) {
            float yaw=0;
            auto angles=value("angles");
            check(value("model")=="p7_zm_zod_table_ritual" && (angles.empty() ||
                  (sscanf(angles.c_str(),"%*f %f",&yaw)==1 && isfinite(yaw))),"Invalid ritual pedestal");
            world.scriptTables.push_back({v,yaw*.01745329252f});
        }
        else if(rubyAnchor)world.detectiveAnchor=v;
        else if(rubyVolume)world.detectiveCenter=v;
        else if(smash)world.badgeTrigger=v;
        else if(pen || table || keeper || defense || anchor || circle || guard || badge || cargo || rubyCircle || rubySpawn) {
            float yaw;
            check(sscanf(value("angles").c_str(),"%*f %f",&yaw)==1 && isfinite(yaw),"Invalid ritual orientation");
            auto& dest=rubySpawn?world.detectiveSpawns.emplace_back():
                       rubyCircle?world.detectiveCircle:circle?world.ritualCircle:
                       defense?world.defenseSpawns.emplace_back():anchor?world.ritualAnchor:
                       guard?world.badgeSpawns.emplace_back():badge?world.badgeDrop:cargo?world.badgeCrate:
                       keeper?world.keeperSpawns.emplace_back():table?world.ritualTable:
                       name=="memento_magician_drop_point"?world.penDrop:world.penTable;
            dest={v,yaw*.01745329252f};
        } else if(stair) {
            auto& route=world.stairs[value("script_string")];
            auto flag=value("script_flag_set");
            check(!flag.empty() && (route.flag.empty() || route.flag==flag),"Stair flag mismatch");
            route.flag=flag;
            float yaw;
            check(sscanf(value("angles").c_str(),"%*f %f",&yaw)==1 && isfinite(yaw),"Bad stair orientation");
            World::Placement placement{v,yaw*.01745329252f};
            if(name=="stair_staircase")route.base=placement;
            else route.gates.push_back(placement);
        } else if(box) {
            const bool trigger=name=="use_elec_switch";
            auto id=trigger?value("target"):name;
            int circuit=stoi(value("script_int"));
            check(!id.empty() && circuit>0 && circuit<32 && circuits.emplace(id,circuit).first->second==circuit,
                  "Inconsistent transformer binding");
            auto& b=boxes[id];
            unsigned part=0;
            if(trigger && note=="ooze_only" && value("classname")=="trigger_use") {
                world.switches.push_back({id,circuit});
                b.trigger=v;part=1;
            } else if(note=="elec_switch_fx") {
                b.light=v;part=2;
            } else if(value("model")=="p7_zm_zod_power_box_yellow") {
                check(sscanf(value("angles").c_str(),"%*f %f",&b.yaw)==1 && isfinite(b.yaw),"Invalid switch yaw");
                b.pos=v;b.yaw*=.01745329252f;part=4;
            }
            check(part && !(parts[id]&part),"Invalid transformer entity");
            parts[id]|=part;
        }
        else if(kiosk)world.basins.push_back(v);
        else if(hook) {
            float yaw=0;
            check(sscanf(value("angles").c_str(),"%*f %f",&yaw)==1 && isfinite(yaw),"Missing grapple orientation");
            world.hooks.push_back({v,yaw*.01745329252f});
        }
        else if(unlock)world.crateTrigger=v;
        else if(key)world.keyPos=v;
        else if(crate)world.cratePos=v;
        else if(revive) {
            world.revive=v;
            world.reviveCircuit=stoi(value("script_int"));
            float yaw=0;
            check(sscanf(value("angles").c_str(),"%*f %f",&yaw)==1 && isfinite(yaw),"Missing perk orientation");
            world.reviveYaw=yaw*.01745329252f;
        } else if(omni) {
            Vec color{};
            float stops=stof(value("stops")),radius=stof(value("radius"));
            check(sscanf(value("_color").c_str(),"%f %f %f",&color[0],&color[1],&color[2])==3 &&
                  radius>0 && radius<=380 && isfinite(stops),"Invalid map light");
            for(auto& x:color) {
                check(isfinite(x) && x>=0 && x<=1,"Invalid map light color");
                x*=exp2(clamp(stops,-8.f,10.f)*.5f-1.f);
            }
            world.lights.push_back({v,color,radius});
        } else if(candle || fire) {
            // FX entities give us positions. Approximate the light until the
            // effect graphs themselves can supply intensity and falloff.
            float gain=fire?4.f:fx.find("bright")!=string::npos?1.8f:.8f;
            world.lights.push_back({v,{gain,gain*.45f,gain*.12f},fire?260.f:104.f});
        } else if(barrier) {
            float yaw=0;
            check(sscanf(value("angles").c_str(),"%*f %f",&yaw)==1,"No gate orientation");
            barriers.push_back({{},name,v,0,yaw*.01745329252f});
        } else if(burst)world.wallBuy=v;
        else if(volume)world.volumes.push_back({name,v});
        else if(entry) {
            if(enemy)world.entrances.push_back(v);
            world.spawnLocations.push_back({name.substr(0,name.size()-9),v});
        } else if(gate) {
            auto cost=stoi(value("zombie_cost"));
            check(cost>0 && cost<10000,"Invalid gate cost");
            world.gates.push_back({value("script_flag"),value("target"),v,cost});
        } else out.push_back(v);
    }
    for(auto& gate:world.gates) {
        bool found=false;
        for(auto& b:barriers)if(b.target==gate.target &&
                hypot(b.pos[0]-gate.pos[0],b.pos[1]-gate.pos[1])<48) {
            gate.pos=b.pos;gate.yaw=b.yaw;found=true;break;
        }
        check(found,"Missing gate model origin");
    }
    check(world.keeperSpawns.size()==2 && world.penDrop.pos!=Vec{} && world.penTable.pos!=Vec{} && world.ritualTrigger!=Vec{} &&
          world.ritualTable.pos!=Vec{},"Missing magician entities");
    check(world.detectiveTrigger!=Vec{} && world.detectiveAnchor!=Vec{} && world.scriptTables.size()==2 &&
          world.detectiveCircle.pos!=Vec{},"Missing detective ritual entities");
    check(world.stairs.size()==5,"Missing mechanical stairs");
    for(auto& [_,route]:world.stairs)
        check(route.gates.size()==2 && route.base.pos!=Vec{},"Incomplete stair assembly");
    check(boxes.size()==16 && boxes.size()==world.switches.size(),"Missing transformer entities");
    for(auto& binding:world.switches) {
        check(parts.at(binding.target)==7,"Incomplete transformer");
        world.boxes.push_back(boxes.at(binding.target));
    }
    check(out.size()==4,"Unexpected initial spawn count");
    check(world.revive!=Vec{},"Missing Quick Revive machine");
    return out;
}

using Images=unordered_map<string,unsigned>;
// Some world materials carry their own image descriptors. Other slots point
// outside the material, so keep name-based matches explicitly distinguishable.
int inlineColor(const Region& r,size_t start,size_t limit,unsigned n,const Images& images,uint64_t& alias,Material& material) {
    if(n<1 || n>16) return -1;
    auto bytes=r.view();
    for(size_t p=start;p+32*n<=min(limit,start+65536);++p) {
        auto u32=[&](size_t pos){return r.get<uint32_t>(r.base+pos);};
        unsigned i=0;
        for(;i<n;i++) {
            size_t slot=p+32*i;
            if((uint8_t(bytes[slot+7])!=0x50 && uint8_t(bytes[slot+7])!=0xff)
               || u32(slot+12)!=0x3f800000 || u32(slot+16)!=0x3f800000) break;
        }
        if(i!=n) continue;
        size_t q=p+32*n;
        for(i=0;i<n;i++) {
            size_t slot=p+i*32;
            auto ref=r.get<uint64_t>(r.base+slot);
            if(ref!=UINT64_MAX) {
                if(u32(slot+8)==0xa0ab1041) alias=ref;
                continue;
            }
            if(q+264>=limit) return -1;
            size_t pos=q+264;
            auto name=bytes.substr(pos,min<size_t>(192,limit-pos));
            auto end=name.find('\0');
            if(end==string_view::npos) return -1;
            auto it=images.find(string(name.substr(0,end)));
            if(it!=images.end()) {
                switch(u32(slot+8)) {
                case 0x04429a80:material.mask=int(it->second);break;
                case 0x07176bf2:material.occlusion=int(it->second);break;
                case 0xa0ab1041:return int(it->second);
                }
            }
            q=pos+end+1+u32(pos-28);
        }
        break;
    }
    return -1;
}


// Each model serializes one descriptor per LOD followed by a parallel
// material-reference and float array. Aliases share geometry, not materials.
vector<uint64_t> bindings(const Region& r,size_t p,size_t end,unsigned parts) {
    unsigned lods=r.get<uint32_t>(p+64),which=lods>1?lods-2:0;
    for(size_t q=p+392;q+lods*24<end;q++) {
        if(!r.get<uint8_t>(q) || r.get<uint8_t>(q+1)) continue;
        size_t skip=0,len=0;
        for(unsigned j=0;j<lods;j++){
            size_t s=q+j*24;
            auto n=r.get<uint64_t>(s);
            if(!n || n>128 || r.get<uint64_t>(s+8)!=UINT64_MAX ||
               r.get<uint64_t>(s+16)!=UINT64_MAX) {len=0;break;}
            if(j<which) skip+=12*n;
            if(j==which) len=n;
        }
        size_t base=q+lods*24+skip;
        if(len!=parts || base+len*8>end) continue;
        vector<uint64_t> result;
        for(size_t i=0;i<len;i++) result.push_back(r.get<uint64_t>(base+8*i));
        return result;
    }
    return {};
}

void colorConstants(Material& m,const Region& r,size_t start) {
    if(start+296>r.data.size()) return;
    // Two observed constant layouts. Skip non-color entries like UV scales.
    Vec tint=r.get<Vec>(r.base+start+232);
    if(tint[0]==1 && (tint[1]==2 || tint[2]>1)) tint=r.get<Vec>(r.base+start+264);
    for(auto v:tint) if(!isfinite(v) || v<0 || v>1) return;
    if(max({tint[0],tint[1],tint[2]})<.003f) return;
    for(int j=0;j<3;j++) m.tint[j]=sqrt(max(.009f,tint[j]));
    // A mask may be resolved by name later, after the shared references.
    // Preserve both tints even when the inline mask slot was an alias.
    if(m.image<0) {
        m.secondary=m.tint;
        Vec layer=r.get<Vec>(r.base+start+280);
        for(auto x:layer)if(!isfinite(x) || x<0 || x>1)return;
        if(r.get<float>(r.base+start+292)==1)
            for(int j=0;j<3;j++)m.secondary[j]=sqrt(max(.009f,layer[j]));
    }
}

void namedImage(Material& m,const Images& images) {
    string name=m.name;
    // Some decal variants name the colour before the grout in the image
    // directory and after it in the material table.
    for(auto color:{"red","brown"}) {
        string prefix="t7_brick_worn_heavy_grout_"+string(color);
        if(name.starts_with(prefix))name="t7_brick_worn_"+string(color)+"_heavy_grout"+name.substr(prefix.size());
    }
    if(name.starts_with("t7_wood_planks_weathered_teak"))name="t7_wood_planks_weatherd_teak";
    if(name.starts_with("t7_decal_signage_neon_tube_straight_"))
        name="t7_decal_signage_neon_tube_straight_01";
    for(int i=0;i<5;i++) {
        for(auto prefix:{"i_","i_mtl_"}) {
            string candidate=prefix+name+"_c";
            auto it=images.find(candidate);
            if(it==images.end() && candidate.starts_with("i_mtl_")) {
                swap(candidate[3],candidate[4]);
                it=images.find(candidate);
            }
            if(it!=images.end()) {
                m.image=it->second;
                m.match=name==m.name?Match::name:Match::variant;
                return;
            }
        }
        auto p=name.rfind('_');
        if(p==string::npos || p<12) return;
        name.resize(p);
    }
}

vector<Material> materials(const Region& r,const Catalog& catalog,unsigned count,vector<uint64_t>& aliases) {
    Images images;
    for(unsigned i=0;i<count;++i) {
        auto& name=catalog.imageName(i);
        auto [it,fresh]=images.emplace(name,i);
        auto score=[&](unsigned j){return min<uint64_t>(catalog.imagePixels(j),256*256);};
        if(!fresh && score(i)>score(it->second)) it->second=i;
    }
    auto data=r.view().substr(0,header-mats);
    vector<size_t> offsets;
    for(size_t at=64;(at=data.find("wc/",at))!=string_view::npos;at+=3) {
        size_t p=at+3;
        while(p<data.size() && p-at<=192 && ((data[p]>='a' && data[p]<='z') ||
              (data[p]>='0' && data[p]<='9') || data[p]=='_')) ++p;
        if(p-at>=10 && p<data.size() && !data[p]) offsets.push_back(at);
    }
    check(offsets.size()==569,"Unsupported world material table");
    vector<Material> out;
    for(size_t i=0;i<offsets.size();i++) {
        size_t at=offsets[i],end=data.find('\0',at);
        Material m;
        m.name=data.substr(at+3,end-at-3);
        auto has=[&](string_view s){return m.name.find(s)!=string::npos;};
        m.overlay=uint8_t(data[at-45])==5 || has("decal") || has("_blend");
        m.hidden=has("shadowcaster") || has("nodraw") || has("skybox") || has("invisible");
        uint64_t alias=0;
        m.image=inlineColor(r,end+1,i+1<offsets.size()?offsets[i+1]:data.size(),
                            uint8_t(data[at-48]),images,alias,m);
        aliases.push_back(alias);
        if(m.image>=0) m.match=Match::slot;
        auto attempt=[&](const string& base,Match kind) {
            if(m.image>=0) return;
            auto it=images.find("i_"+base+"_c");
            if(it!=images.end()) {m.image=it->second; m.match=kind;}
        };
        attempt(m.name,Match::name);
        // Albedo variants often share a base map. Never label these as
        // verified links. Unmatched surfaces use neutral shading.
        if(!m.overlay && m.image<0) {
            string base=m.name;
            if(has("brick_worn_heavy_grout_red")) attempt("t7_brick_worn_red_heavy_grout",Match::variant);
            if(has("brick_worn_heavy_grout_brown")) attempt("t7_brick_worn_brown_heavy_grout",Match::variant);
            if(has("wood_planks_weathered_teak")) attempt("t7_wood_planks_weatherd_teak",Match::variant);
            for(int j=0;j<6 && m.image<0;++j) {
                size_t cut=base.rfind('_');
                if(cut==string::npos || cut<9) break;
                base.resize(cut);
                attempt(base,Match::variant);
            }
        }
        if(m.image<0) namedImage(m,images);
        if(m.image<0 || has("signage")) colorConstants(m,r,end+1);
        out.push_back(std::move(m));
    }
    return out;
}


// ClipMap brush points are serialized in their own stream. Accept vertical
// prisms only when the upper and lower footprints match the recorded bounds.
constexpr size_t brushVerts=0x1dc67856,brushTable=0x1e31779e,brushEnd=0x1e92980e;
vector<Vec> rim(vector<Vec> pts) {
    sort(pts.begin(),pts.end());
    pts.erase(unique(pts.begin(),pts.end()),pts.end());
    if(pts.size()<3) return {};
    vector<Vec> out;
    for(int pass=0;pass<2;pass++) {
        size_t base=out.size();
        for(auto& p:pts) {
            while(out.size()>=base+2) {
                Vec a=out[out.size()-2],b=out.back();
                if((b[0]-a[0])*(p[1]-a[1])>(b[1]-a[1])*(p[0]-a[0])) break;
                out.pop_back();
            }
            out.push_back(p);
        }
        out.pop_back();
        reverse(pts.begin(),pts.end());
    }
    return out;
}
void loadBrushes(World& w,const Region& r) {
    size_t first=0;
    for(size_t p=brushTable;p<brushEnd;p+=112) {
        size_t n=r.get<uint32_t>(p+88);
        check(n<=467002-first && r.get<uint64_t>(p+96)==0x5000000013c01539ull+12*first,
              "Invalid brush point range");
        size_t start=brushVerts+first*12;
        first+=n;
        // In this revision the inline brush models begin with *1, a
        // volume_fpstool centred on its own origin. These bounds need the
        // owning entity's transform and contents. Inserting the raw faces
        // here created a wall through Junction at Y = -4964.
        constexpr size_t inlineStart=brushTable+56382*112;
        if(p==inlineStart)check(r.get<Vec>(p)==Vec{-3936,-4964,-774} &&
                                r.get<Vec>(p+16)==Vec{3936,4964,774},"Unexpected inline brush boundary");
        if(p>=inlineStart)continue;
        // Observed solid and player clip bits in this zone.
        if(!(r.get<uint32_t>(p+12)&0x10001) || n<6 || n>64) continue;
        Vec lo=r.get<Vec>(p),hi=r.get<Vec>(p+16);
        if(!(hi[2]-lo[2]>.2f)) continue;
        vector<Vec> bottom,top;
        Vec a=hi,b=lo;
        for(size_t j=0;j<n;j++) {
            Vec v=r.get<Vec>(start+j*12);
            for(int k=0;k<3;k++) {
                check(isfinite(v[k]) && abs(v[k])<100000,"Invalid brush coordinate");
                a[k]=min(a[k],v[k]);b[k]=max(b[k],v[k]);
            }
            bool low=abs(v[2]-lo[2])<.05f,high=abs(v[2]-hi[2])<.05f;
            if(!low && !high) break;
            v[2]=lo[2];
            (low?bottom:top).push_back(v);
        }
        if(bottom.size()+top.size()!=n) continue;
        auto lower=rim(std::move(bottom)),upper=rim(std::move(top));
        if(lower.size()<3 || lower.size()!=upper.size()) continue;
        bool valid=true;
        for(int k=0;k<3;k++) valid&=abs(a[k]-lo[k])<.05f && abs(b[k]-hi[k])<.05f;
        for(size_t i=0;i<lower.size();i++) for(int k=0;k<2;k++)
            valid&=abs(lower[i][k]-upper[i][k])<.05f;
        if(valid) w.brushes.push_back({lo,hi,std::move(lower),bool(r.get<uint32_t>(p+12)&1)});
    }
    check(first==467002,"Incomplete brush point table");
}

// Model descriptors in the map-specific portion of the T7 asset directory.
// Resolve shared LOD records through their directory references, never by
// guessing that similarly named props share vertex buffers.
constexpr size_t directoryStart=0x4eadd,modelStart=0x83c33cf,lastModel=0xc420b0a;
constexpr uint64_t assetBase=0x500000000004eab9ull;
constexpr unsigned placementCount=63672;
struct Prop {
    unsigned first,count,material;
    Vec lo,hi;
    vector<unsigned> counts;
};
}
float halfFloat(uint16_t bits) {
    int e=(bits>>10)&31;
    if(e==31) return 0;
    return ldexp(float((bits&1023)+(e?1024:0)),(e?e:1)-25)*(bits&32768?-1:1);
}

vector<string> scriptNames(span<const uint8_t> bytes) {
    check(bytes.size()>=48,"Short script dictionary");
    uint32_t count;
    memcpy(&count,bytes.data(),4);
    size_t pos=48+8ull*count;
    check(pos<=bytes.size() && count<65536,"Bad script dictionary");
    vector<string> result(count);
    for(unsigned i=0;i<count;i++) if(bytes[48+8*i]) {
        auto end=find(bytes.begin()+pos,bytes.end(),0);
        check(end!=bytes.end(),"Bad script name");
        result[i].assign(reinterpret_cast<const char*>(bytes.data()+pos),end-bytes.begin()-pos);
        pos=end-bytes.begin()+1;
    }
    return result;
}
namespace {
void readRig(World& w,const Region& body,const Region& strings) {
    w.bloodhound.names=scriptNames(strings.data);
    auto& names=w.bloodhound.names;
    constexpr size_t name=0xecd97c0,n=105,base=name+23,parent=base+n*4,
                     rot=parent+n-1,offset=rot+(n-1)*8;
    check(body.view().substr(name-body.base).starts_with("c_zom_zod_zombie_body1") &&
          body.get<uint8_t>(name-384)==n,"Unrecognized zombie rig");
    for(unsigned i=0;i<n;i++) {
        Joint j{names.at(body.get<uint32_t>(base+i*4)),0,{0,0,0,1},{}};
        if(i) {
            j.parent=i-body.get<uint8_t>(parent+i-1);
            check(j.parent<i,"Invalid bone parent");
            for(unsigned k=0;k<4;k++)j.rotation[k]=halfFloat(body.get<uint16_t>(rot+(i-1)*8+k*2));
            j.offset=body.get<Vec>(offset+(i-1)*12);
            for(auto f:j.offset)check(isfinite(f) && abs(f)<1000,"Bad joint translation");
        }
        w.rig.push_back(j);
    }
}

// The first-person hand skeleton has zero local translations. Its XModel
// carries the actual rest positions separately in the absolute bind table.
void appendRig(ViewModel& model,const Region& r,size_t name,string_view label,unsigned n) {
    unsigned first=model.rig.size();
    unsigned extra=r.get<uint16_t>(name-382);
    check(r.view().substr(name-r.base).starts_with(label) && r.get<uint8_t>(name-384)+extra==n &&
          first+n<=295,"Unexpected skeleton");
    model.bind.resize(first+n);
    size_t ids=name+label.size()+1,parents=ids+n*4,rot=parents+n-1;
    size_t offset=rot+8*(n-1),bind=offset+12*(n-1)+5*n-4;
    for(unsigned i=0;i<n;i++) {
        Joint j{model.names.at(r.get<uint32_t>(ids+i*4)),0,{0,0,0,1},{}};
        if(i) {
            unsigned distance=r.get<uint8_t>(parents+i-1);
            check(distance && distance<=i,"Invalid first-person joint parent");
            // Extra client bones store the parent index directly.
            j.parent=first+(i+extra>=n?distance:i-distance);
            check(j.parent<first+i,"Invalid client bone parent");
            for(unsigned k=0;k<4;k++)j.rotation[k]=halfFloat(r.get<uint16_t>(rot+(i-1)*8+k*2));
            j.offset=r.get<Vec>(offset+(i-1)*12);
        } else if(first) j.name="tag_weapon_right";
        model.bind[first+i]=r.get<PoseJoint>(bind+32*i);
        model.rig.push_back(j);
    }
}

Prop decodeProp(World& w,const Region& r,size_t p,const Catalog& catalog,const Images& images,
                vector<Skin>* skin=nullptr) {
    auto name=r.view().substr(p-r.base,161);
    size_t length=name.find('\0');
    if(length==string_view::npos) return {};
    name=name.substr(0,length);
    size_t headerPos=p+length+1;
    auto field=[&](unsigned i){return r.get<uint32_t>(headerPos+i);};
    unsigned flags=field(0),n=field(4),count=field(12),size=field(24),positions=field(28),attrs=field(32);
    unsigned parts=r.get<uint8_t>(p-60);
    if(!n || n>65535 || !count || count%3 || count>600000 || !size || size>4*1024*1024 ||
       positions<count*2 || positions+12ull*n>attrs || attrs+16ull*n>size ||
       !parts || parts>128) return {};
    size_t section=headerPos+80;
    Bytes packed;
    if(flags==9 || flags==1) {
        packed=catalog.meshPayload(r.get<uint64_t>(p-48),size);
        if(packed.size()!=size) return {};
    } else if(flags==10 || flags==2) {
        if(section+size>r.base+r.data.size()) return {};
        auto a=r.data.data()+section-r.base;
        packed.assign(a,a+size);
        section+=size;
    } else return {};
    if(section+96*parts>r.base+r.data.size()) return {};
    Region payload{0,0};
    payload.data=std::move(packed);
    vector<uint32_t> indices;
    vector<unsigned> counts;
    unsigned base=w.vertices.size();
    // Mechanical stairs store the skinned surfaces first in the payload
    // and the static frame first in material order.
    bool mixed=name.starts_with("p7_fxanim_zm_zod_mechanical_stairs_");
    vector<pair<unsigned,unsigned>> ranges;
    for(unsigned i=0;i<parts;++i) {
        size_t q=section+i*96;
        unsigned verts=r.get<uint16_t>(q+4),num=3*r.get<uint16_t>(q+6);
        unsigned v=r.get<uint32_t>(q+8),first=r.get<uint32_t>(q+12);
        if((!mixed && first!=indices.size()) || first>count || num>count-first || v>=n || verts>n-v) return {};
        if(mixed)ranges.emplace_back(first,first+num);
        counts.push_back(num);
        for(unsigned j=0;j<num;j++) {
            unsigned x=payload.get<uint16_t>((first+j)*2);
            if(x>=verts) return {};
            indices.push_back(base+v+x);
        }
    }
    if(indices.size()!=count || w.vertices.size()+n>6500000) return {};
    if(mixed) {
        sort(ranges.begin(),ranges.end());
        unsigned cursor=0;
        for(auto [first,last]:ranges) {
            check(first==cursor,"Overlapping stair parts");cursor=last;
        }
    }
    if(skin) {
        static_assert(sizeof(Skin)==12);
        unsigned offset=field(40);
        unsigned weighted=field(8);
        check((weighted==n || (mixed && weighted<n)) && offset>=attrs+16*n &&
              offset+12ull*weighted<=size,"Bad bone stream");
        skin->resize(n,Skin{{255,0,0,0},{0,0,0,0}});
        for(unsigned i=0;i<weighted;++i) {
            auto& s=skin->at(i);
            s=payload.get<Skin>(offset+i*12);
            int sum=0;
            for(auto weight:s.weights) sum+=weight;
            check(sum==255,"Unsupported skin weights");
        }
    }
    Prop prop{unsigned(w.indices.size()),count,unsigned(w.materials.size()),
              {1e6f,1e6f,1e6f},{-1e6f,-1e6f,-1e6f},std::move(counts)};
    vector<WorldVertex> points(n);
    for(unsigned i=0;i<n;i++) {
        auto& v=points[i];
        v.position=payload.get<Vec>(positions+i*12);
        for(int axis=0;axis<3;axis++) {
            float x=v.position[axis];
            if(!isfinite(x) || abs(x)>15000) return {};
            prop.lo[axis]=min(prop.lo[axis],x);
            prop.hi[axis]=max(prop.hi[axis],x);
        }
        v.normal=payload.get<uint32_t>(attrs+i*16+8);
        v.u=halfFloat(payload.get<uint16_t>(attrs+i*16+4));
        v.v=halfFloat(payload.get<uint16_t>(attrs+i*16+6));
    }
    Material m;
    m.name=name.substr(0,name.rfind("_lod"));
    // The rain shell sits on top of the truck bed. With no colour
    // binding it must not write opaque depth or cast another shadow.
    m.overlay=m.name.find("_rain_decal")!=string::npos;
    // A model can use a single atlas across multiple mesh parts. Keep
    // explicit part bindings ahead of these model-level fallbacks.
    for(auto prefix:{"i_mtl_","i_mlt_","i_"}) {
        auto it=images.find(prefix+m.name+"_c");
        if(it!=images.end()) {
            m.image=it->second;m.match=parts==1?Match::name:Match::variant;break;
        }
    }
    if(m.image<0) {
        string base;
        if(m.name.starts_with("p7_gate_metal_scissor_01_"))base="p7_gate_metal_scissor_01_tile01";
        if(m.name=="p7_basket_wood_round_tall_01")base=m.name+"_wood_01";
        if(m.name=="p7_sweep_broom_rustic")base="p7_sweep";
        if(!base.empty()) {
            auto it=images.find("i_mtl_"+base+"_c");
            if(it!=images.end()){m.image=it->second;m.match=Match::variant;}
        }
    }
    w.materials.push_back(std::move(m));
    w.vertices.insert(w.vertices.end(),points.begin(),points.end());
    w.indices.insert(w.indices.end(),indices.begin(),indices.end());
    return prop;
}

// High detail actor LODs in the supported zm_zod revision. Image order is
// inferred from the material names and the body parts covered by each draw.
void actors(World& w,const Region& r,const Region& body,const Region& pistol,
            const Catalog& packages,unsigned count) {
    Images images;
    for(unsigned i=0;i<count;i++) {
        auto [it,added]=images.emplace(packages.imageName(i),i);
        if(!added && packages.imagePixels(i)>packages.imagePixels(it->second)) it->second=i;
    }
    auto read=[&](Model& m,const Region& data,size_t at,string_view prefix,
                  initializer_list<string> maps) {
        check(data.view().substr(at-data.base).starts_with(prefix),"Actor LOD mismatch");
        World tmp;
        auto prop=decodeProp(tmp,data,at,packages,images,&m.skin);
        check(prop.counts.size()==maps.size() && prop.count,"Invalid actor parts");
        m.counts=std::move(prop.counts);
        m.vertices=std::move(tmp.vertices);
        m.indices=std::move(tmp.indices);
        for(auto& name:maps) {
            if(name=="eyes") {m.images.push_back(-1);continue;}
            // The speed loader has only specular, gloss, normal and occlusion maps.
            string key=(name.starts_with("i_") || name.starts_with("viewarm_"))?name:"i_c_zom_zod_zombie_"+name;
            key+=name.ends_with("_loader")?"_s":"_c";
            if(!images.contains(key)) throw runtime_error("Missing actor image "+key);
            m.images.push_back(images.at(key));
        }
    };
    read(w.bodies[0],body,0xecdb1a4,"c_zom_zod_zombie_body1_lod",
         {"arms","tanktop","pants","flesh","shoes"});
    read(w.bodies[1],r,0xc86e2dd,"c_zom_zod_zombie_body2_lod",
         {"arms","pants_skin1","flesh","shoes","shirt","i_c_t7_zom_zod_zombie_vest"});
    read(w.heads[0],r,0xc8757d8,"c_zom_zod_zombie_head1_lod",
         {"head_1","head_1","head_1","eyes"});
    read(w.heads[1],r,0xc884b3f,"c_zom_zod_zombie_head2_lod",
         {"head_2","eyes","head_2","head_2"});
    read(w.revolver,pistol,0x7cab4cd,"wpn_t7_zmb_zod_revolver38_view",
         {"i_wpn_t7_zmb_zod_revolver38","i_wpn_t7_zmb_zod_revolver38_loader"});
    w.metal=images.at("i_wpn_t7_zmb_zod_revolver38_s");
}

void placeProps(World& w,const Region& dir,const Region& models,const Region& embedded,const Region& placements,
                const Catalog& packages,unsigned imageCount,vector<uint64_t>& aliases) {
    vector<size_t> headers;
    auto bytes=models.view();
    auto marker=[&](size_t at){return uint8_t(bytes[at])==0xff || bytes[at]==0x50;};
    for(size_t p=0;p<=lastModel-modelStart;p++) {
        if(!marker(p+7) || bytes[p+12] || bytes[p+13] || bytes[p+14] || bytes[p+15] ||
           !bytes[p+9] || uint8_t(bytes[p+9])>uint8_t(bytes[p+8]) || uint8_t(bytes[p+8])==255 ||
           bytes[p+391] || !marker(p+23) || !marker(p+55) || !marker(p+63) || !marker(p+143)) continue;
        auto lods=models.get<uint32_t>(modelStart+p+64);
        if(lods && lods<=8) headers.push_back(modelStart+p);
    }
    vector<unsigned> slots;
    auto type=[&](unsigned i){return dir.get<uint32_t>(directoryStart+i*16);};
    for(unsigned i=0x3e37;i<=0x5763;i++) if(type(i)==4) slots.push_back(i);
    check(headers.size()==2403 && slots.size()==headers.size(),"Unsupported static model headers");
    map<uint64_t,uint64_t> modelsToLod;
    map<uint64_t,size_t> lodRecords;
    for(unsigned i=0;i<headers.size();i++) {
        size_t p=headers[i];
        auto lods=models.get<uint32_t>(p+64);
        modelsToLod[assetBase+slots[i]*16]=models.get<uint64_t>(p+136+8*(lods>1?lods-2:0));
        if(!i || type(slots[i]-1)!=5) continue;
        for(size_t q=p-1;q>=headers[i-1]+120;q--) {
            if(models.get<uint8_t>(q-1)!=255 || models.get<uint64_t>(q-16)!=UINT64_MAX ||
               models.get<uint64_t>(q-8)!=UINT64_MAX || models.get<uint64_t>(q-120)!=UINT64_MAX ||
               !models.get<uint8_t>(q-60)) continue;
            size_t e=q;
            while(e<p && e-q<=160 && models.get<uint8_t>(e)>=32 && models.get<uint8_t>(e)<=126) ++e;
            if(e-q<5 || e+1>=p || models.get<uint8_t>(e)!=0) continue;
            unsigned flag=models.get<uint8_t>(e+1);
            if(flag!=1 && flag!=2 && flag!=9 && flag!=10) continue;
            lodRecords[assetBase+(slots[i]-1)*16]=q;
            break;
        }
    }
    Images images;
    for(unsigned i=0;i<imageCount;++i) {
        auto [it,fresh]=images.emplace(packages.imageName(i),i);
        if(!fresh && packages.imagePixels(it->second)<65536 &&
            packages.imagePixels(i)>packages.imagePixels(it->second)) it->second=i;
    }
    World gate;
    auto scissor=decodeProp(gate,models,0xbb11794,packages,images,&w.gate.skin);
    check(scissor.counts.size()==3,"Unrecognized gate mesh");
    w.gate.vertices=std::move(gate.vertices);
    w.gate.indices=std::move(gate.indices);
    w.gate.counts=std::move(scissor.counts);
    auto tile=images.at("i_mtl_p7_gate_metal_scissor_01_tile01_c");
    w.gate.images={int(tile),int(tile),int(tile)};
    map<size_t,Prop> cache;
    map<uint64_t,unsigned> materialIds;
    auto bindMaterials=[&](const Region& src,size_t begin,size_t end,unsigned first,unsigned limit) {
        vector<unsigned> ids;
        for(unsigned n=first;n<limit;n++) if(type(n)==6)ids.push_back(n);
        if(ids.empty())return;
        end-=src.base;
        vector<size_t> names;
        auto segment=src.view().substr(0,end);
        for(size_t q=begin-src.base;(q=segment.find("mc/",q))!=string_view::npos;q+=3){
            size_t j=q+3;
            while(j<end && j-q<=153 && segment[j]>=32 && segment[j]<=126) ++j;
            // Shader techniques also carry the mc/ prefix. Their hash
            // suffix and per-pass variants are not material entries.
            if(j-q>=6 && j<end && !segment[j] && segment.substr(q,j-q).find('#')==string_view::npos)
                names.push_back(q);
        }
        if(names.size()!=ids.size())return;
        for(size_t j=0;j<ids.size();j++) {
            size_t q=names[j],stop=segment.find('\0',q)+1;
            Material m;
            m.name=segment.substr(q+3,stop-q-4);
            uint64_t alias=0;
            m.image=inlineColor(src,stop,j+1<names.size()?names[j+1]:end,
                                uint8_t(segment[q-48]),images,alias,m);
            if(m.image>=0) m.match=Match::slot;
            else namedImage(m,images);
            if(m.image<0 || m.name.find("signage")!=string::npos) colorConstants(m,src,stop);
            if(&src==&embedded)m.overlay=m.name.find("decal")!=string::npos || m.name.ends_with("_blend");
            materialIds[assetBase+16*ids[j]]=w.materials.size();
            aliases.push_back(alias);
            w.materials.push_back(std::move(m));
        }
    };
    for(size_t i=1;i<headers.size();++i)
        bindMaterials(models,headers[i-1]+392,headers[i],slots[i-1]+1,slots[i]);
    // Five additional models are serialized with the world materials.
    // Their single surface library follows the rig inline. In particular
    // *3 contains the facade immediately behind the alley transformer.
    constexpr size_t extra[]={0x105e103d,0x105e5368,0x105e9228,0x10610a97,0x10612dd1};
    constexpr unsigned extraSlots[]={0x6202,0x6208,0x620d,0x6220,0x6221};
    map<uint64_t,size_t> inlineHeaders;
    for(unsigned i=0;i<size(extra);i++) {
        auto p=extra[i];
        check(type(extraSlots[i])==4 && embedded.get<uint32_t>(p+64)==1 &&
              embedded.view().substr(p+392-embedded.base,2)=="*"+to_string(i),"Unknown embedded model");
        bindMaterials(embedded,i?extra[i-1]+392:0x105dffc0,p,i?extraSlots[i-1]+1:0x6200,extraSlots[i]);
        auto ref=assetBase+16*extraSlots[i];
        inlineHeaders[ref]=p;
        modelsToLod[ref]=ref;
        lodRecords[ref]=p+552;
    }
    // Only propagate a direct name match to the same shared slot when
    // all direct candidates agree. A variant guess must never propagate.
    map<uint64_t,int> shared;
    for(size_t i=0;i<aliases.size();i++) {
        auto& m=w.materials[i];
        if(!aliases[i] || m.match!=Match::name) continue;
        auto [it,added]=shared.emplace(aliases[i],m.image);
        if(!added && it->second!=m.image) it->second=-1;
    }
    for(size_t i=0;i<aliases.size();i++) {
        auto& m=w.materials[i];
        auto found=shared.find(aliases[i]);
        if(m.image<0 && found!=shared.end() && found->second>=0) {
            m.image=found->second;
            m.match=Match::variant;
        }
    }
    // The dirty brick technique lists a stain before the brick color.
    // The water and moss techniques also have separate detail samplers.
    for(auto& m:w.materials) {
        if(m.name=="t7_brick_worn_heavy_grout_dirty_wet") {
            m.image=images.at("i_t7_brick_worn_red_heavy_grout_c");
            m.match=Match::slot;
        } else if(m.name=="t7_water_muddy") {
            m.image=images.at("i_t7_water_base_c");
            m.detail=images.at("i_t7_water_sector_n");
            m.match=Match::slot;
        } else if(m.name.starts_with("mtl_p7_barrier_block_concrete_long_worn_") &&
                  m.name.ends_with("_moss") && m.mask>=0) {
            m.detail=images.at("i_t7_micro_coir_01_c");
        }
    }
    // These ritual layers use material names instead of the texture
    // names. In particular the generic dirt slot is not the stone base.
    for(auto& m:w.materials) {
        if(!m.name.starts_with("mtl_p7_zm_zod_table_ritual_"))continue;
        auto suffix=m.name.substr(string_view("mtl_p7_zm_zod_table_ritual_").size());
        string layer;
        if(suffix=="stone_dirty")layer="stone_02";
        else if(suffix=="canopic_jar_pottery_bld")layer="canopic_jar_02";
        else if(suffix=="canopic_jar_lid_metal_bld")layer="canopic_metal_02";
        else if(suffix=="tablet_bld")layer="tablet_rock_01";
        else if(suffix=="blood_dirty" || suffix=="cloth_blood" || suffix=="cloth_decal")m.overlay=true;
        if(layer.empty())continue;
        auto color=images.find("i_mtl_p7_zm_zod_table_ritual_"+layer+"_c");
        if(color!=images.end()) {
            m.image=color->second;m.match=Match::variant;m.tint={1,1,1};
        }
    }
    // Resolve the matching emissive stream after following shared color
    // references. A shared color alone does not imply a glowing surface.
    for(auto& m:w.materials) {
        if(m.image<0 || m.name.ends_with("_off") || m.name.find("broken")!=string::npos)continue;
        auto has=[&](string_view part){return m.name.find(part)!=string::npos;};
        if(!(has("signage") || has("light_") || has("emissive") || has("candle_set_on") ||
             has("marquee_on") || has("bus_sign") || (has("building_") && has("window"))))continue;
        auto name=packages.imageName(m.image);
        if(!name.ends_with("_c"))continue;
        auto base=name.substr(0,name.size()-2);
        if(!has("signage_neon") && !(base.find("light_")!=string::npos ||
            base.find("sign")!=string::npos || base.find("window")!=string::npos ||
            base.find("marquee")!=string::npos || base.find("candle")!=string::npos))continue;
        auto it=images.find(base+"_e");
        if(it!=images.end())m.emission=it->second;
    }
    // Material masks encode a blend, never an RGB albedo. A shared mask
    // may be referenced by a wet or damaged variant with the same base.
    for(auto& m:w.materials) {
        if(m.image>=0 || m.overlay || m.hidden)continue;
        string key="i_"+m.name;
        for(int i=0;i<5;i++) {
            if(m.mask<0)for(auto suffix:{"_m","_base_m"}) {
                auto it=images.find(key+suffix);
                if(it!=images.end()){m.mask=it->second;break;}
            }
            if(m.occlusion<0) {
                auto it=images.find(key+"_o");
                if(it!=images.end())m.occlusion=it->second;
            }
            auto p=key.rfind('_');
            if(p==string::npos || p<18)break;
            key.resize(p);
        }
    }
    map<uint64_t,vector<unsigned>> parts;
    w.transforms.push_back({{0,0,0},{1,0,0},{0,1,0},{0,0,1}});
    for(unsigned i=0;i<placementCount;i++) {
        size_t p=finish+152*i;
        auto vec=[&](size_t j){return placements.get<Vec>(p+j);};
        Vec lo=vec(64),hi=vec(76);
        float d=0;
        for(int j=0;j<3;j++) {
            check(isfinite(lo[j]) && isfinite(hi[j]) && lo[j]<=hi[j],"Invalid instance bounds");
            float a=w.spawns[0][j];
            float diff=clamp(a,lo[j],hi[j])-a;
            d+=diff*diff;
        }
        if(d>12000*12000) continue;
        w.nearby++;
        auto tag=placements.get<uint32_t>(p+108);
        if(tag==5029)continue; // The Canals crate is drawn from its live XAnim.
        if(tag>=5023 && tag<=5025) {
            auto& dest=tag==5023?w.craneBase:tag==5024?w.crateStart:w.crateEnd;
            dest={vec(0),atan2(vec(12)[1],vec(12)[0])};
            continue;
        }
        auto ref=modelsToLod.find(placements.get<uint64_t>(p+88));
        if(ref==modelsToLod.end()) continue;
        auto record=lodRecords.find(ref->second);
        if(record==lodRecords.end()) continue;
        auto [it,fresh]=cache.try_emplace(record->second);
        auto local=inlineHeaders.find(ref->first);
        if(fresh) it->second=decodeProp(w,local==inlineHeaders.end()?models:embedded,record->second,packages,images);
        auto& g=it->second;
        if(!g.count) continue;
        Transform t{vec(0),vec(12),vec(24),vec(36)};
        float scale=placements.get<float>(p+48);
        bool valid=isfinite(scale) && scale>0 && scale<100;
        for(auto v:{&t.x,&t.y,&t.z}) for(auto& f:*v) {
            valid&=isfinite(f) && abs(f)<=1.001f;
            f*=scale;
        }
        // Reject distant or implausibly large geometry even if a slot exists.
        for(int j=0;j<3;j++) {
            float a=t.origin[j],b=a;
            for(int k=0;k<3;k++) {
                float axis=k==0?t.x[j]:(k==1?t.y[j]:t.z[j]);
                a+=min(g.lo[k]*axis,g.hi[k]*axis);
                b+=max(g.lo[k]*axis,g.hi[k]*axis);
            }
            float tolerance=5+.2f*(hi[j]-lo[j]);
            // The conservative placement box can also enclose detachable
            // parts. A body LOD may occupy less space along one axis.
            float extent=hi[j]-lo[j],margin=2.f+.03f*extent;
            bool contained=a>=lo[j]-margin && b<=hi[j]+margin && b-a>=.60f*extent;
            bool close=abs(a-lo[j])<=tolerance && abs(b-hi[j])<=tolerance;
            valid&=isfinite(a) && isfinite(b) && (close || contained);
        }
        if(!valid) continue;
        auto [group,create]=parts.try_emplace(ref->first);
        if(create) {
            size_t j=lower_bound(slots.begin(),slots.end(),(ref->first-assetBase)/16)-slots.begin();
            vector<uint64_t> keys;
            if(local!=inlineHeaders.end())
                keys=bindings(embedded,local->second,local->second+0x4000,g.counts.size());
            else if(j+1<headers.size())keys=bindings(models,headers[j],headers[j+1],g.counts.size());
            for(auto key:keys) {
                auto id=materialIds.find(key);
                group->second.push_back(id==materialIds.end()?g.material:id->second);
            }
        }
        auto& list=group->second;
        if(w.materials[g.material].name.starts_with("p7_zm_zod_crate_breakable_03_") &&
           hypot(t.origin[0]-w.cratePos[0],t.origin[1]-w.cratePos[1])<1 && abs(t.origin[2]-w.cratePos[2])<1)
            w.keyCrate.insert(unsigned(w.transforms.size()));
        if(list.empty()) w.surfaces.push_back({lo,hi,g.first,g.count,g.material,unsigned(w.transforms.size())});
        else {
            unsigned start=g.first;
            for(size_t n=0;n<list.size();n++){
                unsigned id=list[n];
                const auto& part=w.materials[id];
                if(part.image<0 && part.mask<0 && part.occlusion<0 && w.materials[g.material].image>=0)
                    id=g.material;
                w.surfaces.push_back({lo,hi,start,g.counts[n],id,unsigned(w.transforms.size()),g.material});
                start+=g.counts[n];
            }
        }
        w.transforms.push_back(t);
        ++w.placed;
    }
    // Two client-side pedestals have no static model instance. Share the
    // original mesh and materials with the baked magician pedestal. The
    // cloth and smaller props already have their own placements.
    vector<Surface> pedestal;
    for(auto& s:w.surfaces)if(s.object!=~0u && w.materials[s.object].name=="p7_zm_zod_table_ritual" &&
                              w.transforms[s.transform].origin==w.ritualTable.pos)pedestal.push_back(s);
    check(!pedestal.empty(),"Missing ritual pedestal mesh");
    for(auto& table:w.scriptTables) {
        float c=cos(table.yaw),s=sin(table.yaw);
        unsigned id=w.transforms.size();
        w.transforms.push_back({table.pos,{c,s,0},{-s,c,0},{0,0,1}});
        for(auto part:pedestal) {
            part.transform=id;
            part.lo={1e6f,1e6f,1e6f};part.hi={-1e6f,-1e6f,-1e6f};
            for(unsigned i=part.first;i<part.first+part.count;i++) {
                auto [x,y,z]=w.vertices.at(w.indices.at(i)).position;
                Vec p{x*c-y*s,x*s+y*c,z};
                for(int j=0;j<3;j++) {
                    part.lo[j]=min(part.lo[j],table.pos[j]+p[j]);
                    part.hi[j]=max(part.hi[j],table.pos[j]+p[j]);
                }
            }
            w.surfaces.push_back(part);
        }
    }
}

// This script-spawned model lives outside the static placement table.
// Use the ordinary scene and collision paths with its entity transform.
void placeRevive(World& w,const Region& r,const Catalog& catalog,unsigned imageCount) {
    Images images;
    for(unsigned i=0;i<imageCount;++i) {
        auto& name=catalog.imageName(i);
        if(!name.starts_with("i_mtl_p7_zm_vending_revive"))continue;
        auto [it,fresh]=images.emplace(name,i);
        if(!fresh && catalog.imagePixels(it->second)<65536 &&
           catalog.imagePixels(it->second)<catalog.imagePixels(i))it->second=i;
    }
    auto model=decodeProp(w,r,0x4d820b1,catalog,images);
    check(model.counts.size()==3 && w.materials[model.material].name=="p7_zm_vending_revive",
          "Unsupported Quick Revive mesh");
    float c=cos(w.reviveYaw),s=sin(w.reviveYaw);
    Transform t{w.revive,{c,s,0},{-s,c,0},{0,0,1}};
    unsigned first=model.first,part=0;
    for(auto suffix:{"","_sign","_top_cover"}) {
        Material m;
        m.name="mtl_p7_zm_vending_revive"+string(suffix);
        m.image=images.at("i_"+m.name+"_c");
        if(auto it=images.find("i_"+m.name+"_o");it!=images.end())m.occlusion=it->second;
        m.match=Match::name;
        unsigned count=model.counts.at(part++);
        Vec lo{1e6f,1e6f,1e6f},hi{-1e6f,-1e6f,-1e6f};
        for(unsigned j=first;j<first+count;++j) {
            auto v=w.vertices.at(w.indices.at(j)).position;
            for(unsigned k=0;k<3;k++) {
                float x=t.origin[k]+t.x[k]*v[0]+t.y[k]*v[1]+t.z[k]*v[2];
                lo[k]=min(lo[k],x);hi[k]=max(hi[k],x);
            }
        }
        w.surfaces.push_back({lo,hi,first,count,unsigned(w.materials.size()),unsigned(w.transforms.size()),model.material});
        w.materials.push_back(std::move(m));
        first+=count;
    }
    w.transforms.push_back(t);
}
void beastModels(World& w,const Region& arms,const Region& orb,const Region& gargoyle,const Region& boxes,
                 const Region& pen,const Region& ritual,const Region& circle,
                 const Catalog& catalog,unsigned imageCount) {
    Images images;
    for(unsigned i=0;i<imageCount;++i) {
        const auto& name=catalog.imageName(i);
        if(!name.starts_with("i_wpn_t7_zmb_zod_tentacle_") && !name.starts_with("i_mtl_p7_zm_zod_") &&
           !name.starts_with("i_t7_") && !name.starts_with("i_mtl_p7_cai_abdeen_fence") &&
           !name.starts_with("i_mtl_p7_crate_") && !name.starts_with("i_mtl_p7_pallet_") &&
           !name.starts_with("i_mtl_p7_wall_mobile_") && !name.starts_with("i_mlt_p7_zm_zod_"))continue;
        auto [it,fresh]=images.emplace(name,i);
        if(!fresh && catalog.imagePixels(it->second)<65536 && catalog.imagePixels(it->second)<catalog.imagePixels(i))
            it->second=i;
    }
    auto mesh=[&](Model& m,const Region& src,size_t p,string_view name,bool skin) {
        check(src.view().substr(p-src.base).starts_with(name),"Unexpected Beast mesh");
        World temp;
        auto data=decodeProp(temp,src,p,catalog,{},skin?&m.skin:nullptr);
        check(!data.counts.empty(),"Empty Beast mesh");
        m.vertices=std::move(temp.vertices);m.indices=std::move(temp.indices);m.counts=std::move(data.counts);
    };
    for(int i=0;i<2;i++) {
        string label="wpn_t7_zmb_zod_beast_arms_view";
        if(i)label+="_dw";
        auto& rig=w.beastRig[i];
        rig.names=w.bloodhound.names;
        appendRig(rig,arms,i?0x55bcc5d:0x5416982,label,i?75:107);
        auto& m=w.tentacles[i];
        mesh(m,arms,i?0x55bdf08:0x54183ea,label,true);
        check(m.counts.size()==4,"Beast arm part count changed");
        int ambient=images.at("i_wpn_t7_zmb_zod_tentacle_ambient_c");
        int tip=images.at(i?"i_wpn_t7_zmb_zod_tentacle_electric_c":"i_wpn_t7_zmb_zod_tentacle_claw_c");
        m.images={tip,ambient,tip,tip};
    }
    check(w.craneBase.pos!=Vec{} && w.crateStart.pos!=Vec{} && w.crateEnd.pos!=Vec{},"Missing crane placement");
    w.craneRig.names=w.cargoRig.names=w.bloodhound.names;
    appendRig(w.craneRig,boxes,0x83c3557,"p7_fxanim_zm_zod_crane_crate_mod",31);
    appendRig(w.cargoRig,boxes,0x83fed46,"p7_fxanim_zm_zod_crate_breakable_03_mod",273);
    mesh(w.crane,boxes,0x83c3d59,"p7_fxanim_zm_zod_crane_crate_lod0",true);
    mesh(w.cargo,boxes,0x8402feb,"p7_zm_zod_crate_breakable_03_lod0",true);
    mesh(w.pen,pen,0x6c56f5c,"p7_zm_zod_fountain_pen_lod0",false);
    mesh(w.badge,pen,0x6c42a77,"p7_zm_zod_detective_badge_lod0",false);
    check(w.badge.counts.size()==2,"Unknown detective badge");
    w.badge.images={int(images.at("i_mlt_p7_zm_zod_detective_badge_n")),
                    int(images.at("i_t7_micro_cloth_leather_01_c"))};
    check(w.pen.counts.size()==6 && w.crane.counts.size()==10 && w.cargo.counts.size()==11,"Unknown Junction mesh");
    for(int i=0;i<6;i++)w.pen.images.push_back(images.at(i<3?"i_mtl_p7_zm_zod_fountain_pen_whole_c":
                                                        "i_mtl_p7_zm_zod_fountain_pen_case_whole_c"));
    auto surface=[&](Model& model,Material& m,string image,size_t constants=0) {
        if(constants)colorConstants(m,boxes,constants-boxes.base);
        check(images.contains(image),"Missing crane texture");
        int id=images.at(image);
        if(image.ends_with("_m"))m.mask=id;
        else m.image=id;
        model.images.push_back(id);
    };
    // Surface order comes from the full-detail bindings in the two XModels.
    constexpr const char* armImages[]={
        "i_t7_micro_metal_painted_rough_01_c","i_t7_micro_metal_painted_rough_01_c",
        "i_mtl_p7_zm_zod_crane_gear_01_m","i_t7_rope_nylon_02_c","i_t7_rope_nylon_02_c",
        "i_mtl_p7_zm_zod_crane_claw_01_m","i_mtl_p7_wall_mobile_dep_decal_details_01_c",
        "i_mtl_p7_zm_zod_crane_gear_02_m","i_t7_decal_line_horizontal_black_c","i_t7_micro_dusty_01_c"};
    constexpr size_t armColors[]={0x839f265,0x83a05ca,0x83a1331,0,0,0x83a336d,0,0x83bc092,0,0};
    for(unsigned i=0;i<w.craneMaterials.size();i++)
        surface(w.crane,w.craneMaterials[i],armImages[i],armColors[i]);
    constexpr const char* boxImages[]={
        "i_mtl_p7_zm_zod_crate_keeper_01_stickers_c","i_mtl_p7_zm_zod_beast_door_set_text_02a_c",
        "i_mtl_p7_zm_zod_crate_keeper_01_text_burn_c","i_mtl_p7_zm_zod_beast_door_set_chains_c",
        "i_mtl_p7_crate_wood_02_nail_c","i_t7_rope_nylon_02_c","i_t7_rope_nylon_02_c",
        "i_mtl_p7_zm_zod_beast_door_set_lock_m","i_t7_micro_wood_rough_03_c",
        "i_t7_micro_wood_rough_03_c","i_mtl_p7_pallet_wood_splinters_c"};
    for(unsigned i=0;i<w.cargoMaterials.size();i++)
        surface(w.cargo,w.cargoMaterials[i],boxImages[i],i==7?0x83fb2a0:i==8 || i==9?0x83fc343:0);
    // This technique stores the rust tint after the white multiplier.
    auto rust=boxes.get<Vec>(0x83fb2a0+296);
    for(int k=0;k<3;k++)w.cargoMaterials[7].secondary[k]=sqrt(rust[k]);
    w.stairRig.names=w.grillRig.names=w.bloodhound.names;
    appendRig(w.stairRig,boxes,0x8366219,"p7_fxanim_zm_zod_mechanical_stairs_mod",73);
    appendRig(w.grillRig,boxes,0x8393b4c,"p7_fxanim_zm_zod_gate_scissor_short_mod",104);
    mesh(w.staircase,boxes,0x836744d,"p7_fxanim_zm_zod_mechanical_stairs_lod0",true);
    mesh(w.stairClip,boxes,0x838235b,"p7_fxanim_zm_zod_mechanical_stairs_col",true);
    mesh(w.grill,boxes,0x8395503,"p7_fxanim_zm_zod_gate_scissor_short_lod",true);
    check(w.staircase.counts.size()==12 && w.grill.counts.size()==3,"Unknown stair assembly");
    w.grill.images=w.gate.images;
    // LOD material aliases at 0x837bd77 refer to the frame, masonry,
    // moving sections and handrail in this order.
    constexpr const char* stairImages[]={
        "i_t7_micro_dusty_01_c","i_mtl_p7_zm_zod_crane_scrollwork_01_oxidized_c",
        "i_mtl_p7_cai_abdeen_fence_post_m","i_t7_metal_copper_oxidized_02_c",
        "i_t7_plaster_smooth_dirty_01_c","i_t7_concrete_bunker_layered_02_c",
        "i_t7_concrete_worn_painted_gray_c","i_t7_metal_rust_01_c",
        "i_mtl_p7_zm_zod_mechanical_stairs_gears_o","i_mtl_p7_zm_zod_mechanical_stairs_sheild_o",
        "i_mtl_p7_zm_zod_mechanical_stairs_parts_o","i_mtl_p7_zm_zod_handrail_canals_m"};
    constexpr size_t stairColors[]={0x834f21e,0x834ff7e,0x8350f40,0x8351fcf,0x8352b9b,0x8353976,
                                    0x8354753,0x8355523,0x835630e,0x8357627,0x8358936,0x8359a55};
    for(unsigned i=0;i<w.stairMaterials.size();i++) {
        auto& mat=w.stairMaterials[i];
        colorConstants(mat,boxes,stairColors[i]-boxes.base);
        int id=images.at(stairImages[i]);
        if(i==2 || i==11)mat.mask=id;
        else if(i>=8 && i<=10)mat.occlusion=id;
        else mat.image=id;
        w.staircase.images.push_back(id);
    }
    w.boxRig.names=w.bloodhound.names;
    appendRig(w.boxRig,boxes,0x8445866,"p7_zm_zod_power_box_yellow",3);
    mesh(w.powerBox,boxes,0x844599a,"p7_zm_zod_power_box_lod0",true);
    check(w.powerBox.counts.size()==w.boxMaterials.size(),"Unexpected transformer surfaces");
    // Material constants immediately follow each name in the zone.
    constexpr size_t constants[]={0x8439f75,0x843b0b0,0x843c14c,0x843cf7c,0x843ddac,0x843eaaa,
                                  0x843f7a7,0x84401b4,0x8440d2f,0x8441a3d,0x8442740};
    for(unsigned i=0;i<w.boxMaterials.size();i++) {
        auto& mat=w.boxMaterials[i];
        auto slot=i==6?"glass_c":i==10?"word_c":i==0 || i==7 || i==8?"decal_c":"m";
        mat.image=images.at(string("i_mtl_p7_zm_zod_power_box_set_")+slot);
        w.powerBox.images.push_back(mat.image);
        size_t p=constants[i];
        if(i==1 || i==4 || i==5 || i==8)p+=32;
        mat.tint=boxes.get<Vec>(p+232);
        mat.secondary=boxes.get<Vec>(constants[i]+280);
        for(auto color:{&mat.tint,&mat.secondary})for(float& v:*color) {
            check(isfinite(v) && v>=0 && v<=1,"Invalid transformer color");
            v=sqrt(v);
        }
    }
    w.keyRig.names=w.bloodhound.names;
    // The pedestal already participates in static rendering and collision.
    mesh(w.circle,circle,0x20510d,"p7_zm_zod_magic_circle_192_lod0",false);
    check(w.ritualCircle.pos!=Vec{} && w.circle.counts.size()==1,"Missing ritual circle");
    w.circle.images.push_back(images.at("i_mlt_p7_zm_zod_magic_circle_ritual_c"));
    w.wormGlow=images.at("i_mtl_p7_zm_zod_gateworm_e");
    w.ritualRig.names=w.bloodhound.names;
    appendRig(w.ritualRig,ritual,0x6c89c49,"p7_fxanim_zm_zod_redemption_key_ritual_mod",45);
    mesh(w.ritualKey,ritual,0x6c8a7b9,"p7_fxanim_zm_zod_redemption_key_ritual_lod0",true);
    mesh(w.relic,pen,0x6c58fe1,"p7_zm_zod_gateworm_lod0",true);
    check(w.ritualKey.counts.size()==20 && w.relic.counts.size()==2,"Unexpected ritual surfaces");
    w.relic.images.push_back(images.at("i_mtl_p7_zm_zod_gateworm_c"));
    w.relic.images.push_back(images.at("i_mtl_p7_zm_zod_gateworm_c"));
    appendRig(w.keyRig,orb,0xc602a6e,"p7_fxanim_zm_zod_summoning_key_mod",41);
    mesh(w.summoningKey,orb,0xc6034de,"p7_fxanim_zm_zod_summoning_key_lod",true);
    mesh(w.gargoyle,gargoyle,0xc79bc9f,"p7_zm_zod_beast_gargoyle_lod0",false);
    check(w.gargoyle.counts.size()==2 && w.hooks.size()==17,"Missing grapple targets");
    w.gargoyle.images={int(images.at("i_mlt_p7_zm_zod_beast_gargoyle_c")),
                       int(images.at("i_mlt_p7_zm_zod_beast_gargoyle_glow_e"))};
    check(w.keyCrate.size()==2 && w.summoningKey.counts.size()==20 && w.basins.size()==15,
          "Unsupported quest assets");
    for(int i=0;i<20;i++) {
        string suffix=i==0?"blade_c":i<4?"disk_m":i==4?"shell_outer_m":i==5?"shell_inner_m":
                      i==6?"shell_outer_decal_c":i==7?"disk_decal_c":"01_disk_0"+to_string((i-8)%6+1)+"_m";
        w.summoningKey.images.push_back(images.at("i_mtl_p7_zm_zod_summoning_key_"+suffix));
        w.ritualKey.images.push_back(w.summoningKey.images.back());
    }
}

void powerModels(World& w,const Region& r,const Catalog& catalog,unsigned imageCount) {
    Images images;
    for(unsigned i=0;i<imageCount;++i) {
        const auto& name=catalog.imageName(i);
        if(!name.starts_with("i_mtl_p7_zm_power_up_") || !name.ends_with("_o"))continue;
        auto [it,fresh]=images.emplace(name,i);
        if(!fresh && catalog.imagePixels(it->second)<65536 &&
           catalog.imagePixels(it->second)<catalog.imagePixels(i))it->second=i;
    }
    for(size_t p:{0x4f5c916,0x4f6c0e3,0x4f700ed,0x4f770c7}) {
        World temp;
        auto mesh=decodeProp(temp,r,p,catalog,images);
        check(mesh.counts.size()==1,"Unsupported power-up mesh");
        auto name=temp.materials.at(mesh.material).name;
        check(name.starts_with("p7_zm_power_up_") && !w.powerModels.contains(name),"Bad power-up model reference");
        auto& model=w.powerModels[name];
        model.vertices=std::move(temp.vertices);
        model.indices=std::move(temp.indices);
        model.counts=std::move(mesh.counts);
        model.images.push_back(images.at("i_mtl_"+name+"_o"));
        // Center the spin on the model bounds, including off-center pivots.
        for(auto& v:model.vertices)for(int i=0;i<3;i++)
            v.position[i]-=.5f*(mesh.lo[i]+mesh.hi[i]);
    }
}
}

void loadWallBuy(World& w,int fd,Catalog& packages,unsigned imageCount) {
    Region core(0x19a44000,0x19a46000),hands(0x209e3000,0x209e6000);
    Region strings(0,0x23c7d),tracks(0x19b02500,0x19b1192a);
    size_t pos=0;
    streamCore(fd,[&](span<const uint8_t> part){
        for(auto r:{&core,&hands,&strings,&tracks})r->read(pos,part);
        pos+=part.size();
    });
    w.rk5.names=scriptNames(strings.data);
    w.rk5.tracks=std::move(tracks.data);
    appendRig(w.rk5,hands,0x209e39d9,"c_zom_zod_detective_viewhands",110);
    check(w.bloodhound.rig.size()==126,"Missing Bloodhound rig");
    copy_n(w.rk5.rig.begin(),110,w.bloodhound.rig.begin());
    copy_n(w.rk5.bind.begin(),110,w.bloodhound.bind.begin());
    appendRig(w.rk5,core,0x19a44d6a,"wpn_t7_pistol_triton_view",15);
    constexpr size_t at=0x19a45185;
    check(core.view().substr(at-core.base).starts_with("wpn_t7_pistol_triton_view"),"Missing burst pistol");
    World tmp;
    auto& m=w.burst;
    auto prop=decodeProp(tmp,core,at,packages,{},&m.skin);
    check(prop.counts.size()==13,"Unsupported burst pistol layout");
    m.vertices=std::move(tmp.vertices);
    m.indices=std::move(tmp.indices);
    m.counts=std::move(prop.counts);
    // The reveal model shares ordinary skin, eye, teeth and shoe maps
    // with core_common. Other materials are local to Shadows of Evil.
    for(auto name:{"i_c_zom_zod_magician_shoes_c","i_c_gen_arm_short_skin_c",
                   "i_c_gen_insidemouth_teeth_c","i_c_gen_eye_blue_c",
                   "i_c_zom_zod_detective_pants1_clean_c","i_c_zom_zod_detective_pants2_clean_c",
                   "i_the_detective_shoes_c","i_the_detective_handcuffs_g","i_the_detective_fedora_c"})
        packages.addImages("core_common",name);
    packages.addImages("core_common","i_viewarm_zom_zod_detective_");
    packages.addImages("core_common","i_c_zom_zod_detective_jacket");
    unsigned end=packages.addImages("core_common","i_wpn_t7_pistol_triton_base_");
    Images images;
    for(unsigned i=0;i<end;i++) {
        auto& name=packages.imageName(i);
        if(i<imageCount && name!="i_t7_zm_chalk_buy_triton_c" &&
           !name.starts_with("i_c_zom_zod_supp_") && !name.starts_with("i_c_zom_der_richtofen_head_old_") &&
           !name.starts_with("i_c_zom_zod_partner_") && !name.starts_with("i_c_zom_der_dempsey_head_"))continue;
        auto [it,added]=images.emplace(name,i);
        if(!added && packages.imagePixels(i)>packages.imagePixels(it->second)) it->second=i;
    }
    constexpr const char* layers[]={
        "zom_zod_supp_formal_pants1_c","zom_zod_supp_formal_pants2_c",
        "zom_zod_supp_formal_jacket_shirt_tie1_c","zom_zod_supp_formal_jacket_shirt_tie2_c",
        "zom_zod_magician_shoes_c","zom_zod_supp_lawyer_spectacles2_g",
        "zom_zod_supp_lawyer_spectacles1_c","zom_zod_supp_lawyer_pocket_watch_g",
        "zom_zod_supp_lawyer_pocket_chain_c","gen_arm_short_skin_c",
        "gen_insidemouth_teeth_c","gen_insidemouth_teeth_c","zom_zod_supp_lawyer_head_c",
        "gen_eye_blue_c","zom_der_richtofen_head_old_hair_c","zom_der_richtofen_head_old_hair_c",
        "zom_der_richtofen_head_old_lashes_c"};
    check(w.victim.counts.size()==size(layers),"Unknown lawyer surfaces");
    for(auto layer:layers) {
        auto it=images.find(string("i_c_")+layer);
        check(it!=images.end(),"Missing ritual textures. Prepare a fresh folder from the Steam installation.");
        w.victim.images.push_back(it->second);
    }
    // The partner uses the same mouth, eye and arm surfaces as the lawyer.
    constexpr const char* partnerLayers[]={
        "i_c_gen_insidemouth_teeth_c","i_c_gen_insidemouth_teeth_c","i_c_gen_eye_blue_c",
        "i_c_zom_der_dempsey_head_hair_c","i_c_zom_der_dempsey_head_lashes_c",
        "i_c_zom_zod_partner_head_hair_c","i_c_zom_zod_partner_head_c",
        "i_c_zom_zod_detective_pants2_clean_c","i_c_zom_zod_detective_pants1_clean_c",
        "i_the_detective_shoes_c","i_the_detective_handcuffs_g","i_c_zom_zod_supp_casual_jacket2_c",
        "i_c_zom_zod_supp_casual_jacket1_c","i_c_gen_arm_short_skin_c","i_the_detective_fedora_c",
        nullptr,"i_c_zom_zod_supp_partner_glasses1_c"};
    check(w.partner.counts.size()==size(partnerLayers),"Unknown partner surfaces");
    for(auto layer:partnerLayers) {
        if(!layer) {w.partner.images.push_back(-2);continue;} // Embedded lens map
        check(images.contains(layer),"Missing partner textures. Prepare a fresh folder from the Steam installation.");
        w.partner.images.push_back(images.at(layer));
    }
    World arms;
    auto handsLod=decodeProp(arms,hands,0x209e54fa,packages,{},&w.hands.skin);
    check(handsLod.counts.size()==5,"Missing Detective viewhands");
    w.hands.vertices=std::move(arms.vertices);
    w.hands.indices=std::move(arms.indices);
    w.hands.counts=std::move(handsLod.counts);
    for(auto name:{"i_viewarm_zom_zod_detective_watch_c","i_viewarm_zom_zod_detective_watch_c",
                   "i_viewarm_zom_zod_detective_main_c","i_c_zom_zod_detective_jacket2_dry_c",
                   "i_c_zom_zod_detective_jacket1_dry_c"})
        w.hands.images.push_back(images.at(name));
    w.chalk=images.at("i_t7_zm_chalk_buy_triton_c");
    for(auto part:{"body_c","hammer_s","trigger_c","mount_c","body_c","sights_c","slide_c",
                   "body_c","decals_c","slide_c","slide_c","slide_c","sights_c"})
        m.images.push_back(images.at(string("i_wpn_t7_pistol_triton_base_")+part));
}

World loadZod(int fd,const Catalog& packages,unsigned imageCount) {
    Region entities(entity,entity+1300000),metadata(mats,header+1024),mesh(xyz,finish);
    Region dir(directoryStart,directoryStart+44967*16),models(modelStart,lastModel+392),
           placements(finish,finish+placementCount*152);
    Region clip(brushVerts,brushEnd),characters(0xc86e000,0xc886000),pistol(0x7caa000,0x7cac000);
    Region body(0xecd9000,0xecdc000),strings(0,directoryStart);
    Region viewTracks(0x7cb8400,0x7cc3b6f);
    Region revive(0x4d82000,0x4d82800);
    Region power(0x4f5c800,0x4f77800);
    Region gargoyle(0xc79bc00,0xc79ce00),boxes(0x834f000,0x8450000),grill(0x5cc4900,0x5cca000);
    Region hookIcon(0x57d5300,0x57d64d8);
    Region pen(0x6c41000,0x6c5d000),ritual(0x6c89000,0x6c9a000),ritualClips(0x6e9c000,0x6eaa200);
    Region canalClips(0xf1e2000,0xf207200),partner(0x6e67000,0x6e76000);
    Region lawyer(0x6d84000,0x6d8c000),victimClips(0x6eaa100,0x6f63000),wormClip(0x6f79000,0x6f88000);
    Region circle(0x205000,0x205400);
    Region keeper(0x5e43000,0x5e48000),red(0xf128000,0xf12c000),keeperClips(0xef9e000,0xefb9000);
    Region arms(0x5416700,0x5605000),orb(0xc602800,0xc604000),keyIdle(0x6e96d00,0x6e97200);
    size_t pos=0;
    streamPatch(fd,[&](span<const uint8_t> part){
        for(auto r:{&entities,&metadata,&mesh,&dir,&models,&placements,&clip,&characters,&body,&pistol,
                    &strings,&viewTracks,&revive,&power,&arms,&orb,&keyIdle,&gargoyle,&hookIcon,&boxes,
                    &grill,&pen,&canalClips,&keeper,&red,&keeperClips,&ritual,&ritualClips,&circle,
                    &lawyer,&partner,&victimClips,
                    &wormClip}) r->read(pos,part);
        pos+=part.size();
    });
    check(pos==0x1fae38fc,"Unsupported zm_zod fastfile size");
    auto field=[&](size_t offset){return metadata.get<uint32_t>(header+offset);};
    unsigned vertices=field(0x250), indices=field(0x280), total=field(0), fixed=field(0x2e8);
    check(vertices==1733311 && indices==4283175 && total==12659 && fixed==12600 &&
          field(0x254)==vertices*12 && field(0x268)==vertices*20 &&
          mesh.get<uint32_t>(elements+indices*2+56)==fixed,"Unsupported zm_zod geometry layout");
    World world;
    world.spawns=starts(entities.view(),world);
    // Both triggers use a single axis-aligned hull local to the entity.
    auto volume=[&](int index,Vec& center,Vec& half) {
        size_t model=0x921e116+index*8;
        size_t hull=0x921e70e + entities.get<uint16_t>(model+6)*32;
        check(center!=Vec{} && entities.get<uint16_t>(model+4)==1 &&
              !entities.get<uint16_t>(hull+28),"Unexpected quest volume");
        half=entities.get<Vec>(hull+12);
        for(int k=0;k<3;k++) {
            center[k]+=entities.get<Vec>(hull)[k];
            check(isfinite(center[k]) && half[k]>0 && half[k]<1000,"Bad quest volume");
        }
    };
    check(world.ritualAnchor.pos!=Vec{} && world.defenseSpawns.size()==4,"Missing magician spawns");
    check(world.badgeCrate.pos!=Vec{} && world.badgeDrop.pos!=Vec{} &&
          world.badgeSpawns.size()==2,"Missing detective placement");
    volume(68,world.defenseCenter,world.defenseHalf);
    volume(79,world.badgeTrigger,world.badgeHalf);
    // The Ruby Rabbit trigger is a union of seven hulls, including
    // diagonal entrance cuts and a sloping boundary along the stairs.
    size_t ruby=0x921e116+85*8;
    check(world.detectiveCenter!=Vec{} && entities.get<uint16_t>(ruby+4)==7,"Unknown Ruby Rabbit volume");
    for(unsigned i=0;i<7;i++) {
        size_t hull=0x921e70e + 32*(entities.get<uint16_t>(ruby+6)+i);
        World::Hull part{entities.get<Vec>(hull),entities.get<Vec>(hull+12),{}};
        unsigned count=entities.get<uint16_t>(hull+28);
        check(count<=2,"Unknown Ruby Rabbit hull");
        for(unsigned j=0;j<count;j++) {
            size_t p=0x922004e + 20*(entities.get<uint16_t>(hull+30)+j);
            auto slab=entities.get<World::Hull::Slab>(p);
            check(abs(hypot(slab.axis[0],slab.axis[1],slab.axis[2])-1)<.001f &&
                  isfinite(slab.center) && slab.half>0 && slab.half<500,"Invalid defense slab");
            part.slabs.push_back(slab);
        }
        world.detectiveVolume.push_back(std::move(part));
    }
    check(world.detectiveSpawns.size()==7,"Missing Ruby Rabbit spawns");
    world.hookIcon=inlineImage("t7_hud_zm_beastmode_grapplehook",hookIcon.data);
    actors(world,characters,body,pistol,packages,imageCount);
    readRig(world,body,strings);
    // Preserve the map weapon rig until the shared hand skeleton is available.
    world.bloodhound.rig.resize(110);
    appendRig(world.bloodhound,pistol,0x7cab06f,"wpn_t7_zmb_zod_revolver38_view",16);
    world.bloodhound.tracks=std::move(viewTracks.data);
    vector<uint64_t> aliases;
    world.materials=materials(metadata,packages,imageCount,aliases);
    world.vertices.resize(vertices);
    for(unsigned i=0;i<vertices;i++) {
        auto& v=world.vertices[i];
        v.position=mesh.get<Vec>(xyz+12*i);
        for(float f:v.position) check(isfinite(f) && abs(f)<100000,"Invalid world vertex");
        v.normal=mesh.get<uint32_t>(uv+20*i+12);
        v.u=mesh.get<float>(uv+20*i+4);
        v.v=mesh.get<float>(uv+20*i+8);
        check(isfinite(v.u) && isfinite(v.v) && abs(v.u)<65536 && abs(v.v)<65536,"Invalid world UV");
    }
    map<uint64_t,unsigned> ids;
    for(unsigned i=0;i<total;i++) ids.emplace(mesh.get<uint64_t>(surfaces+96*i+72),0);
    check(ids.size()==world.materials.size(),"Unexpected material reference count");
    // The ordered virtual references follow the serialized wc/ table.
    unsigned id=0;
    for(auto& [ref,index]:ids) {
        check((ref>>32)==0x50000000 && (ref&15)==9,"Invalid material reference");
        index=id++;
    }
    world.indices.reserve(indices);
    vector<Surface> grate;
    vector<unsigned> grateIndices;
    unsigned cursor=0;
    for(unsigned i=0;i<total;i++) {
        size_t p=surfaces+96*i;
        auto u=[&](size_t j){return mesh.get<uint32_t>(p+j);};
        unsigned base=u(12)/12,first=u(44),count=3*mesh.get<uint16_t>(p+42);
        check(base<vertices && base*12==u(12) && base*20==u(28) && first==cursor &&
              count && count<=indices-first,"Invalid world draw range");
        // Brush *130 is the two movable surfaces after the shadow caster.
        bool canal=i==fixed+49 || i==fixed+50;
        Vec lo{1e6f,1e6f,1e6f},hi{-1e6f,-1e6f,-1e6f};
        for(unsigned j=0;j<count;j++) {
            unsigned k=base+mesh.get<uint16_t>(elements+2*cursor++);
            check(k<vertices,"World index outside vertex stream");
            auto& point=world.vertices[k].position;
            for(int axis=0;axis<3;axis++) {
                lo[axis]=min(lo[axis],point[axis]);
                hi[axis]=max(hi[axis],point[axis]);
            }
            if(i<fixed) world.indices.push_back(k);
            else if(canal)grateIndices.push_back(k);
        }
        check(lo==mesh.get<Vec>(p+48) && hi==mesh.get<Vec>(p+60),"Surface bounds disagree with vertices");
        auto material=ids.at(mesh.get<uint64_t>(p+72));
        if(i<fixed)world.surfaces.push_back({lo,hi,first,count,material});
        else if(canal) {
            check(world.materials[material].name==(grate.empty()?"t7_metal_trim_worn_iron_black_wet":"t7_metal_grating_01"),
                  "Unexpected Canals grate material");
            for(int j=0;j<3;j++){lo[j]+=world.canalOrigin[j];hi[j]+=world.canalOrigin[j];}
            grate.push_back({lo,hi,unsigned(grateIndices.size()-count),count,material});
        }
        ++world.checkedSurfaces;
    }
    check(cursor==indices,"Incomplete world triangle stream");
    world.fixedTriangles=world.indices.size()/3;
    world.fixedSurfaces=world.surfaces.size();
    mesh.data.clear();
    mesh.data.shrink_to_fit();
    placeProps(world,dir,models,metadata,placements,packages,imageCount,aliases);
    check(world.canalOrigin!=Vec{} && grate.size()==2 && grateIndices.size()==108,"Missing Canals grate");
    // The same iron trim is also serialized in the prop material table
    // with an explicit edge mask. Keep the brush's own tint and UVs.
    auto& iron=world.materials.at(grate.front().material);
    if(iron.mask<0)for(auto& m:world.materials)if(m.name==iron.name && m.mask>=0) {
        iron.mask=m.mask;
        break;
    }
    world.canalTransform=unsigned(world.transforms.size());
    world.transforms.push_back({world.canalOrigin,{1,0,0},{0,1,0},{0,0,1}});
    for(auto s:grate) {
        s.first+=unsigned(world.indices.size());
        s.transform=world.canalTransform;
        world.surfaces.push_back(s);
    }
    world.indices.insert(world.indices.end(),grateIndices.begin(),grateIndices.end());
    placeRevive(world,revive,packages,imageCount);
    powerModels(world,power,packages,imageCount);
    beastModels(world,arms,orb,gargoyle,boxes,pen,ritual,circle,packages,imageCount);
    world.cargoRig.tracks=std::move(canalClips.data);
    world.ritualRig.tracks=std::move(ritualClips.data);
    world.victimRig.names=world.wormRig.names=world.partnerRig.names=world.bloodhound.names;
    world.partnerLens=inlineImage("i_c_zom_zod_supp_partner_glasses2_g",partner.data);
    appendRig(world.partnerRig,partner,0x6e6d8d0,"c_zom_zod_partner_reveal_fb",295);
    {
        World temp;
        auto parts=decodeProp(temp,partner,0x6e720bd,packages,{},&world.partner.skin);
        world.partner.vertices=std::move(temp.vertices);
        world.partner.indices=std::move(temp.indices);
        world.partner.counts=std::move(parts.counts);
    }
    appendRig(world.victimRig,lawyer,0x6d84f06,"c_zom_zod_lawyer_reveal_fb",295);
    appendRig(world.wormRig,pen,0x6c5c4bd,"p7_zm_zod_relic_magician",40);
    world.victimRig.tracks=std::move(victimClips.data);
    world.wormRig.tracks=std::move(wormClip.data);
    {
        World bodyMesh;
        auto parts=decodeProp(bodyMesh,lawyer,0x6d896f2,packages,{},&world.victim.skin);
        world.victim.vertices=std::move(bodyMesh.vertices);
        world.victim.indices=std::move(bodyMesh.indices);
        world.victim.counts=std::move(parts.counts);
        check(world.victim.counts.size()==17 && world.ritualRig.rig[3].name=="tag_char_jnt" &&
              world.ritualRig.rig[12].name=="tag_ritual_drop","Invalid ritual model attachments");
    }
    // The red Keeper shares the bare Keeper surface library. Its own
    // XModel supplies the rig and the red material bindings.
    auto& rig=world.keeperRig;
    rig.names=world.bloodhound.names;
    appendRig(rig,red,0xf128c1a,"c_zom_zod_keeper_red_fb",130);
    rig.tracks=std::move(keeperClips.data);
    check(rig.rig[70].name=="j_head" && keeper.view().substr(0x9f2).starts_with("c_zom_zod_keeper_fb_lod0"),
          "Unknown Keeper revision");
    auto& actor=world.keeper;
    World tmp;
    auto lod=decodeProp(tmp,keeper,0x5e439f2,packages,{},&actor.skin);
    actor.vertices=std::move(tmp.vertices);actor.indices=std::move(tmp.indices);actor.counts=std::move(lod.counts);
    constexpr const char* suffix[]={"black_metal","red_cloth","red_tattered_parts","black_arms","black_arms",
        "black_back_ornament","black_back_ornament","black_chain_tassles","red_knife","black_mouth","black_head",
        "black_back_ornament","black_back_ornament","black_back_ornament","red_knife","black_chain_tassles"};
    check(actor.counts.size()==21,"Incomplete Keeper body");
    Images skins;
    for(unsigned i=0;i<imageCount;i++) {
        auto& name=packages.imageName(i);
        if(!name.starts_with("i_c_zom_zod_keeper_bare_"))continue;
        auto [it,added]=skins.emplace(name,i);
        if(!added && packages.imagePixels(i)>packages.imagePixels(it->second))it->second=i;
    }
    for(unsigned i=0;i<actor.counts.size();i++) {
        auto slot=red.get<uint64_t>(0xf12b08d+8*i);
        auto index=(slot-0x50000000000adad9ull)/16;
        check(index<size(suffix) && (slot&15)==9,"Unknown Keeper surface");
        actor.images.push_back(skins.at(string("i_c_zom_zod_keeper_bare_")+suffix[index]+"_c"));
    }
    world.boxRig.tracks=std::move(boxes.data);
    world.grillRig.tracks=std::move(grill.data);
    world.keyRig.tracks=std::move(keyIdle.data);
    world.beastRig[0].tracks=std::move(arms.data);
    loadBrushes(world,clip);
    // The collision volume surrounds the entire grate, including its frame.
    auto p=world.canalOrigin;
    for(auto& b:world.brushes)if(b.lo==Vec{p[0]-3,p[1]-24,p[2]-20} &&
                                  b.hi==Vec{p[0]+5,p[1]+24,p[2]+20}) {
        check(world.canalBrush==~0u,"Duplicate grate clip");
        world.canalBrush=unsigned(&b-world.brushes.data());
    }
    check(world.canalBrush!=~0u,"Missing Canals grate clip");
    return world;
}
}
