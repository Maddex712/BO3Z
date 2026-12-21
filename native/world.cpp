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
        check(at>=base && at-base<=data.size()-sizeof(T),"World read outside table");
        T x;
        memcpy(&x,data.data()+at-base,sizeof(x));
        return x;
    }
    string_view view() const {return {reinterpret_cast<const char*>(data.data()),data.size()};}
};

vector<Vec> starts(string_view text) {
    check(text.starts_with("maps/zm/zm_zod.d3dbsp"),"Wrong zone or unsupported zm_zod revision");
    text.remove_prefix(22);
    text=text.substr(0,text.find('\0'));
    vector<Vec> out;
    while(!text.empty()) {
        size_t end=text.find('}');
        if(end==string_view::npos) break;
        auto item=text.substr(0,end);
        text.remove_prefix(end+1);
        if(item.find("\"targetname\" \"initial_spawn_points\"")==string_view::npos) continue;
        auto p=item.find("\"origin\" \"");
        Vec v{};
        check(p!=string_view::npos && sscanf(string(item.substr(p+10,96)).c_str(),"%f %f %f",
              &v[0],&v[1],&v[2])==3,"Missing spawn coordinates");
        for(float x:v) check(isfinite(x) && abs(x)<50000,"Invalid spawn coordinates");
        out.push_back(v);
    }
    check(out.size()==4,"Unexpected initial spawn count");
    return out;
}

using Images=unordered_map<string,unsigned>;
// Some world materials carry their own image descriptors. Other slots point
// outside the material, so keep name-based matches explicitly distinguishable.
int inlineColor(const Region& r,size_t start,size_t limit,unsigned n,const Images& images) {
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
            if(r.get<uint64_t>(r.base+slot)!=UINT64_MAX) continue;
            if(q+264>=limit) return -1;
            size_t pos=q+264;
            auto name=bytes.substr(pos,min<size_t>(192,limit-pos));
            auto end=name.find('\0');
            if(end==string_view::npos) return -1;
            if(u32(slot+8)==0xa0ab1041) {
                auto it=images.find(string(name.substr(0,end)));
                return it==images.end()?-1:int(it->second);
            }
            q=pos+end+1+u32(pos-28);
        }
        break;
    }
    return -1;
}

vector<Material> materials(const Region& r,const Catalog& catalog,unsigned count) {
    Images images;
    for(unsigned i=0;i<count;++i) {
        auto& name=catalog.imageName(i);
        auto [it,fresh]=images.emplace(name,i);
        auto score=[&](unsigned j){return min<uint64_t>(catalog.imagePixels(j),512*512);};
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
        m.image=inlineColor(r,end+1,i+1<offsets.size()?offsets[i+1]:data.size(),
                            uint8_t(data[at-48]),images);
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
            if(has("wood_planks_weathered_teak")) attempt("t7_wood_planks_weatherd_teak",Match::variant);
            for(int j=0;j<6 && m.image<0;++j) {
                size_t cut=base.rfind('_');
                if(cut==string::npos || cut<9) break;
                base.resize(cut);
                attempt(base,Match::variant);
            }
        }
        out.push_back(std::move(m));
    }
    return out;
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
};
float halfFloat(uint16_t bits) {
    int e=(bits>>10)&31;
    if(e==31) return 0;
    return ldexp(float((bits&1023)+(e?1024:0)),(e?e:1)-25)*(bits&32768?-1:1);
}

Prop decodeProp(World& w,const Region& r,size_t p,const Catalog& catalog,const Images& images) {
    auto name=r.view().substr(p-modelStart,161);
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
    unsigned base=w.vertices.size();
    for(unsigned i=0;i<parts;++i) {
        size_t q=section+i*96;
        unsigned verts=r.get<uint16_t>(q+4),num=3*r.get<uint16_t>(q+6);
        unsigned v=r.get<uint32_t>(q+8),first=r.get<uint32_t>(q+12);
        if(first!=indices.size() || num>count-first || v>=n || verts>n-v) return {};
        for(unsigned j=0;j<num;j++) {
            unsigned x=payload.get<uint16_t>((first+j)*2);
            if(x>=verts) return {};
            indices.push_back(base+v+x);
        }
    }
    if(indices.size()!=count || w.vertices.size()+n>4000000) return {};
    Prop prop{unsigned(w.indices.size()),count,unsigned(w.materials.size()),
              {1e6f,1e6f,1e6f},{-1e6f,-1e6f,-1e6f}};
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
        v.color=payload.get<uint32_t>(attrs+i*16);
        v.u=halfFloat(payload.get<uint16_t>(attrs+i*16+4));
        v.v=halfFloat(payload.get<uint16_t>(attrs+i*16+6));
    }
    Material m;
    m.name=name.substr(0,name.rfind("_lod"));
    if(parts==1) for(auto prefix:{"i_mtl_","i_"}) {
        auto it=images.find(prefix+m.name+"_c");
        if(it!=images.end()) {m.image=it->second;m.match=Match::name;break;}
    }
    w.materials.push_back(std::move(m));
    w.vertices.insert(w.vertices.end(),points.begin(),points.end());
    w.indices.insert(w.indices.end(),indices.begin(),indices.end());
    return prop;
}

void placeProps(World& w,const Region& dir,const Region& models,const Region& placements,
                const Catalog& packages,unsigned imageCount) {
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
    map<size_t,Prop> cache;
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
        if(d>1250*1250) continue;
        w.nearby++;
        auto ref=modelsToLod.find(placements.get<uint64_t>(p+88));
        if(ref==modelsToLod.end()) continue;
        auto record=lodRecords.find(ref->second);
        if(record==lodRecords.end()) continue;
        auto [it,fresh]=cache.try_emplace(record->second);
        if(fresh) it->second=decodeProp(w,models,record->second,packages,images);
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
            valid&=isfinite(a) && isfinite(b) && abs(a-lo[j])<=tolerance && abs(b-hi[j])<=tolerance;
        }
        if(!valid) continue;
        w.surfaces.push_back({lo,hi,g.first,g.count,g.material,unsigned(w.transforms.size())});
        w.transforms.push_back(t);
        ++w.placed;
    }
}
}

World loadZod(int fd,const Catalog& packages,unsigned imageCount) {
    Region entities(entity,entity+1300000),metadata(mats,header+1024),mesh(xyz,finish);
    Region dir(directoryStart,directoryStart+44967*16),models(modelStart,lastModel+392),
           placements(finish,finish+placementCount*152);
    size_t pos=0;
    streamPatch(fd,[&](span<const uint8_t> part){
        for(auto r:{&entities,&metadata,&mesh,&dir,&models,&placements}) r->read(pos,part);
        pos+=part.size();
    });
    check(pos==0x1fae38fc,"Unsupported zm_zod fastfile size");
    auto field=[&](size_t offset){return metadata.get<uint32_t>(header+offset);};
    unsigned vertices=field(0x250), indices=field(0x280), total=field(0), fixed=field(0x2e8);
    check(vertices==1733311 && indices==4283175 && total==12659 && fixed==12600 &&
          field(0x254)==vertices*12 && field(0x268)==vertices*20 &&
          mesh.get<uint32_t>(elements+indices*2+56)==fixed,"Unsupported zm_zod geometry layout");
    World world;
    world.spawns=starts(entities.view());
    world.materials=materials(metadata,packages,imageCount);
    world.vertices.resize(vertices);
    for(unsigned i=0;i<vertices;i++) {
        auto& v=world.vertices[i];
        v.position=mesh.get<Vec>(xyz+12*i);
        for(float f:v.position) check(isfinite(f) && abs(f)<100000,"Invalid world vertex");
        v.color=mesh.get<uint32_t>(uv+20*i);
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
    unsigned cursor=0;
    for(unsigned i=0;i<total;i++) {
        size_t p=surfaces+96*i;
        auto u=[&](size_t j){return mesh.get<uint32_t>(p+j);};
        unsigned base=u(12)/12,first=u(44),count=3*mesh.get<uint16_t>(p+42);
        check(base<vertices && base*12==u(12) && base*20==u(28) && first==cursor &&
              count && count<=indices-first,"Invalid world draw range");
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
        }
        check(lo==mesh.get<Vec>(p+48) && hi==mesh.get<Vec>(p+60),"Surface bounds disagree with vertices");
        if(i<fixed) world.surfaces.push_back({lo,hi,first,count,ids.at(mesh.get<uint64_t>(p+72))});
        ++world.checkedSurfaces;
    }
    check(cursor==indices,"Incomplete world triangle stream");
    world.fixedTriangles=world.indices.size()/3;
    world.fixedSurfaces=world.surfaces.size();
    mesh.data.clear();
    mesh.data.shrink_to_fit();
    placeProps(world,dir,models,placements,packages,imageCount);
    return world;
}
}
