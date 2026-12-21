#include "zone.h"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>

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
// PC v1c opcode aliases used by the supported map exports. Decode locally,
// never jump to bytecode addresses or install executable code.
enum class Op {
    Wait,
    CheckClearParams,PreScriptCall,GetZero,GetString,
    ScriptFunctionCall,DecTop,GetByte,IW_GetLevel,
    IW_EvalLevelFieldVariableRef,SetVariableField,End,ScriptMethodThreadCall,
    SafeCreateLocalVariables,ScriptMethodCall,EmptyArray,EvalLocalVariableRefCached,
    EvalLocalVariableCached,FirstArrayKey,IsDefined,JumpOnFalse,
    EvalArray,NextArrayKey,CastFieldObject,EvalFieldVariable,
    IW_EvalLevelFieldVariable,JumpOnTrue,EvalArrayRef,Jump,
    IW_EvalSelfFieldVarRef,SingleEndOn,GetShort,Return,
    GetUndefined,GetResolveFunction,NotEqual,
    GetInteger,GetFloat,GetSelf,IW_EvalSelfFieldVar,Minus,Plus,LessThanOrEqualTo,GreaterThan,GetHash32,IW_Notify,
};
Op decode(uint16_t op) {
    switch(op) {
    // CheckClearParams
    case 0xd:
        return Op::CheckClearParams;
    // PreScriptCall
    case 0xe:
        return Op::PreScriptCall;
    // GetZero
    case 0x2a: case 0x15a: case 0x3cc: case 0x424: case 0x4d0: case 0x589: case 0x5e9:
    case 0x74b: case 0x8bf: case 0x8c5: case 0x924: case 0x9b4: case 0xbb2: case 0xc6d:
    case 0xc93: case 0xec4: case 0x100b: case 0x10b8: case 0x10d6: case 0x126d: case 0x1299:
    case 0x14c9: case 0x1540: case 0x1622: case 0x165b: case 0x1677: case 0x1696: case 0x1761:
    case 0x1773: case 0x17bf: case 0x181f: case 0x1951: case 0x19af: case 0x19ba: case 0x1afe:
    case 0x1b7b: case 0x1bf7: case 0x1c13: case 0x1c9e: case 0x1cc3: case 0x1cd0: case 0x1d20:
    case 0x1f6e:
        return Op::GetZero;
    // GetString
    case 0x1c: case 0x1e: case 0x12e: case 0x12f: case 0x29e: case 0x56d: case 0x63f:
    case 0x65f: case 0x686: case 0x6c6: case 0x6f2: case 0x72b: case 0x762: case 0x873:
    case 0x8c7: case 0x8e5: case 0x967: case 0xa1b: case 0xb67: case 0xc06: case 0xc25:
    case 0xc64: case 0xcd5: case 0xdc0: case 0xf83: case 0x10f0: case 0x10fd: case 0x1112:
    case 0x1139: case 0x1360: case 0x1423: case 0x144c: case 0x14e3: case 0x17fa: case 0x184c:
    case 0x18ff: case 0x19f2: case 0x1b14: case 0x1c04: case 0x1c15: case 0x1c28: case 0x1cb2:
    case 0x1d6f: case 0x1dd7: case 0x1eb4: case 0x1f2d: case 0x1f52: case 0x1f53: case 0x1fc6:
        return Op::GetString;
    // ScriptFunctionCall
    case 0x76: case 0xce: case 0x1c5: case 0x203: case 0x213: case 0x29a: case 0x2cd:
    case 0x392: case 0x3d4: case 0x463: case 0x49b: case 0x704: case 0x70c: case 0x7e9:
    case 0x851: case 0xa26: case 0xb30: case 0xbcf: case 0xc10: case 0xc7b: case 0xcfc:
    case 0xdd7: case 0xe08: case 0xe3c: case 0xed8: case 0xeec: case 0xf3d: case 0xfd4:
    case 0x1025: case 0x1215: case 0x1218: case 0x12e1: case 0x1322: case 0x1419: case 0x145e:
    case 0x14a5: case 0x14e7: case 0x15a0: case 0x16ee: case 0x171b: case 0x17f5: case 0x1892:
    case 0x18aa: case 0x18e7: case 0x190a: case 0x19fb: case 0x1b10: case 0x1b4d: case 0x1bf6:
    case 0x1c11: case 0x1c8f: case 0x1ca1: case 0x1cd3: case 0x1d23: case 0x1f2e: case 0x1f79:
        return Op::ScriptFunctionCall;
    // DecTop
    case 0x112: case 0x15b: case 0x1f0: case 0x282: case 0x28d: case 0x386: case 0x83f:
    case 0x865: case 0x9cd: case 0xa8d: case 0xb4d: case 0xb53: case 0xb64: case 0xe84:
    case 0xe87: case 0xe8c: case 0xea9: case 0xeae: case 0xf63: case 0xf70: case 0x131a:
    case 0x131d: case 0x138e: case 0x13bc: case 0x140a: case 0x152e: case 0x1545: case 0x1556:
    case 0x17bc: case 0x182c: case 0x1856: case 0x186a: case 0x18c8: case 0x1982: case 0x19c0:
    case 0x1a55: case 0x1a72: case 0x1c1f: case 0x1ce5: case 0x1d93: case 0x1dd8: case 0x1e28:
    case 0x1e7f: case 0x1e9c: case 0x1f29:
        return Op::DecTop;
    // GetByte
    case 0xb4: case 0xe9: case 0x228: case 0x2e0: case 0x333: case 0x378: case 0x3a2:
    case 0x3a9: case 0x3fb: case 0x401: case 0x52f: case 0x534: case 0x5a6: case 0x600:
    case 0x71a: case 0x731: case 0x7be: case 0x7f1: case 0x842: case 0x857: case 0x8db:
    case 0x961: case 0xa13: case 0xa63: case 0xa6f: case 0xb05: case 0xb75: case 0xbfa:
    case 0xbfd: case 0xc0f: case 0xc17: case 0xc58: case 0xc6f: case 0xde2: case 0xf07:
    case 0xf17: case 0xfa5: case 0xfca: case 0xfdb: case 0x10f1: case 0x1152: case 0x1236:
    case 0x130d: case 0x13ce: case 0x14ff: case 0x1596: case 0x15c2: case 0x15c3: case 0x1613:
    case 0x1614: case 0x161b: case 0x16d9: case 0x17b3: case 0x1802: case 0x183f: case 0x18b0:
    case 0x18ce: case 0x18ee: case 0x1a30: case 0x1a9b: case 0x1bd5: case 0x1bea: case 0x1c51:
    case 0x1d27: case 0x1d9b: case 0x1f5c: case 0x1fb0: case 0x1fb7:
        return Op::GetByte;
    // IW_GetLevel
    case 0x1391: case 0xac6:
        return Op::IW_GetLevel;
    // IW_EvalLevelFieldVariableRef
    case 0x754: case 0x9f5: case 0xc12: case 0x1310: case 0x1791: case 0x1a5b:
        return Op::IW_EvalLevelFieldVariableRef;
    // SetVariableField
    case 0x2a0: case 0x437: case 0x6d0: case 0x97b: case 0x10b2: case 0x18a9:
        return Op::SetVariableField;
    // End
    case 0x10:
        return Op::End;
    // ScriptMethodThreadCall
    case 0x9ec:
        return Op::ScriptMethodThreadCall;
    // SafeCreateLocalVariables
    case 0x15a1:
        return Op::SafeCreateLocalVariables;
    // ScriptMethodCall
    case 0x1a8d:
        return Op::ScriptMethodCall;
    case 0x145c:
        return Op::EmptyArray;
    case 0xdfa:
        return Op::IW_EvalLevelFieldVariableRef;
    case 0x433: case 0x466: case 0x48a: case 0x9b7: case 0xb07: case 0xd69: case 0x12e3:
    case 0x186b: case 0x1c21:
        return Op::SetVariableField;
    case 0x48e: case 0x518: case 0xe16: case 0xe64: case 0x10ce:
        return Op::EvalLocalVariableRefCached;
    case 0x356: case 0x4f6: case 0x88a: case 0xb45: case 0xe24: case 0x1325: case 0x132b:
    case 0x139b: case 0x146a: case 0x1528: case 0x1564: case 0x18c4: case 0x1976: case 0x1a84:
        return Op::EvalLocalVariableCached;
    case 0x181c:
        return Op::FirstArrayKey;
    case 0x1123: case 0x1416:
        return Op::IsDefined;
    case 0x178a:
        return Op::JumpOnFalse;
    case 0x771: case 0x9d8: case 0x1ce1: case 0x1e44: case 0x1e88:
        return Op::EvalArray;
    case 0x614:
        return Op::NextArrayKey;
    case 0xdf3: case 0xe43:
        return Op::CastFieldObject;
    case 0x3bc: case 0x1521:
        return Op::EvalFieldVariable;
    case 0x42f: case 0x1637: case 0x188a: case 0x18c2:
        return Op::IW_EvalLevelFieldVariable;
    case 0xdcd:
        return Op::JumpOnTrue;
    case 0xbfb:
        return Op::EvalArrayRef;
    case 0xf82:
        return Op::Jump;
    case 0xe80: case 0x198c: case 0x1bb3:
        return Op::ScriptMethodThreadCall;
    case 0xc67: case 0x1fa9:
        return Op::SafeCreateLocalVariables;
    case 0x1d78:
        return Op::GetZero;
    case 0xa89: case 0x1e42:
        return Op::IW_EvalSelfFieldVarRef;
    case 0x1631: case 0xc8: case 0x1cde:
        return Op::EvalLocalVariableCached;
    case 0x15e9:return Op::JumpOnTrue;
    case 0x10de:return Op::SingleEndOn;
    case 0x18a4:return Op::SafeCreateLocalVariables;
    case 0x98e:return Op::EvalLocalVariableRefCached;
    case 0x1916:return Op::SetVariableField;
    case 0x3bb:return Op::EvalLocalVariableCached;
    case 0x96:return Op::JumpOnFalse;
    case 0x75b:return Op::GetShort;
    case 0x112c:return Op::Return;
    case 0x1270: case 0x5e0: case 0x548:
        return Op::IW_GetLevel;
    case 0x148c: case 0x2f3: case 0xd6f:
        return Op::ScriptMethodCall;
    case 0x241: case 0x444: case 0x5b4: case 0x768: case 0xa09: case 0xa5c: case 0xd7b:
    case 0xdd4: case 0xeaa: case 0xeca: case 0x10e9: case 0x1cd8: case 0x1fec:
        return Op::GetUndefined;
    case 0x421:
        return Op::GetZero;
    case 0x16bc:
        return Op::DecTop;
    case 0x6a9: case 0x7e8: case 0xe9b: case 0x1e31:
        return Op::GetShort;
    case 0x514: case 0x565: case 0xc1d: case 0xc44: case 0x15ce: case 0x1634: case 0x16e2:
        return Op::GetResolveFunction;
    case 0x2da: case 0x935: case 0x1c4d:
        return Op::NotEqual;
    case 0x6b7: case 0x6d2: case 0x1785:
        return Op::JumpOnFalse;
    case 0x21b: case 0x8e2: case 0xa77: case 0xf4d:
        return Op::GetString;
    case 0xc60: case 0x1e33: case 0x1e92:
        return Op::IW_GetLevel;
    case 0xc6: case 0xb9d: case 0x1d98: case 0x1ed9:
        return Op::ScriptMethodCall;
    case 0x219: case 0x64b: case 0x71e: case 0x1272: case 0x14b8:
        return Op::GetFloat;
    case 0x70e: case 0x854: case 0xa9e: case 0xaf3: case 0xb2a: case 0xf5e: case 0x1895: case 0x1ac5: case 0x1f84:
        return Op::IW_EvalSelfFieldVarRef;
    case 0x692: case 0x1111: case 0x12da: case 0x14ad: case 0x19dc: case 0x1d8a: case 0x1e8d:
        return Op::SetVariableField;
    case 0x3e0: case 0x9b3: case 0x12c1: case 0x173b: case 0x17fd: case 0x1932:
        return Op::JumpOnFalse;
    case 0x184d: case 0x1f45:
        return Op::Jump;
    case 0xfe0: case 0x15ee: case 0x16a3: case 0x1c77:
        return Op::GetSelf;
    case 0xa97: case 0x1879:
        return Op::ScriptMethodThreadCall;
    case 0x1210: case 0x1260:
        return Op::SafeCreateLocalVariables;
    case 0x273: case 0x4e5: case 0x64a: case 0x74e: case 0x885: case 0xf27: case 0xf62: case 0xf75: case 0x1664:
        return Op::IW_EvalSelfFieldVar;
    case 0x139f: case 0x187c: case 0x1949:
        return Op::EvalLocalVariableCached;
    case 0x764: case 0x129d:
        return Op::Minus;
    case 0x1381: case 0x1464:
        return Op::LessThanOrEqualTo;
    case 0x1579:
        return Op::GetHash32;
    case 0x16a8:
        return Op::IW_Notify;
    case 0xa15: case 0x1fb3:
        return Op::Plus;
    case 0xa71: case 0xedd: case 0x1f8e:
        return Op::GreaterThan;
    case 0x12e2: case 0xcef:
        return Op::SafeCreateLocalVariables;
    case 0xf7d:
        return Op::IW_GetLevel;
    case 0x9c2: case 0x6a5: case 0x207: case 0x1ead: case 0x931: case 0x517:
        return Op::ScriptMethodCall;
    case 0xfe2:
        return Op::DecTop;
    case 0x1a50: case 0x4cd:
        return Op::EvalLocalVariableRefCached;
    case 0xc0b:
        return Op::SetVariableField;
    case 0x1da7: case 0x1ed: case 0x4ef: case 0xb0: case 0x57:
        return Op::EvalLocalVariableCached;
    case 0x1a19:
        return Op::GetInteger;
    case 0x1d2:return Op::SafeCreateLocalVariables;
    case 0x168e:case 0x127d:case 0x2bd:case 0x439:return Op::EvalLocalVariableRefCached;
    case 0x1500:return Op::FirstArrayKey;
    case 0xa90:return Op::IsDefined;
    case 0x187e:return Op::JumpOnFalse;
    case 0x111e:case 0xb68:case 0x16a6:case 0x574:case 0x14cd:return Op::EvalLocalVariableCached;
    case 0x1ac6:return Op::EvalArray;
    case 0x4c8:return Op::NextArrayKey;
    case 0x1b95:case 0x60a:return Op::SetVariableField;
    case 0x1b7c:return Op::GetByte;
    case 0x1e7e:case 0x92e:return Op::ScriptMethodCall;
    case 0xe3e:return Op::GetFloat;
    case 0x1df9:return Op::Wait;
    case 0x1ef8:return Op::Jump;
    default:throw runtime_error("Unimplemented GSC opcode "+to_string(op));
    }
}
struct Machine {
    View b;
    MapProgram& out;
    map<uint32_t,int>& fields;
    struct Import {unsigned symbol,space,arity,type;};
    unordered_map<unsigned,Import> calls;
    unordered_map<unsigned,unsigned> strings;
    unsigned u(size_t p) const {return field<uint32_t>(b,p);}
    unsigned h(size_t p) const {return field<uint16_t>(b,p);}
    const set<string> *signals=nullptr;
    int returnValue=0;
    Machine(View bytes,MapProgram& program,map<uint32_t,int>& vars):
        b(bytes),out(program),fields(vars) {
        size_t p=u(36);
        for(unsigned i=0;i<h(60);++i) {
            Import f{u(p),u(p+4),b[p+10],b[p+11]};
            for(unsigned j=0;j<h(p+8);j++)calls.emplace(u(p+12+j*4),f);
            p+=12+4*h(p+8);
        }
        p=u(24);
        for(unsigned i=0;i<h(56);i++) {
            check(p+8<=b.size(),"Invalid map string record");
            unsigned n=b[p+4];
            for(unsigned j=0;j<n;j++) {
                auto site=u(p+8+4*j);
                if(site>=u(20) && site<u(32))strings.emplace(site,u(p));
            }
            p+=8+4*n;
        }
    }
    struct Entity {unsigned index;};
    enum class Array {Entities,ByName};
    struct Function {unsigned symbol,space;};
    using Value=variant<monostate,int,string,Entity,Array,vector<string>,Function,float>;
    span<const string> districts;
    map<string,Entity> named;
    unsigned districtArray=0;

    void run(unsigned symbol,unsigned depth=0,vector<Value> args={},string self={},
             const MapProgram::Frame* resume=nullptr) {
        check(depth<=3,"Nested map thread limit");
        size_t pc=0,stop=0;
        for(size_t p=u(32);p<u(36);p+=20)if(u(p+8)==symbol) {
            check(!pc && b[p+16]==(resume?resume->locals.size():args.size()),"Bad map export arity");
            pc=u(p+4);stop=p+20<u(36)?u(p+24):u(32);
        }
        check(pc && pc<stop && stop<=u(32),"Missing map entry");
        const size_t begin=pc;
        vector<Value> stack,locals;
        auto pop=[&](){
            check(!stack.empty(),"Script stack underflow");
            auto value=std::move(stack.back());stack.pop_back();return value;
        };
        enum class Ref {None,Local,Level,Self,Element};
        Ref target=Ref::None;
        string key;
        if(resume) {
            check(resume->pc>=begin && resume->pc<stop && !(resume->pc&1),"Bad script return address");
            pc=resume->pc;
            for(auto& value:resume->locals)locals.emplace_back(value);
            stack.emplace_back(0);
        }
        auto save=[&](){
            // Both suspended exports have only string parameters as locals.
            MapProgram::Frame saved{symbol,pc,{}};
            for(auto& value:locals)saved.locals.push_back(get<string>(value));
            out.waits.at(self).frames.push_back(std::move(saved));
        };
        const bool player=self=="@solo";
        const bool grapple=symbol==0x44f3945c;
        size_t entities=grapple?out.hookReady.size():districts.size();
        float readyTime=0;
        int pendingHook=-1;
        auto number=[](const Value& v){return holds_alternative<float>(v)?get<float>(v):float(get<int>(v));};
        const auto startCount=out.instructions;
        unsigned frame=0;
        bool level=false;
        string endOn;
        unsigned ref=0;
        auto aligned=[&](size_t n){pc=(pc+n-1)&~(n-1);};
        while(pc+2<=stop) {
            check(++out.instructions-startCount<=8192 && stack.size()<=12,"GSC startup budget exceeded");
            auto site=pc;auto op=decode(h(pc));pc+=2;
            switch(op) {
            case Op::Wait:{
                // This initialization thread only waits between registrations.
                // Schedule the results on the match clock without blocking load.
                float delay=get<float>(pop());
                check(grapple && stack.empty() && delay>0 && delay<=1 && pendingHook<0,"Invalid grapple delay");
                readyTime+=delay;break;
            }
            case Op::CheckClearParams:check(stack.empty(),"Unexpected arguments");break;
            case Op::SafeCreateLocalVariables:{
                unsigned count=field<uint8_t>(b,pc++);
                check(count<=32 && count>=args.size(),"Invalid local count");
                locals.resize(count);
                reverse_copy(args.begin(),args.end(),locals.end()-args.size());
                for(unsigned j=0;j<count;j++){aligned(4);pc+=5;}
                aligned(2);break;
            }
            case Op::PreScriptCall:
                check(frame<2 && stack.empty(),"Invalid call nesting");++frame;break;
            case Op::GetByte:stack.emplace_back(field<uint8_t>(b,pc));pc+=2;break;
            case Op::GetShort:stack.emplace_back(int(h(pc)));pc+=2;break;
            case Op::GetFloat:{
                aligned(4);
                float value=field<float>(b,pc);pc+=4;
                check(isfinite(value),"Invalid script number");
                stack.emplace_back(value);break;
            }
            case Op::GetSelf:
                check(player,"Unexpected player reference");
                // Stop before the two background threads. The simulation
                // schedules round and drain events for this player.
                if(symbol==0xeaa5b495 && frame==1 && stack.empty())return;
                stack.emplace_back(self);break;
            case Op::GetInteger:
            case Op::GetHash32:
                aligned(4);stack.emplace_back(int(u(pc)));pc+=4;break;
            case Op::IW_Notify:
                check(player && frame==1 && stack.size()==2 && get<string>(pop())==self &&
                      unsigned(get<int>(pop()))==0xf0078f48,"Unknown Beast event");
                out.manaEmpty=true;--frame;break;
            case Op::IW_EvalSelfFieldVar:
                aligned(4);check(player,"Unknown player");
                if(u(pc)==0x5e82a563)stack.emplace_back(out.beastCharges);
                else if(u(pc)==0x39f3c137)stack.emplace_back(out.mana);
                else throw runtime_error("Unsupported player read");
                pc+=4;break;
            case Op::Minus:case Op::Plus:case Op::GreaterThan:case Op::LessThanOrEqualTo:{
                auto rhs=pop(),lhs=pop();
                float a=number(lhs),b=number(rhs);
                if(op==Op::GreaterThan)stack.emplace_back(int(a>b));
                else if(op==Op::LessThanOrEqualTo)stack.emplace_back(int(a<=b));
                else if(holds_alternative<int>(rhs) && holds_alternative<int>(lhs))
                    stack.emplace_back(int(op==Op::Plus?a+b:a-b));
                else stack.emplace_back(op==Op::Plus?a+b:a-b);
                break;
            }
            case Op::GetUndefined:stack.emplace_back(monostate{});break;
            case Op::NotEqual:{
                auto rhs=get<string>(pop());
                stack.emplace_back(int(get<string>(pop())!=rhs));break;
            }
            case Op::GetResolveFunction:{
                auto f=calls.at(site);
                aligned(8);
                check((f.type==1 || f.type==33) && pc+8<=stop && u(pc)==f.symbol,"Invalid function reference");
                pc+=8;
                // Only execute the variable declarations in shared startup.
                // FX setup and the global drop monitor are not implemented.
                if(symbol==0xc35e6aab && f.symbol==0x4a83af2b && f.space==0x22646992)return;
                stack.emplace_back(Function{f.symbol,f.space});break;
            }
            case Op::GetZero:stack.emplace_back(0);break;
            case Op::GetString:
                aligned(4);
                check(strings.contains(pc) && strings.at(pc)==u(pc),"Missing string relocation");
                stack.emplace_back(pathAt(b,u(pc)));pc+=4;break;
            case Op::EmptyArray:stack.emplace_back(Array::ByName);break;
            case Op::EvalLocalVariableCached:
                stack.push_back(locals.at(field<uint8_t>(b,pc)));pc+=2;break;
            case Op::EvalLocalVariableRefCached:
                target=Ref::Local;ref=field<uint8_t>(b,pc);pc+=2;break;
            case Op::IW_EvalSelfFieldVarRef:
            case Op::IW_EvalLevelFieldVariableRef:
                target=op==Op::IW_EvalSelfFieldVarRef?Ref::Self:Ref::Level;
                aligned(4);ref=u(pc);pc+=4;break;
            case Op::IW_EvalLevelFieldVariable:
                aligned(4);check(districtArray && u(pc)==districtArray,"Unknown level array");
                pc+=4;stack.emplace_back(Array::ByName);break;
            case Op::EvalArrayRef:
                check(target==Ref::Level && ref==districtArray,"Invalid array reference");
                target=Ref::Element;key=get<string>(pop());break;
            case Op::SetVariableField:{
                auto value=pop();
                switch(target) {
                case Ref::Local:locals.at(ref)=value;break;
                case Ref::Element:named[key]=get<Entity>(value);break;
                case Ref::Self:
                    check(!self.empty(),"Missing district receiver");
                    if(!player)out.districtFields[self][ref]=get<int>(value);
                    else if(ref==0x5e82a563)out.beastCharges=get<int>(value);
                    else if(ref==0x39f3c137)out.mana=number(value);
                    else throw runtime_error("Unsupported player write");
                    break;
                case Ref::Level:
                    if(holds_alternative<Array>(value))districtArray=ref;
                    else fields[ref]=get<int>(value);
                    break;
                default:throw runtime_error("Missing assignment target");
                }
                target=Ref::None;break;
            }
            case Op::FirstArrayKey:
            case Op::NextArrayKey:{
                check(get<Array>(pop())==Array::Entities,"Unknown iterator source");
                int prev=op==Op::FirstArrayKey?-1:get<int>(pop());
                check(prev>=-1 && prev<4096,"Invalid district key");
                if(size_t(prev+1)<entities)stack.emplace_back(prev+1);
                else stack.emplace_back(monostate{});
                break;
            }
            case Op::EvalArray:
                if(get<Array>(pop())==Array::Entities) {
                    unsigned i=get<int>(pop());
                    check(i<entities,"Missing map entity");
                    stack.emplace_back(Entity{i});
                } else {
                    auto it=named.find(get<string>(pop()));
                    if(it!=named.end())stack.emplace_back(it->second);
                    else stack.emplace_back(monostate{});
                }
                break;
            case Op::CastFieldObject:
                check(!stack.empty() && holds_alternative<Entity>(stack.back()),"Invalid script object");break;
            case Op::EvalFieldVariable:
                aligned(4);check(u(pc)==0xcaae374e,"Unknown district attribute");pc+=4;
                check(!grapple,"Invalid grapple field");
                stack.emplace_back(districts[get<Entity>(pop()).index]);break;
            case Op::IsDefined:stack.emplace_back(int(!holds_alternative<monostate>(pop())));break;
            case Op::Jump:case Op::JumpOnTrue:case Op::JumpOnFalse:{
                int offset=field<int16_t>(b,pc);pc+=2;
                if(op==Op::Jump || bool(get<int>(pop()))==(op==Op::JumpOnTrue)) {
                    auto dest=int64_t(pc)+offset;
                    check(dest>=int64_t(begin) && dest<int64_t(stop) && !(dest&1),"Invalid script jump");
                    pc=size_t(dest);
                }
                break;
            }
            case Op::IW_GetLevel:level=true;break;
            case Op::SingleEndOn:
                check(level && !self.empty() && !frame,"Bad endon receiver");
                endOn=get<string>(pop());level=false;break;
            case Op::ScriptMethodCall:
            case Op::ScriptMethodThreadCall:
            case Op::ScriptFunctionCall:{
                auto f=calls.at(site);
                string receiver;
                bool quest=self=="@key";
                int hook=-1;
                if(grapple && op==Op::ScriptMethodCall)hook=int(get<Entity>(pop()).index);
                if(quest && op==Op::ScriptMethodCall && !level) {
                    receiver=get<string>(pop());
                    check(receiver=="quest_key_pickup","Unknown quest receiver");
                }
                if(op==Op::ScriptMethodThreadCall && !level) {
                    check(!grapple,"Invalid grapple thread");
                    receiver=districts[get<Entity>(pop()).index];
                }
                ++pc;aligned(8);
                check(frame && stack.size()==f.arity && pc+8<=stop && u(pc)==f.symbol,
                      "Bad map function call");
                pc+=8;
                reverse(stack.begin(),stack.end());
                auto str=[&](int i){return get<string>(stack.at(i));};
                auto num=[&](int i){return get<int>(stack.at(i));};
                Value result=0;
                if(grapple && hook>=0) {
                    if(f.space==0x71e9cb84 && f.symbol==0x74d6b22f) {
                        check(str(0)=="bminteract" && num(1)==3 && pendingHook<0,"Bad grapple client field");
                        pendingHook=hook;
                    } else {
                        check(f.space==0xbcfa45b0 && f.symbol==0x422037f5 && !f.arity && pendingHook==hook &&
                              out.hookReady.at(hook)<0,"Unknown grapple registration");
                        out.hookReady[hook]=readyTime;
                        pendingHook=-1;
                    }
                } else if(quest) {
                    if(level && f.space==0xad23e503 && f.symbol==0x1ab5ebec) {
                        check(str(0)=="initial_blackscreen_passed","Unknown quest startup signal");
                    } else if(f.space==0x1f61c67f && f.symbol==0x6ada35ba) {
                        check(str(0)=="quest_key_pickup" && str(1)=="targetname","Unknown quest entity");
                        result=str(0);
                    } else if(f.space==0x1f61c67f && f.symbol==0x1e9a18ce) {
                        check(out.keyVisible && str(0)=="quest_key_pickup","Invalid key registration");
                    } else {
                        check(!receiver.empty(),"Missing key receiver");
                        if(f.space==0x1f61c67f && f.symbol==0x8c8e79fe)out.keyVisible=false;
                        else if(f.space==0x1f61c67f && f.symbol==0x48f26766)out.keyVisible=true;
                        else if(f.space==0x1f61c67f && f.symbol==0x4f87e1b9)check(num(0)==-1,"Unexpected key mask");
                        else if(f.space==0x71e9cb84 && f.symbol==0x74d6b22f && str(0)=="item_glow_fx")
                            out.keyGlow=num(1)!=0;
                        else if(f.space==0x1fb6a2e5 && f.symbol==0x43718187)out.keyAnimation=str(0);
                        else throw runtime_error("Unsupported quest key method");
                    }
                } else if(player && level && f.space==0xad23e503 && f.type==4 && f.arity==1) {
                    check((f.symbol==0x1ab5ebec && str(0)=="initial_players_connected") ||
                          (f.symbol==0x7922262b && str(0)=="solo_game"),"Unknown solo flag");
                    result=1;
                } else if(f.space==0x52bfb19e && f.symbol==0xaa966a7e && f.type==2) {
                    out.settings[str(0)]=num(1);
                } else if(f.space==0x22646992 && f.type==2) {
                    auto& pickup=out.pickups[str(0)];
                    if(f.symbol==0x3d5f6a1f) {
                        auto fn=get<Function>(stack.at(1));
                        check(fn.space==u(u(32)+12),"Foreign pickup callback");
                        pickup.callback=fn.symbol;
                    } else if(f.symbol==0x1be071ae) {
                        auto fn=get<Function>(stack.at(3));
                        check(fn.space==f.space && fn.symbol==0xd1b42977,"Unknown pickup predicate");
                        pickup.model=str(1);pickup.label=str(2);
                        if(f.arity==11)pickup.duration=out.settings.at(str(9));
                    } else throw runtime_error("Unknown power-up registration");
                } else if(f.type==34 && f.symbol==0x6f1ebe57 && str(0)=="g_gametype") {
                    result=string("zclassic");
                } else if(f.type==34 && f.symbol==0x57b2be45 && str(0)=="zclassic") {
                    result=str(0); // Already lowercase.
                } else if(f.space==0x71e9cb84 && f.symbol==0x50f16166 && f.type==2) {
                    // Nuke client-field registrations. Solo has no replicated counter.
                    check(str(1)=="zm_nuked" && str(4)=="counter","Unknown client field");
                } else if(f.space==0x74c57fc0 && f.symbol==0x023ee6fc && f.type==2 && !level &&
                   op==Op::ScriptFunctionCall && !f.arity) {
                    result=1; // The perk module queries whether this is a solo match.
                } else if(f.space==0x98109a33 && f.type==2 && !level && op==Op::ScriptFunctionCall) {
                    switch(f.symbol) {
                    case 0x8cbcc300:out.links.push_back({str(0),str(1),str(2),num(3),num(4),num(5)});break;
                    case 0x0faf6173:out.triggers.emplace_back(str(0),str(1));break;
                    case 0x5b838094:out.zones[str(0)]=num(1);break;
                    case 0x3d1207e5:out.initial.push_back(str(0));break;
                    default:throw runtime_error("Unsupported zone binding");
                    }
                } else if(op==Op::ScriptMethodThreadCall && f.space==0xbcfa45b0 && f.type==37) {
                    run(f.symbol,depth+1,stack,receiver);
                } else if(op==Op::ScriptFunctionCall && f.space==0xbcfa45b0 && f.type==34) {
                    if(f.symbol==0x99201f25) {
                        check(str(0)==(grapple?"grapple_target":"district_area") && str(1)=="targetname","Unsupported entity query");
                        result=Array::Entities;
                    } else if(f.symbol==0x34cf312d) {
                        run(f.symbol,depth+1,stack,self);
                        if(out.waits.contains(self)){save();return;}
                    } else if(f.symbol==0x84970cc4) {
                        result=vector<string>{str(0),str(1)};
                    } else throw runtime_error("Unsupported local function");
                } else if(op==Op::ScriptMethodCall && depth && level && f.space==0xad23e503 && f.type==4) {
                    if(f.symbol==0x7922262b) {
                        result=int(signals && signals->contains(str(0)));
                    } else if(self.empty()) {
                        check(f.symbol==0x1ab5ebec && str(0)=="zones_initialized" &&
                              !out.links.empty() && !out.initial.empty(),"Unexpected level wait");
                        out.initialized=true;
                    } else {
                        check(f.symbol==0x1ab5ebec || f.symbol==0x8870cfa8,"Unknown flag method");
                        auto required=f.symbol==0x1ab5ebec?vector<string>{str(0)}:get<vector<string>>(stack.at(0));
                        if(!signals || !all_of(required.begin(),required.end(),[&](auto& k){return signals->contains(k);})) {
                            check(frame==1,"Unexpected nested script wait");
                            auto& task=out.waits[self];
                            task.required=std::move(required);task.endOn=endOn;
                            save();return;
                        }
                    }
                } else throw runtime_error("Unsupported script call");
                --frame;level=false;stack={result};break;
            }
            case Op::DecTop:check(!stack.empty(),"Empty script stack");stack.pop_back();break;
            case Op::Return:
                check(!frame && stack.size()==1 && target==Ref::None,"Invalid script return");
                returnValue=get<int>(pop());return;
            case Op::End:check(stack.empty() && !frame && target==Ref::None,"Unfinished map call");return;
            }
        }
        throw runtime_error("Missing GSC end");
    }
};
} // namespace

MapProgram bootZod(int fd,int sharedFd,const vector<string>& districts,size_t hooks) {
    auto modules=readModules(fd);
    MapProgram out;
    out.code=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod.gsc").bytecode));
    Machine server(*out.code,out,out.serverFields);
    Machine client(modules.at("scripts/zm/zm_zod.csc").bytecode,out,out.clientFields);
    server.districts=districts;
    server.run(0x8e134dbe);
    client.run(0x8e134dbe);
    server.run(0xaec34876);
    check(hooks && hooks<=128,"Bad grapple target count");
    out.hookReady.assign(hooks,-1);
    server.run(0x44f3945c);
    for(float time:out.hookReady)check(time>=0,"Grapple target not initialized");
    Machine revive(modules.at("scripts/zm/_zm_perk_quick_revive.gsc").bytecode,out,out.serverFields);
    revive.run(0x72474405);
    out.revivePrice=revive.returnValue;
    {
        auto shared=readModules(sharedFd);
        Machine settings(shared.at("scripts/zm/_zm_powerups.gsc").bytecode,out,out.serverFields);
        settings.run(0xc35e6aab);
    }
    for(string key:{"full_ammo","double_points","insta_kill","nuke"}) {
        auto& module=modules.at("scripts/zm/_zm_powerup_"+key+".gsc");
        Machine reg(module.bytecode,out,out.serverFields);
        reg.run(0x8c87d8eb);
        auto& p=out.pickups.at(key);
        check(p.callback && p.model.starts_with("p7_zm_power_up_") && !p.label.empty() &&
              p.duration>=0 && p.duration<600,"Invalid power-up registration");
    }
    out.beastCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/_zm_altbody_beast.gsc").bytecode));
    Machine beast(*out.beastCode,out,out.serverFields);
    beast.run(0xeaa5b495,0,{},"@solo");
    check(out.mana==1 && out.beastCharges==3,"Unexpected solo Beast setup");
    out.questCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod_quest.gsc").bytecode));
    Machine quest(*out.questCode,out,out.serverFields);
    quest.run(0x8ac925ef,0,{},"@key");
    check(out.revivePrice>0 && out.revivePrice<10000,"Invalid perk price");
    check(out.initialized && out.waits.size()==3,"Incomplete map setup");
    return out;
}

void MapProgram::revealKey() {
    check(questCode && !keyVisible,"Invalid Summoning Key event");
    Machine vm(*questCode,*this,serverFields);
    vm.run(0x849636ef,0,{},"@key");
    check(keyVisible && keyGlow && keyAnimation=="p7_fxanim_zm_zod_summoning_key_idle_anim",
          "Incomplete Summoning Key setup");
}

void MapProgram::changeCharges(int delta) {
    check(beastCode && (delta==1 || (delta==-1 && beastCharges>0)),"Invalid Beast charge change");
    Machine vm(*beastCode,*this,serverFields);
    vm.run(delta>0?0x20873276:0xcf361e94,0,{abs(delta)},"@solo");
}
void MapProgram::changeMana(float delta) {
    check(beastCode && isfinite(delta) && abs(delta)<=1,"Invalid Beast mana change");
    if(delta>0)manaEmpty=false;
    Machine vm(*beastCode,*this,serverFields);
    vm.run(delta>0?0xd60ab790:0xbd84f46,0,{abs(delta)},"@solo");
}

void MapProgram::resumeDistricts(const set<string>& flags) {
    for(auto it=waits.begin();it!=waits.end();) {
        auto& task=it->second;
        bool cancel=!task.endOn.empty() && flags.contains(task.endOn);
        if(!cancel && !all_of(task.required.begin(),task.required.end(),
                              [&](auto& k){return flags.contains(k);})) {++it;continue;}
        auto self=it->first;
        auto frames=std::move(task.frames);
        it=waits.erase(it);
        check(code && frames.size()==2,"Invalid district continuation");
        Machine vm(*code,*this,serverFields);
        vm.signals=&flags;
        // An endon unwinds the waiting helper. Its caller still has to run
        // the final assignment to the district entity.
        if(!cancel)vm.run(frames[0].symbol,3,{},self,&frames[0]);
        if(waits.contains(self))waits.at(self).frames.push_back(std::move(frames[1]));
        else vm.run(frames[1].symbol,2,{},self,&frames[1]);
    }
}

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
