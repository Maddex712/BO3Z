#include "zone.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace t7 {
namespace {
using namespace std;
using View=span<const uint8_t>;
constexpr size_t MiB=1024*1024;
void check(bool ok,const char* why) {
    if(!ok) throw runtime_error(why);
}
template<typename T> T field(View b,size_t pos) {
    check(pos<=b.size() && sizeof(T)<=b.size()-pos,"Short T7 script record.");
    T n;
    memcpy(&n,b.data()+pos,sizeof(n));
    return n;
}
string pathAt(View b,size_t pos) {
    check(pos<b.size(),"Invalid module path offset.");
    auto start=reinterpret_cast<const char*>(b.data()+pos);
    auto end=static_cast<const char*>(memchr(start,0,min<size_t>(256,b.size()-pos)));
    check(end && end>start,"Unterminated module path.");
    return string(start,end);
}

struct Module {
    Bytes bytecode;
    vector<string> includes;
    vector<uint64_t> exports,imports;
};
using Registry=unordered_map<string,Module>;

// Parse v1c serialized metadata, retaining the code in memory. This does
// not execute bytecode, patch import sites, or bind engine-native functions.
Module parse(const string& name,View bytes) {
    check(bytes.size()>=72 && pathAt(bytes,field<uint32_t>(bytes,52))==name,
          "Mismatched T7 module name.");
    size_t deps=field<uint32_t>(bytes,12),code=field<uint32_t>(bytes,20);
    size_t exp=field<uint32_t>(bytes,32),imp=field<uint32_t>(bytes,36);
    size_t end=field<uint32_t>(bytes,16);
    unsigned nExports=field<uint16_t>(bytes,58),nImports=field<uint16_t>(bytes,60);
    check(deps>=72 && deps+4*bytes[68]==code &&
          code+field<uint32_t>(bytes,48)==exp && exp+nExports*20==imp &&
          imp<=end && end<=bytes.size(),"Invalid T7 module sections.");
    auto codeAddress=[&](size_t p) {
        size_t address=field<uint32_t>(bytes,p);
        check(address>=code && address<exp,"Script reference outside code.");
    };
    Module module;
    string suffix=name.substr(name.size()-4);
    for (size_t p=deps;p<code;p+=4)
        module.includes.push_back(pathAt(bytes,field<uint32_t>(bytes,p))+suffix);
    for (size_t p=exp;p<imp;p+=20) {
        codeAddress(p+4);
        module.exports.push_back(field<uint64_t>(bytes,p+8));
    }
    size_t cursor=imp;
    for (unsigned i=0;i<nImports;i++) {
        check(end-cursor>=12,"Truncated script import.");
        module.imports.push_back(field<uint64_t>(bytes,cursor));
        unsigned sites=field<uint16_t>(bytes,cursor+8);
        cursor+=12;
        check(4*sites<=end-cursor,"Truncated script call sites.");
        for (unsigned j=0;j<sites;j++,cursor+=4) codeAddress(cursor);
    }
    check(cursor==end,"Unrecognized script import layout.");
    module.bytecode.assign(bytes.begin(),bytes.end());
    return module;
}

Registry readModules(int fd) {
    Registry result;
    Bytes window;
    size_t retained=0;
    bool incomplete=false;
    // Inline ScriptParseTree: two inline pointers surrounding the byte
    // length, a terminated path, then the compiled data. A record can
    // straddle two or more compressed blocks. Preserve only unfinished data.
    constexpr size_t header=24;
    constexpr string_view prefix="scripts/";
    constexpr uint8_t magic[]={0x80,'G','S','C',13,10,0,0x1c};
    streamPatch(fd,[&](View block){
        incomplete=false;
        window.insert(window.end(),block.begin(),block.end());
        View b(window);
        size_t start=0;
        while(start+header+prefix.size()<=b.size()) {
            auto p=static_cast<const uint8_t*>(memchr(b.data()+start+header,'s',
                                                     b.size()-start-header));
            if(!p){start=b.size()-header;break;}
            size_t pos=p-b.data();
            start=pos-header;
            if(b.size()-pos<prefix.size()) break;
            if (memcmp(p,prefix.data(),prefix.size()) ||
                field<uint64_t>(b,start)!=UINT64_MAX ||
                field<uint64_t>(b,start+16)!=UINT64_MAX) {
                ++start;
                continue;
            }
            auto zero=static_cast<const uint8_t*>(memchr(p,0,min<size_t>(256,b.size()-pos)));
            if(!zero) {
                if(b.size()-pos<256) break;
                ++start;
                continue;
            }
            string name(reinterpret_cast<const char*>(p),zero-p);
            if(!name.ends_with(".gsc") && !name.ends_with(".csc")) {++start;continue;}
            size_t data=zero-b.data()+1;
            if (b.size()-data<sizeof(magic)) {incomplete=true;break;}
            if(memcmp(b.data()+data,magic,sizeof(magic))) {++start;continue;}
            auto length=field<uint32_t>(b,start+8);
            check(length>=72 && length<=4*MiB,"Invalid script length.");
            if (b.size()-data<length) {incomplete=true;break;}
            retained+=length;
            check(retained<=48*MiB && result.size()<4096,"Too many scripts in one patch.");
            auto [it,added]=result.emplace(name,parse(name,b.subspan(data,length)));
            check(added,"Duplicate module within a patch.");
            start=data+length;
        }
        window.erase(window.begin(),window.begin()+start);
    });
    check(!incomplete,"Truncated script payload.");
    check(!result.empty(),"No supported v1c scripts in patch.");
    return result;
}

ScriptStats resolve(const Registry& common,const Registry& local,const string& root) {
    ScriptStats stats;
    vector<string> pending={root};
    unordered_set<string> seen;
    unordered_set<uint64_t> symbols;
    vector<const Module*> modules;
    while(!pending.empty()) {
        auto name=std::move(pending.back());
        pending.pop_back();
        if(!seen.insert(name).second) continue;
        const auto& scope=local.contains(name) ? local : common;
        auto it=scope.find(name);
        check(it!=scope.end(),"Missing script dependency in selected patch set.");
        const auto& m=it->second;
        if(name==root) stats.entryBytes=m.bytecode.size();
        modules.push_back(&m);
        stats.includes+=m.includes.size();
        stats.exports+=m.exports.size();
        symbols.insert(m.exports.begin(),m.exports.end());
        pending.insert(pending.end(),m.includes.begin(),m.includes.end());
    }
    stats.modules=modules.size();
    for (auto m:modules) for (auto key:m->imports) {
        ++stats.imports;
        if(symbols.contains(key)) ++stats.matched;
    }
    return stats;
}
} // namespace

struct Scripts::Impl { Registry shared,level; };
Scripts::Scripts():impl(make_unique<Impl>()) {}
Scripts::~Scripts()=default;
void Scripts::addShared(int fd) {
    auto modules=readModules(fd);
    for (auto& [name,m]:modules) impl->shared.insert_or_assign(name,std::move(m));
}
ProgramInfo Scripts::select(const string& map,int fd) {
    auto level=readModules(fd);
    string root="scripts/zm/"+map;
    ProgramInfo info{resolve(impl->shared,level,root+".gsc"),
                     resolve(impl->shared,level,root+".csc")};
    impl->level.swap(level);
    return info;
}
}
