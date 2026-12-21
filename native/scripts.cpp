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
    Divide,Multiply,LessThan,SuperEqual,Inc,ClassFunctionCall,GetTime,VectorConstant,VectorScale,
    Switch,EvalFieldVariableRef,ShiftLeft,BitOr,BitNot,BitAnd,Dec,SuperNotEqual,SizeOf,ScriptThreadCall,
    Wait,DevblockBegin,IW_SingleEndon,IW_SingleWaitTill,IW_SetWaittillVariableFieldCached,
    ClearParams,JumpOnFalseExpr,JumpOnTrueExpr,Equal,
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
    case 0x18df:return Op::IW_EvalLevelFieldVariable;
    case 0x16a4:return Op::IsDefined;
    case 0x1aa3:return Op::JumpOnTrue;
    case 0x193:return Op::EmptyArray;
    case 0xda4:return Op::IW_EvalLevelFieldVariableRef;
    // Transformer setup, damage monitor and Beast weapon filter.
    case 0x49f:case 0x3fa:case 0x45a:case 0xb17:return Op::SafeCreateLocalVariables;
    case 0x14e0:case 0x154b:case 0x1264:return Op::IW_GetLevel;
    case 0x1a4a:case 0x82c:case 0x178c:case 0xf93:case 0x1737:case 0xcba:case 0x1d3e:return Op::ScriptMethodCall;
    case 0x1022:case 0x1f66:case 0x12ca:case 0x114c:case 0xbb7:case 0x557:case 0x9d9:case 0x3da:case 0x99b:case 0xffe:return Op::EvalLocalVariableRefCached;
    case 0x12bc:case 0x16e3:case 0x58b:case 0x1f0d:case 0x5fa:return Op::SetVariableField;
    case 0x285:case 0x890:case 0x116:case 0x1c26:case 0x12af:case 0xfb6:case 0x9bb:case 0x153c:case 0x849:case 0xccc:case 0xfd0:case 0xfd3:case 0xd4:case 0x1fe4:return Op::EvalLocalVariableCached;
    case 0x1ee3:case 0xc45:return Op::FirstArrayKey;
    case 0xee6:case 0x988:case 0x19ec:case 0x1030:case 0x163a:case 0x73b:case 0x8bc:case 0x171f:return Op::IsDefined;
    case 0x909:case 0x76a:case 0xaf7:case 0x1ecc:case 0x1ec:case 0x1ed6:case 0x1e16:return Op::JumpOnFalse;
    case 0x149b:case 0x805:case 0x1c1e:return Op::EvalArray;
    case 0xc1b:case 0x1b65:return Op::NextArrayKey;
    case 0x136c:return Op::CastFieldObject;
    case 0xa4a:return Op::EvalFieldVariable;
    case 0x389:case 0x96e:case 0x1906:return Op::ScriptMethodThreadCall;
    case 0x1cfc:return Op::GetFloat;
    case 0x9f7:return Op::Wait;
    case 0x4fa:case 0x1cf3:case 0x7d:case 0x89f:return Op::Jump;
    case 0x113f:return Op::DevblockBegin;
    case 0x1357:case 0x184f:return Op::IW_EvalSelfFieldVar;
    case 0x15a5:case 0xd4b:case 0x1172:case 0x215:case 0x1395:case 0x1777:case 0xc7a:case 0x13fb:case 0x11be:case 0x14bf:return Op::GetSelf;
    case 0x6da:return Op::Plus;
    case 0x6db:case 0x1f75:case 0xb8d:return Op::GetHash32;
    case 0x5b6:return Op::IW_SingleEndon;
    case 0x1091:return Op::IW_SingleWaitTill;
    case 0x1b01:case 0x8c9:case 0x9ea:case 0x1a6c:case 0x7f3:case 0x1157:case 0x1a1c:return Op::IW_SetWaittillVariableFieldCached;
    case 0xc:return Op::ClearParams;
    case 0x5e2:case 0x17b5:return Op::JumpOnFalseExpr;
    case 0x8c3:return Op::GreaterThan;
    case 0x7f0:return Op::IW_Notify;
    case 0x12b:case 0x27:return Op::IW_EvalLevelFieldVariable;
    case 0xa0b:case 0x917:return Op::JumpOnTrue;
    case 0x2a3:case 0xc16:case 0x8e3:return Op::Return;
    case 0x1553:case 0x19bd:case 0xd57:return Op::Equal;
    case 0xd0a:case 0x183e:return Op::JumpOnTrueExpr;
    case 0x490:case 0x7d8:case 0xe9f:case 0x190e:case 0x1c68:case 0x56f:return Op::Plus;
    case 0x7d1:return Op::IW_GetLevel;
    case 0x6bd:case 0xd50:case 0x1427:case 0x18f5:return Op::ScriptMethodCall;
    case 0x55a:case 0x1254:case 0x13cf:case 0x1f16:return Op::GetFloat;
    case 0x844:case 0x17e9:return Op::Wait;
    case 0x1e3d:case 0x7b1:return Op::SafeCreateLocalVariables;
    case 0x6ba:case 0x1143:case 0x115c:return Op::EvalLocalVariableCached;
    case 0x6e5:case 0xdca:case 0x1351:case 0x1592:case 0x1ce4:case 0x1f99:case 0x1458:return Op::EvalLocalVariableRefCached;
    case 0xb57:return Op::JumpOnFalse;
    case 0xc73:return Op::Switch;
    case 0xdbf:case 0xdee:case 0xe51:return Op::Jump;
    case 0x6ef:case 0xab3:case 0xdba:case 0x1f3e:return Op::CastFieldObject;
    case 0x84:case 0x4c0:return Op::EvalFieldVariable;
    case 0xe7d:case 0x1960:return Op::EvalFieldVariableRef;
    case 0xcd7:case 0x1897:return Op::SafeCreateLocalVariables;
    case 0x815:case 0xe19:case 0x11d4:return Op::EvalLocalVariableRefCached;
    case 0x110:return Op::SetVariableField;
    case 0xea6:return Op::Switch;
    case 0x11c8:case 0x1307:case 0x1ca5:case 0x1e99:return Op::Jump;
    case 0xfbc:return Op::GetSelf;
    case 0x1489:case 0x170d:case 0x1d74:return Op::ScriptMethodCall;
    case 0xe62:case 0x1fdf:return Op::Plus;
    case 0x3b8:case 0x19c5:case 0x1ba5:return Op::IW_GetLevel;
    case 0x20b:case 0x75c:case 0x797:return Op::EvalLocalVariableCached;
    case 0xc03:case 0x158b:case 0x1dec:return Op::IW_GetLevel;
    case 0x1ab:case 0xf03:case 0x171d:case 0x1a86:return Op::EvalLocalVariableRefCached;
    case 0x55d:case 0x1980:return Op::SetVariableField;
    case 0x39a:return Op::JumpOnFalse;
    case 0x268:case 0x1dde:return Op::ShiftLeft;
    case 0xa7f:return Op::BitOr;
    case 0x1c22:return Op::Jump;
    case 0x162b:return Op::BitNot;
    case 0x75:return Op::BitAnd;
    case 0xfa0:return Op::Switch;
    case 0x576:case 0x1428:case 0x17b9:return Op::Return;
    case 0x1bce:return Op::ScriptFunctionCall;
    case 0x172a:return Op::Plus;
    case 0x4b0:case 0x87b:return Op::IW_EvalLevelFieldVariable;
    case 0x14d8:return Op::SuperNotEqual;
    case 0x10c5:return Op::GetZero;
    case 0x1234:return Op::IW_EvalLevelFieldVariableRef;
    case 0x78:case 0x301:case 0x9b9:return Op::GetFloat;
    case 0x6f6:case 0x895:case 0x114b:case 0x1447:return Op::Wait;
    case 0x1517:return Op::Dec;
    case 0x1c46:return Op::ScriptMethodThreadCall;
    case 0x185:case 0x184a:return Op::EmptyArray;
    case 0x1c87:return Op::FirstArrayKey;
    case 0x1295:case 0x164a:case 0x175a:return Op::IsDefined;
    case 0x63c:return Op::EvalArray;
    case 0x44f:return Op::NextArrayKey;
    case 0x8c0:return Op::GetResolveFunction;
    case 0x10ba:return Op::CastFieldObject;
    case 0xe3:return Op::EvalFieldVariableRef;
    case 0x810:case 0x1fe0:return Op::JumpOnTrue;
    case 0xaba:return Op::SizeOf;
    case 0xf97:return Op::EvalArrayRef;
    case 0x7fd:return Op::ScriptThreadCall;
    // Canals item grate
    case 0x1b81:return Op::ScriptMethodCall;
    case 0x912:return Op::IsDefined;
    case 0x1af6:return Op::NextArrayKey;
    case 0x5fc:return Op::EvalFieldVariable;
    case 0x1d65:return Op::GetFloat;
    case 0x17f:return Op::VectorConstant;
    case 0x4d2:return Op::VectorScale;
    case 0x7d4:return Op::Minus;
    case 0xe07:return Op::EvalLocalVariableRefCached;
    case 0x14b:return Op::Jump;
    // Ritual duration method and defend-area threads
    case 0x13c3:return Op::SafeCreateLocalVariables;
    case 0xad7:case 0x16b8:return Op::IW_EvalSelfFieldVarRef;
    case 0xdce:return Op::Divide;
    case 0x308:return Op::GetFloat;
    case 0xea0:return Op::Multiply;
    case 0x336:case 0x80c:case 0x958:case 0x1b6b:return Op::SafeCreateLocalVariables;
    case 0x5e6:case 0xbd0:case 0x1dab:return Op::DevblockBegin;
    case 0x6c4:case 0xd82:return Op::GetZero;
    case 0x109:case 0x2f4:case 0x321:case 0x68e:case 0x1158:case 0x135e:case 0x1410:return Op::IW_EvalSelfFieldVarRef;
    case 0x950:case 0x1273:case 0x1962:return Op::SetVariableField;
    case 0xcc:case 0x81f:case 0x8a9:case 0xa08:case 0xda0:case 0xdac:case 0x14b4:case 0x1611:case 0x18f6:case 0x1911:case 0x1a9c:case 0x1b39:case 0x1c6b:case 0x1cdf:return Op::IW_EvalSelfFieldVar;
    case 0xa25:case 0xc75:return Op::EmptyArray;
    case 0x6cc:case 0xa7e:case 0x1a12:case 0x1bb2:case 0x1c19:case 0x1db9:return Op::IW_EvalLevelFieldVariable;
    case 0x57d:case 0x14bc:case 0x1941:case 0x1e07:return Op::SizeOf;
    case 0x194:case 0x446:case 0x4c3:case 0x896:case 0x1279:case 0x12cf:case 0x1828:case 0x1915:case 0x1b64:case 0x1d4e:return Op::EvalLocalVariableRefCached;
    case 0x287:case 0x596:case 0x664:case 0x767:case 0x8a6:case 0x98c:case 0x10af:case 0x13e4:case 0x14a1:case 0x1f4d:return Op::EvalLocalVariableCached;
    case 0x10df:return Op::Divide;
    case 0x783:case 0x1c2b:return Op::GetFloat;
    case 0x2f5:return Op::Multiply;
    case 0x41d:case 0x5f8:case 0x1640:case 0x17a6:return Op::LessThan;
    case 0xc0:case 0x1a5:case 0x3de:case 0x5e4:case 0x680:case 0x7c1:case 0xd66:case 0x1b00:case 0x1b3e:case 0x1c95:return Op::JumpOnFalseExpr;
    case 0x3f4:case 0x11ea:return Op::GreaterThan;
    case 0x17a:case 0x1df:case 0x20d:case 0x54e:case 0x785:case 0xcb7:case 0xce6:case 0x1078:case 0x10cf:case 0x112d:case 0x1539:case 0x1874:case 0x1cb6:case 0x1dc3:return Op::JumpOnFalse;
    case 0x1289:return Op::FirstArrayKey;
    case 0x4b4:case 0x4c6:case 0xe2e:case 0x1a7a:return Op::IsDefined;
    case 0x4b1:case 0xa41:case 0xccf:case 0x1e5a:return Op::EvalArray;
    case 0x106:case 0x1feb:return Op::NextArrayKey;
    case 0x32d:case 0x1072:case 0x1156:case 0x1de4:return Op::JumpOnTrue;
    case 0x25f:case 0x541:case 0x5ac:case 0xc51:case 0x131b:case 0x1436:case 0x18b3:case 0x1f22:return Op::Jump;
    case 0x3f:case 0x5b8:case 0x668:case 0x756:case 0x7c0:case 0x8cd:case 0x9d4:case 0xacd:case 0x10e3:case 0x14a6:case 0x1f5f:return Op::CastFieldObject;
    case 0xea2:case 0x100f:case 0x1684:case 0x19b8:case 0x19e6:case 0x1b45:case 0x1c2a:return Op::EvalFieldVariable;
    case 0xbc5:case 0xde5:case 0x1413:case 0x141b:case 0x18be:case 0x1bd8:case 0x1f81:case 0x1ff0:return Op::ScriptMethodThreadCall;
    case 0x40c:case 0x77f:case 0xade:case 0xaff:case 0x10ac:case 0x14fa:return Op::EvalFieldVariableRef;
    case 0x29d:case 0x5ec:return Op::GetSelf;
    case 0x1b:case 0xd8:case 0x226:case 0x2df:case 0x476:case 0xa07:case 0x197f:case 0x1a33:case 0x1aee:case 0x1baf:case 0x1e0a:case 0x1fcc:return Op::ScriptMethodCall;
    case 0x3ac:case 0x3b5:case 0x4fc:case 0x9a3:case 0xa82:case 0xf7f:case 0x118d:case 0x1409:case 0x1608:case 0x18d3:case 0x19b3:case 0x1a60:case 0x1bc0:case 0x1e3c:case 0x1f26:case 0x1f3d:return Op::Plus;
    case 0x923:return Op::Minus;
    case 0x8c8:case 0xebc:case 0x176a:return Op::Wait;
    case 0x281:case 0x8b8:case 0x94d:case 0x9c7:case 0xa60:case 0xb36:case 0x1206:case 0x146f:case 0x148e:case 0x16e1:case 0x178f:case 0x1825:case 0x18e9:case 0x1ccc:case 0x1e61:case 0x1eba:case 0x1f59:return Op::Equal;
    case 0x304:case 0x324:case 0x42c:case 0xac1:case 0xb86:case 0xce1:case 0xfb8:case 0x1132:case 0x13de:case 0x16dd:case 0x1815:case 0x1917:case 0x1b6a:case 0x1ccb:case 0x1e3f:return Op::Return;
    case 0x1ae:case 0x327:case 0x5cc:case 0x725:case 0xc70:case 0x1037:case 0x122c:case 0x193b:case 0x1b07:case 0x1cc6:return Op::IW_GetLevel;
    case 0x136b:case 0x16a7:case 0x1f70:return Op::IW_Notify;
    case 0x7e5:case 0x1ce0:return Op::SuperEqual;
    case 0x2aa:case 0x781:case 0xab9:case 0x11e5:case 0x1ace:return Op::IW_EvalLevelFieldVariableRef;
    case 0x124:case 0x30e:case 0x1a51:return Op::Switch;

    // Shared Zombies round spawn interval
    case 0x246:return Op::EvalLocalVariableCached;
    case 0x9c5:return Op::GreaterThan;
    case 0x1f19:return Op::JumpOnFalse;
    case 0x5a8:return Op::EvalLocalVariableRefCached;
    case 0xafc:case 0x1226:case 0x17fe:case 0x1e58:return Op::GetFloat;
    case 0x1ed2:return Op::IW_EvalLevelFieldVariable;
    case 0x115b:return Op::Switch;
    case 0x6f9:case 0xf26:case 0x10a9:case 0x1365:return Op::Jump;
    case 0xc2:return Op::LessThan;
    case 0x1aaf:return Op::Multiply;
    case 0x465:return Op::LessThanOrEqualTo;
    case 0x9fa:return Op::Inc;
    case 0x1e29:return Op::Return;
    case 0x1cf0:return Op::GetTime;
    case 0xb7e:return Op::ClassFunctionCall;
    case 0x14c0:return Op::Inc;
    case 0x1e7c:return Op::NotEqual;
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
    float interval=0;
    static constexpr unsigned roundInterval=0x6a46e950;
    using Site=MapProgram::Site;
    MapProgram::Memento& memento;
    MapProgram::Ambush& guards;
    const string character;
    Machine(View bytes,MapProgram& program,map<uint32_t,int>& vars,Site site=Site::Magician):
        b(bytes),out(program),fields(vars),
        memento(site==Site::Detective?out.badge:out.crane),
        guards(site==Site::Detective?out.badgeAmbush:out.ambush),
        character(site==Site::Detective?"detective":"magician") {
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
    static constexpr unsigned crane=0x661aecc,drop=0xc2c28545,keepers=0x984725d6,canal=0xacc8367d;
    static constexpr unsigned beginRite=0x79c39bdd,success=0x96a27419,failure=0xa9f5d007;
    static constexpr unsigned defend=0x76c664d9,wave=0xdab6014d,duration=0xd9a5609b;
    struct Entity {unsigned index;};
    static constexpr unsigned pickupSound=0x9708cb71,ritualReady=0xf8bb3971;
    static constexpr unsigned portal=0x12370901,ritualIndex=0xb4c88128;
    int portalBits=0;
    struct PlacementField {unsigned hash;};
    enum class Array {Entities,ByName,Settings,Areas,Order,Spawner};
    struct Function {unsigned symbol,space;};
    using Group=vector<Entity>;
    // The grate script only uses vertical vectors. Keep its target relative
    // to the brush origin so rendering and collision use the map placement.
    struct Vertical {float z;};
    using Value=variant<monostate,int,string,Entity,Array,vector<string>,Function,float,PlacementField,Group,Vertical>;
    span<const string> districts;
    map<string,Entity> named;
    unsigned districtArray=0;
    vector<Value> event;
    bool triggered=false;
    static constexpr unsigned setup=0xeec8fd1e,transformer=0x7734548b,monitor=0xc5c7aef3,lightning=0x4c03fac9;

    void run(unsigned symbol,unsigned depth=0,vector<Value> args={},string self={},
             const MapProgram::Frame* resume=nullptr,unsigned boxIndex=~0u) {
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
        auto& rt=out.currentRitual();
        bool outcome=symbol==success || symbol==failure;
        bool rite=outcome || symbol==beginRite;
        bool defense=symbol==defend || symbol==wave || symbol==0x27323b36;
        enum class Ref {None,Local,Level,Self,Element,Placement,Callback,Append,Inside,ExitDistance,Guard,Relic};
        Ref target=Ref::None;
        string key;
        if(resume) {
            check(resume->pc>=begin && resume->pc<stop && !(resume->pc&1),"Bad script return address");
            pc=resume->pc;
            for(auto& value:resume->locals)locals.emplace_back(value);
            // A suspended method supplies a return value. An opcode Wait does not.
            if(symbol!=crane || !out.crane.state)stack.emplace_back(0);
        }
        auto save=[&](){
            // Both suspended exports have only string parameters as locals.
            MapProgram::Frame saved{symbol,pc,{}};
            for(auto& value:locals)saved.locals.push_back(get<string>(value));
            out.waits.at(self).frames.push_back(std::move(saved));
        };
        if(symbol==drop && memento.pc) {
            check(memento.pc>begin && memento.pc<stop && !(memento.pc&1),"Invalid memento continuation");
            pc=memento.pc;memento.pc=0;
            locals.resize(6);locals[5]=args.at(0);locals[3]=character;
        }
        if(symbol==keepers && guards.pc) {
            // The spawner and character name are the only live locals at
            // the found flag. Resume once and schedule each timed effect.
            check(guards.pc>=begin && guards.pc<stop && !(guards.pc&1) &&
                  guards.start>=0,"Invalid Keeper continuation");
            pc=guards.pc;guards.pc=0;
            locals.resize(10);locals[9]=guards.district;locals[8]=Entity{2};
            stack.emplace_back(0);
        }
        // Only the district survives the outcome delay. Both defense
        // loops overwrite all temporaries on their next iteration.
        if(defense || outcome) {
            auto& saved=outcome?rt.outcomePC:symbol==defend?rt.defensePC:rt.spawnPC;
            if(saved) {
                check(saved>begin && saved<stop && !(saved&1),"Invalid ritual continuation");
                pc=saved;saved=0;
                locals.resize(symbol==defend?8:symbol==wave?3:symbol==success?4:1);
                if(outcome)locals.back()=args.at(0);
            }
        }
        const bool player=self=="@solo";
        const bool grapple=symbol==0x44f3945c;
        const bool boxes=symbol==setup || symbol==transformer || symbol==monitor;
        auto box=boxIndex==~0u?nullptr:&out.switches.at(boxIndex);
        size_t entities=boxes?out.switches.size():grapple?out.hookReady.size():districts.size();
        if(symbol==keepers)entities=2;
        if(symbol==defend || symbol==roundInterval || symbol==canal)entities=1;
        if(symbol==canal && out.grate.pc) {
            check(out.grate.pc>begin && out.grate.pc<stop && !(out.grate.pc&1),"Invalid grate continuation");
            pc=out.grate.pc;out.grate.pc=0;
            locals.resize(5);locals[4]=Array::Entities;
            stack.emplace_back(0);
        }
        // The monitor retains just the trigger at its first damage wait.
        // The transformer also has a circuit number live at its flag wait.
        size_t param=0;
        if(box && (symbol==monitor || symbol==transformer)) {
            size_t saved=symbol==monitor?box->damagePC:box->powerPC;
            if(saved) {
                check(saved>begin && saved<stop && !(saved&1),"Invalid switch continuation");
                pc=saved;
                locals.resize(symbol==monitor?15:2);
                locals.back()=Entity{boxIndex};
                if(symbol==transformer) {
                    locals[0]=box->binding.circuit;
                    stack.emplace_back(0);
                }
            }
        }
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
            case Op::DevblockBegin:{
                size_t next=pc+2+h(pc);
                check(next<stop && !(next&1),"Bad development block");
                pc=next;break;
            }
            case Op::IW_SingleEndon:case Op::IW_SingleWaitTill:{
                check(box && symbol==monitor && get<Entity>(pop()).index==boxIndex,"Bad switch listener");
                unsigned name=get<int>(pop());
                if(op==Op::IW_SingleEndon)check(name==0xdc8c8404,"Bad switch endon");
                else {
                    check(name==0xf9348fda && stack.empty() && !frame,"Unexpected switch wait");
                    box->damagePC=pc;
                    return;
                }
                break;
            }
            case Op::IW_SetWaittillVariableFieldCached:
                locals.at(field<uint8_t>(b,pc))=event.at(param++);pc+=2;break;
            case Op::ClearParams:
                check(param==event.size(),"Incomplete damage parameters");event.clear();break;
            case Op::Wait:{
                // This initialization thread only waits between registrations.
                // Schedule the results on the match clock without blocking load.
                float delay=number(pop());
                if(defense || outcome) {
                    check(stack.empty() && !frame && delay>0 && delay<60,"Invalid ritual delay");
                    if(outcome){rt.outcomePC=pc;rt.outcomeAt+=delay;}
                    else if(symbol==defend){rt.defensePC=pc;rt.defenseAt+=delay;}
                    else {rt.spawnPC=pc;rt.spawnAt+=delay;}
                    return;
                }
                if(symbol==crane) {
                    check(out.crane.state==1 && locals.empty() && stack.empty() && !frame &&
                          delay>0 && delay<60,"Bad crane delay");
                    out.crane.pc=pc;out.crane.wake=out.crane.started+delay;
                    return;
                }
                if(symbol==keepers) {
                    check(delay>0 && delay<=5 && stack.empty() && !frame,"Invalid Keeper wait");
                    readyTime+=delay;break;
                }
                if(symbol==drop) {
                    check(delay>=0 && delay<=5 && stack.empty() && !frame,"Bad memento wait");
                    if(delay>0) {
                        check(memento.started>=0 && get<string>(locals.at(3))==character,"Missing item source");
                        memento.pc=pc;memento.wake=memento.started+delay;
                        return;
                    }
                    break;
                }
                check((grapple || symbol==setup) && stack.empty() && delay>0 && delay<=1 && pendingHook<0,"Bad registration delay");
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
                check(frame<2 && (stack.empty() || (symbol==lightning && stack.size()==1)),"Invalid call nesting");++frame;break;
            case Op::GetByte:stack.emplace_back(field<uint8_t>(b,pc));pc+=2;break;
            case Op::GetShort:stack.emplace_back(int(h(pc)));pc+=2;break;
            case Op::GetFloat:{
                aligned(4);
                float value=field<float>(b,pc);pc+=4;
                check(isfinite(value),"Invalid script number");
                stack.emplace_back(value);break;
            }
            case Op::GetSelf:
                if(defense){stack.emplace_back(Entity{1});break;}
                if(box) {stack.emplace_back(Entity{boxIndex});break;}
                check(player,"Unexpected player reference");
                // Stop before the two background threads. The simulation
                // schedules round and drain events for this player.
                if(symbol==0xeaa5b495 && frame==1 && stack.empty())return;
                stack.emplace_back(self);break;
            case Op::GetInteger:
            case Op::GetHash32:
                aligned(4);stack.emplace_back(int(u(pc)));pc+=4;break;
            case Op::IW_Notify:
                if(rite) {
                    check(level && frame==1 && stack.size()==1,"Unexpected ritual receiver");
                    rt.event=get<string>(pop());level=false;--frame;break;
                }
                if(symbol==monitor) {
                    check(frame==1 && get<string>(pop())=="@solo" && unsigned(get<int>(pop()))==0xe22dab6d,
                          "Unexpected shock notification");
                    --frame;break;
                }
                check(player && frame==1 && stack.size()==2 && get<string>(pop())==self &&
                      unsigned(get<int>(pop()))==0xf0078f48,"Unknown Beast event");
                out.manaEmpty=true;--frame;break;
            case Op::IW_EvalSelfFieldVar:
                aligned(4);
                if(defense) {
                    switch(u(pc)) {
                    case 0x3895bf80:stack.emplace_back(5.f);break; // defend-area default grace
                    case 0x3218a534:stack.emplace_back(rt.grace);break;
                    case 0x89a7aad3:stack.emplace_back(rt.duration);break;
                    case 0x35a35f82:stack.emplace_back(rt.step);break;
                    case 0xb46f18d4:stack.emplace_back(rt.progress);break;
                    case 0x9e054a5d:stack.emplace_back(Group{});break;
                    case 0x3dc82e65:stack.emplace_back(Entity{1});break;
                    case 0x5fd95ddf:stack.emplace_back(memento.ritualState);break;
                    case 0xa64ccb9c:stack.emplace_back(Group(rt.alive));break;
                    case 0xce363bed:stack.emplace_back(Array::Spawner);break;
                    default:throw runtime_error("Unknown defend-area field");
                    }
                    pc+=4;break;
                }
                if(box && u(pc)==0x8202763a) {
                    stack.emplace_back(box->binding.circuit);pc+=4;break;
                }
                check(player,"Unknown player");
                if(u(pc)==0x5e82a563)stack.emplace_back(out.beastCharges);
                else if(u(pc)==0x39f3c137)stack.emplace_back(out.mana);
                else throw runtime_error("Unsupported player read");
                pc+=4;break;
            case Op::VectorConstant:
                check(symbol==canal && field<uint8_t>(b,pc)==2,"Unsupported vector constant");
                stack.emplace_back(Vertical{1});pc+=2;break;
            case Op::VectorScale:{
                auto axis=get<Vertical>(pop());
                stack.emplace_back(Vertical{axis.z*number(pop())});break;
            }
            case Op::Divide:case Op::Multiply:case Op::LessThan:
            case Op::Minus:case Op::Plus:case Op::GreaterThan:case Op::LessThanOrEqualTo:{
                auto rhs=pop(),lhs=pop();
                if(op==Op::Minus && holds_alternative<Vertical>(lhs)) {
                    stack.emplace_back(Vertical{get<Vertical>(lhs).z-get<Vertical>(rhs).z});break;
                }
                if(op==Op::Plus && holds_alternative<string>(lhs)) {
                    stack.emplace_back(get<string>(lhs)+(holds_alternative<string>(rhs)?
                                       get<string>(rhs):to_string(get<int>(rhs))));break;
                }
                float a=number(lhs),b=number(rhs);
                if(op==Op::Divide){check(b!=0,"Zero script divisor");stack.emplace_back(a/b);}
                else if(op==Op::Multiply)stack.emplace_back(a*b);
                else if(op==Op::LessThan)stack.emplace_back(int(a<b));
                else if(op==Op::GreaterThan)stack.emplace_back(int(a>b));
                else if(op==Op::LessThanOrEqualTo)stack.emplace_back(int(a<=b));
                else if(holds_alternative<int>(rhs) && holds_alternative<int>(lhs))
                    stack.emplace_back(int(op==Op::Plus?a+b:a-b));
                else stack.emplace_back(op==Op::Plus?a+b:a-b);
                break;
            }
            case Op::Dec:{
                check(target==Ref::Local,"Unsupported decrement");
                int& value=get<int>(locals.at(ref));
                check(value>0,"Invalid ritual ordinal");
                --value;target=Ref::None;break;
            }
            case Op::SuperNotEqual:{
                auto rhs=get<int>(pop());auto lhs=pop();
                stack.emplace_back(int(!holds_alternative<int>(lhs) || get<int>(lhs)!=rhs));break;
            }
            case Op::BitNot:stack.emplace_back(~get<int>(pop()));break;
            case Op::BitAnd:case Op::BitOr:case Op::ShiftLeft:{
                unsigned right=get<int>(pop()),left=get<int>(pop());
                check(op!=Op::ShiftLeft || right<32,"Bad portal bit");
                stack.emplace_back(int(op==Op::ShiftLeft?left<<right:op==Op::BitAnd?left&right:left|right));break;
            }
            case Op::GetUndefined:stack.emplace_back(monostate{});break;
            case Op::SuperEqual:case Op::Equal:case Op::NotEqual:{
                auto rhs=pop(),lhs=pop();
                bool equal=holds_alternative<string>(rhs)?get<string>(lhs)==get<string>(rhs):number(lhs)==number(rhs);
                stack.emplace_back(int(equal!=(op==Op::NotEqual)));break;
            }
            case Op::Inc:
                if(symbol==roundInterval && target==Ref::Local) {
                    int& i=get<int>(locals.at(ref));
                    check(i>=1 && i<60,"Bad round counter");++i;target=Ref::None;break;
                }
                check(symbol==success && target==Ref::Level && ref==0x3aa0c58,"Unexpected ritual count");
                ++fields[ref];target=Ref::None;break;
            case Op::GetTime:stack.emplace_back(int(rt.started*1000));break;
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
            case Op::EmptyArray:
                if(symbol==keepers || defense)stack.emplace_back(Group{});
                else stack.emplace_back(Array::ByName);
                break;
            case Op::SizeOf:{
                auto v=pop();
                if(holds_alternative<Array>(v) && get<Array>(v)==Array::Entities)stack.emplace_back(int(entities));
                else stack.emplace_back(int(get<Group>(v).size()));
                break;
            }
            case Op::EvalLocalVariableCached:
                stack.push_back(locals.at(field<uint8_t>(b,pc)));pc+=2;break;
            case Op::EvalLocalVariableRefCached:
                target=Ref::Local;ref=field<uint8_t>(b,pc);pc+=2;break;
            case Op::IW_EvalSelfFieldVarRef:
            case Op::IW_EvalLevelFieldVariableRef:
                target=op==Op::IW_EvalSelfFieldVarRef?Ref::Self:Ref::Level;
                aligned(4);ref=u(pc);pc+=4;break;
            case Op::IW_EvalLevelFieldVariable:
                aligned(4);
                if(defense || rite || symbol==roundInterval) {
                    switch(u(pc)) {
                    case 0x9b1393e7:case 0x2395e945:stack.emplace_back(Array::Entities);break;
                    case 0xf21dc6b9:stack.emplace_back(rt.round);break;
                    case 0xeb9c5258:stack.emplace_back(Array::Settings);break;
                    case 0x3aa0c58:stack.emplace_back(fields[u(pc)]);break;
                    case 0x962b3ed4:stack.emplace_back(Array::Order);break;
                    case 0xc0091dc4:stack.emplace_back(Array::Areas);break;
                    default:throw runtime_error("Unknown ritual level field");
                    }
                    pc+=4;break;
                }
                if(symbol==0x680ab134 && u(pc)==0x7cf3398a && !districtArray) {
                    pc+=4;stack.emplace_back(monostate{});break;
                }
                if(symbol==monitor && u(pc)==0xc1aa5253) {
                    // No online challenge callbacks in the offline match.
                    pc+=4;stack.emplace_back(Array::ByName);break;
                }
                if(symbol==keepers && u(pc)==0xa80c1a9a) {
                    if(fields.contains(u(pc)))stack.emplace_back(fields.at(u(pc)));
                    else stack.emplace_back(monostate{});
                    pc+=4;break;
                }
                check(districtArray && u(pc)==districtArray,"Unknown level array");
                pc+=4;stack.emplace_back(Array::ByName);break;
            case Op::EvalArrayRef:
                if(symbol==keepers && target==Ref::Local) {
                    check(size_t(get<int>(pop()))==get<Group>(locals.at(ref)).size(),"Invalid Keeper list");
                    target=Ref::Append;break;
                }
                check(target==Ref::Level && ref==districtArray,"Invalid array reference");
                target=Ref::Element;key=get<string>(pop());break;
            case Op::SetVariableField:{
                auto value=pop();
                switch(target) {
                case Ref::Inside:rt.inside=get<int>(value);break;
                case Ref::ExitDistance:break; // only consumed by the multiplayer player monitor
                case Ref::Guard:rt.spawn=get<int>(value)!=0;break;
                case Ref::Relic:check(get<PlacementField>(value).hash==ref,"Unknown relic placement");rt.relic=true;break;
                case Ref::Append:get<Group>(locals.at(ref)).push_back(get<Entity>(value));break;
                case Ref::Callback:
                    check(get<Function>(value).symbol==0x411c908f,"Unknown Keeper death callback");break;
                case Ref::Placement:
                    check(get<PlacementField>(value).hash==ref,"Invalid memento placement");
                    if(ref==0x722885f3)memento.positioned=true;
                    else memento.oriented=true;
                    break;
                case Ref::Local:locals.at(ref)=value;break;
                case Ref::Element:named[key]=get<Entity>(value);break;
                case Ref::Self:
                    if(defense) {
                        switch(ref) {
                        case 0x3218a534:rt.grace=number(value);break;
                        case 0x89a7aad3:rt.duration=number(value);break;
                        case 0x35a35f82:rt.step=number(value);break;
                        case 0xb46f18d4:rt.progress=number(value);break;
                        case 0x9e054a5d:check(get<Group>(value).empty(),"Invalid initial group");break;
                        case 0xa64ccb9c:check(get<Group>(value).size()<=6,"Invalid actor group");break;
                        default:throw runtime_error("Unknown defend-area write");
                        }
                        break;
                    }
                    check(!self.empty(),"Missing district receiver");
                    if(!player)out.districtFields[self][ref]=get<int>(value);
                    else if(ref==0x5e82a563)out.beastCharges=get<int>(value);
                    else if(ref==0x39f3c137)out.mana=number(value);
                    else throw runtime_error("Unsupported player write");
                    break;
                case Ref::Level:
                    if(rite && ref==0x9bc9c61f)check(get<string>(value)==character,"Unknown ritual");
                    else if(holds_alternative<Array>(value))districtArray=ref;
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
                if(defense || rite) {
                    switch(get<Array>(pop())) {
                    case Array::Entities:check(get<int>(pop())==0,"Invalid solo player");stack.emplace_back(Entity{0});break;
                    case Array::Settings:check(get<string>(pop())=="zombie_spawn_delay","Unknown spawn setting");
                        stack.emplace_back(rt.spawnDelay);break;
                    case Array::Spawner:check(get<int>(pop())==0,"Unexpected spawner");stack.emplace_back(Entity{2});break;
                    case Array::Areas:check(get<string>(pop())==character,"Unexpected defense");stack.emplace_back(Entity{1});break;
                    case Array::Order: {
                        // The quest initializer fills the duration array in
                        // completion order. The first entry uses GetZero
                        // for its index, the following four use GetByte.
                        int order=get<int>(pop());
                        check(order>=0 && order<5 && u(u(32)+28)==0x8c87d8eb,"Bad ritual order");
                        size_t init=u(u(32)+24);
                        size_t entry=init+(order?2848+20*(order-1):2830);
                        check(u(init+2824)==0x962b3ed4 && u(entry+(order?12:10))==0x962b3ed4 &&
                              (!order || field<uint8_t>(b,entry+6)==order),"Missing ritual duration");
                        int seconds=field<uint8_t>(b,entry+2);
                        check(seconds>0 && seconds<=60,"Invalid ritual duration");
                        stack.emplace_back(seconds);break;
                    }
                    default:throw runtime_error("Unknown ritual array");
                    }
                    break;
                }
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
            case Op::EvalFieldVariableRef:
                aligned(4);ref=u(pc);pc+=4;
                if(defense || rite) {
                    auto id=get<Entity>(pop()).index;
                    if(symbol==defend && id==0 && ref==0x84f1bc44)target=Ref::Inside;
                    else if(symbol==defend && id==0 && ref==0xfed8a8e6)target=Ref::ExitDistance;
                    else if(symbol==wave && id==3 && ref==0x81ac9e79)target=Ref::Guard;
                    else if(symbol==success && id==4 && ref==0x722885f3)target=Ref::Relic;
                    else throw runtime_error("Invalid ritual assignment");
                    break;
                }
                if(symbol==keepers) {
                    check(ref==0xd3578686 && get<Entity>(pop()).index>=3,"Invalid Keeper callback");
                    target=Ref::Callback;break;
                }
                check(symbol==drop && get<Entity>(pop()).index==1,"Invalid memento");
                target=Ref::Placement;break;
            case Op::EvalFieldVariable:
                aligned(4);
                if(symbol==canal) {
                    check(get<Entity>(pop()).index==0 && u(pc)==0x722885f3,"Invalid grate origin");
                    stack.emplace_back(Vertical{0});pc+=4;break;
                }
                if(defense || rite) {
                    auto id=get<Entity>(pop()).index;
                    if(symbol==defend && id==0 && u(pc)==0x84f1bc44) {
                        if(rt.inside<0)stack.emplace_back(monostate{});else stack.emplace_back(rt.inside);
                    } else if(symbol==beginRite && id==0 && u(pc)==0xd733de8e)stack.emplace_back(1);
                    else if(symbol==success && id==5 && u(pc)==0x722885f3)stack.emplace_back(PlacementField{u(pc)});
                    else throw runtime_error("Unknown ritual entity field");
                    pc+=4;break;
                }
                if(symbol==drop) {
                    check(get<Entity>(pop()).index==0 && (u(pc)==0x722885f3 || u(pc)==0x6ab6f4fd),
                          "Unknown memento drop field");
                    stack.emplace_back(PlacementField{u(pc)});pc+=4;break;
                }
                if(symbol==setup && u(pc)==0xb07228b6) {
                    pc+=4;stack.emplace_back(out.switches.at(get<Entity>(pop()).index).binding.target);break;
                }
                check(u(pc)==0xcaae374e,"Unknown district attribute");pc+=4;
                check(!grapple,"Invalid grapple field");
                stack.emplace_back(districts[get<Entity>(pop()).index]);break;
            case Op::IsDefined:stack.emplace_back(int(!holds_alternative<monostate>(pop())));break;
            case Op::Switch:{
                auto match=pop();
                aligned(4);
                size_t table=pc+4+u(pc);
                check(table+4<=stop && !(table&3),"Invalid switch table");
                unsigned count=u(table);
                check(count<=64 && table+4+8*count<=stop,"Invalid switch entries");
                pc=table+4+8*count;
                for(size_t entry=table+4;entry<table+4+8*count;entry+=8) {
                    // String cases use a relocation even when the operand is zero.
                    if(holds_alternative<string>(match)) {
                        if(pathAt(b,strings.at(entry))!=get<string>(match))continue;
                    } else if((u(entry)&0x7fffffff)!=unsigned(get<int>(match)))continue;
                    auto dest=int64_t(entry+8)+field<int32_t>(b,entry+4);
                    check(dest>=int64_t(begin) && dest<int64_t(stop) && !(dest&1),"Invalid switch destination");
                    pc=size_t(dest);break;
                }
                break;
            }
            case Op::JumpOnFalseExpr:case Op::JumpOnTrueExpr:
            case Op::Jump:case Op::JumpOnTrue:case Op::JumpOnFalse:{
                int offset=field<int16_t>(b,pc);pc+=2;
                bool expr=op==Op::JumpOnFalseExpr || op==Op::JumpOnTrueExpr;
                if(op==Op::Jump || bool(get<int>(expr?stack.at(stack.size()-1):pop()))==
                                   (op==Op::JumpOnTrue || op==Op::JumpOnTrueExpr)) {
                    auto dest=int64_t(pc)+offset;
                    check(dest>=int64_t(begin) && dest<int64_t(stop) && !(dest&1),"Invalid script jump");
                    pc=size_t(dest);
                } else if(expr)pop();
                break;
            }
            case Op::IW_GetLevel:level=true;break;
            case Op::SingleEndOn:
                check(level && !self.empty() && !frame,"Bad endon receiver");
                endOn=get<string>(pop());level=false;break;
            case Op::ClassFunctionCall:
                check(symbol==beginRite && frame==1 && b[pc]==1 && stack.size()==2 &&
                      get<Entity>(pop()).index==1,"Unexpected defend-area receiver");
                ++pc;aligned(4);
                check(u(pc)==0x27323b36,"Unexpected defend-area method");
                Machine(*out.defenseCode,out,fields,out.currentSite).run(u(pc),depth+1,{pop()});
                pc+=4;rt.active=true;--frame;stack.emplace_back(0);break;
            case Op::ScriptMethodCall:
            case Op::ScriptMethodThreadCall:
            case Op::ScriptThreadCall:
            case Op::ScriptFunctionCall:{
                auto f=calls.at(site);
                string receiver;
                bool quest=self=="@key";
                int hook=-1;
                if(symbol==pickupSound && op==Op::ScriptMethodCall)receiver=get<string>(pop());
                if(grapple && op==Op::ScriptMethodCall)hook=int(get<Entity>(pop()).index);
                if(quest && op==Op::ScriptMethodCall && !level) {
                    receiver=get<string>(pop());
                    check(receiver=="quest_key_pickup","Unknown quest receiver");
                }
                unsigned object=~0u;
                if((defense || rite || boxes || symbol==drop || symbol==keepers || symbol==canal) && !level &&
                   (op==Op::ScriptMethodThreadCall || op==Op::ScriptMethodCall))object=get<Entity>(pop()).index;
                else if(op==Op::ScriptMethodThreadCall && !level) {
                    check(!grapple,"Invalid grapple thread");
                    receiver=districts[get<Entity>(pop()).index];
                }
                ++pc;aligned(8);
                if(symbol==lightning && f.symbol==0xc4d5ec1f && f.space==0x215602b6) {
                    // The offline weapon handle is its asset name. Keep the
                    // left operand below the result for the following Equal.
                    check(frame && stack.size()==2 && f.arity==1 && pc+8<=stop && u(pc)==f.symbol,
                          "Invalid weapon lookup");
                    --frame;pc+=8;break;
                }
                check(frame && stack.size()==f.arity && pc+8<=stop && u(pc)==f.symbol,
                      "Bad map function call");
                pc+=8;
                reverse(stack.begin(),stack.end());
                auto str=[&](int i){return get<string>(stack.at(i));};
                auto num=[&](int i){return get<int>(stack.at(i));};
                Value result=0;
                if(defense) {
                    switch(f.symbol) {
                    case 0xe58747ab:result=rt.present?Group{{0}}:Group{};break;
                    case duration:run(duration,depth+1,stack);result=returnValue;break;
                    case 0xf0b11cbc:result=1;break; // living solo player
                    case 0x1a94b9be:result=int(rt.present);break;
                    case 0x31931862:result=clamp(number(stack[0]),number(stack[1]),number(stack[2]));break;
                    case 0x49b4e0e3:case 0x17690ec3:
                        rt.active=false;rt.complete=f.symbol==0x49b4e0e3;break;
                    case 0xb87262e:result=stack.at(0);break; // already filtered by health
                    case 0x7e9f0faf:result=Entity{unsigned(rt.point)+6};break;
                    case 0xd974570f:
                        check(str(1)=="defend_event_zombie" && get<Entity>(stack[0]).index==2 &&
                              get<Entity>(stack[2]).index==unsigned(rt.point)+6,"Invalid ritual spawner");
                        result=Entity{3};break;
                    case 0x6edf48d5:case 0x69554b3e:case 0x19d7a318:case 0x2f6b6a4c:
                    case 0x2d0c5aa1:case 0x877a7365:
                        // Player presence, actor lists and lifetimes belong to Solo.
                        break;
                    default:throw runtime_error("Unknown defense callback");
                    }
                } else if(rite) {
                    switch(f.symbol) {
                    case 0x74d6b22f:case 0x9d134160:
                        if(f.space==0xad23e503) {
                            bool on=f.symbol==0x74d6b22f;
                            if(str(0)=="zombie_drop_powerups")rt.powerups=on;
                            else if(str(0)=="ritual_"+character+"_complete")rt.complete=on;
                            else check(str(0)=="ritual_in_progress" || str(0)=="can_spawn_margwa","Unexpected ritual flag");
                        } else if(str(0)=="ritual_state_"+character)memento.ritualState=num(1);
                        else if(str(0)=="quest_state_"+character)memento.questState=num(1);
                        else if(str(0)=="ritual_current")rt.location=num(1);
                        else if(str(0)=="ritual_progress")rt.progress=num(1);
                        else if(str(0)=="item_glow_fx" && object==4)rt.glow=num(1);
                        else throw runtime_error("Unexpected ritual client field");
                        break;
                    case 0x1c84e806:run(f.symbol,depth+1,stack);result=returnValue;break;
                    case 0xee08dafb:rt.barrier=num(1)!=0;break;
                    case 0x6cba21ae:rt.location=0;break;
                    case 0xe1c7a0c8:
                        check(str(0)=="p7_fxanim_zm_zod_redemption_key_ritual_end_anim","Unknown ritual ending");
                        result=rt.endDuration;break;
                    case 0x1f5d26ed:
                        check(str(0)=="ritual_pap" && str(1)=="relic_"+character,"Unknown ritual reward");
                        result=Entity{4};break;
                    case 0x7922262b:
                        check(str(0)=="quest_ritual_item_placed_"+character,"Unknown reward location");
                        result=Entity{5};break;
                    case 0x658d89a3:case 0xdc210153:case 0xe9c3870b:case 0x2d12aef1:
                    case 0xb600b7f6:case 0x67e7a937:case 0x9e3608e3:case 0x6ddd4fa4:
                    case 0x8c1f7070:case 0x17f92643:
                        // Presentation, player stats and later district threads.
                        break;
                    default:throw runtime_error("Unknown quest callback");
                    }
                } else if(symbol==0x680ab134 && f.space==0xde48615 && f.symbol==0xe83b9d25) {
                    // The registration export associates the district on the
                    // stair bundle with the script_int on a transformer.
                    auto it=find_if(out.switches.begin(),out.switches.end(),[&](auto& s){return s.binding.circuit==num(1);});
                    check(it!=out.switches.end() && out.stairSwitch.emplace(str(0),it-out.switches.begin()).second,
                          "Unknown stair switch");
                } else if(boxes && level) {
                    check(f.space==0xad23e503 && f.symbol==0x1ab5ebec && frame==1,"Unknown switch flag");
                    if(symbol==setup) {
                        check(out.initialized && (str(0)=="all_players_spawned" || str(0)=="zones_initialized"),
                              "Unexpected switch startup");
                    } else {
                        check(box && str(0)=="power_on"+to_string(box->binding.circuit) &&
                              !box->powerPC && locals.size()==2 && get<Entity>(locals[1]).index==boxIndex &&
                              get<int>(locals[0])==box->binding.circuit,"Bad transformer wait");
                        box->signal=str(0);box->powerPC=pc;return;
                    }
                } else if(symbol==setup && f.space==0xded850b0) {
                    if(f.symbol==0x99201f25) {
                        check(str(0)=="use_elec_switch" && str(1)=="targetname","Unknown switch query");
                        result=Array::Entities;
                    } else if(f.symbol==0x6ada35ba) {
                        auto it=find_if(out.switches.begin(),out.switches.end(),[&](auto& s){return s.binding.target==str(0);});
                        check(it!=out.switches.end() && str(1)=="targetname","Unbound transformer");
                        result=Entity{unsigned(it-out.switches.begin())};
                    } else {
                        check(f.symbol==transformer && get<Entity>(stack.at(0)).index==object,"Invalid switch thread");
                        out.switches.at(object).ready=readyTime;
                        run(f.symbol,depth+1,stack,{},nullptr,object);
                    }
                } else if(symbol==transformer && box && object==boxIndex) {
                    if(f.space==0x215602b6 && f.symbol==monitor) {
                        Machine listener(*out.beastCode,out,fields);
                        listener.run(monitor,depth+1,stack,{},nullptr,object);
                    } else if(f.space==0x71e9cb84 && f.symbol==0x74d6b22f) {
                        if(str(0)=="bminteract")box->interact=num(1);
                        else if(str(0)=="transformer_light_switch")box->light=num(1);
                        else throw runtime_error("Unknown transformer client field");
                    } else if(f.space==0xcc27597 && f.symbol==0x43718187) {
                        check(get<Entity>(stack.at(1)).index==object,"Mismatched switch animation");
                        box->animation=str(0);
                    } else if(f.space==0xded850b0 && f.symbol==0x921a1574)box->startSound=str(0);
                    else if(f.space==0xded850b0 && f.symbol==0xc2931a36 && num(1)==2)box->loopSound=str(0);
                    else throw runtime_error("Unknown transformer call");
                } else if(symbol==monitor && f.space==0x215602b6) {
                    if(f.symbol==0x8d63f8d0)check(object==boxIndex && num(0)==1,"Bad switch damage mode");
                    else if(f.symbol==lightning) {
                        run(lightning,depth+1,stack);result=returnValue;
                    } else if(f.symbol==0x6e2770d8)result=int(holds_alternative<Array>(stack.at(0)));
                    else if(f.symbol==0x4fdc0e7d && object==boxIndex && str(0)=="@solo")triggered=true;
                    else throw runtime_error("Unknown switch damage method");
                } else if(grapple && hook>=0) {
                    if(f.space==0x71e9cb84 && f.symbol==0x74d6b22f) {
                        check(str(0)=="bminteract" && num(1)==3 && pendingHook<0,"Bad grapple client field");
                        pendingHook=hook;
                    } else {
                        check(f.space==0xbcfa45b0 && f.symbol==0x422037f5 && !f.arity && pendingHook==hook &&
                              out.hookReady.at(hook)<0,"Unknown grapple registration");
                        out.hookReady[hook]=readyTime;
                        pendingHook=-1;
                    }
                } else if(symbol==pickupSound) {
                    check(receiver=="@solo" && f.space==0x4624f91a && f.symbol==0x921a1574,
                          "Unknown pickup sound call");
                    memento.pickupSound=str(0);
                } else if(symbol==ritualReady) {
                    check(level && f.symbol==0x74d6b22f,"Unknown ritual notification");
                    if(f.space==0xad23e503)memento.ready=str(0);
                    else if(f.space==0x71e9cb84 && str(0)=="ritual_state_"+character)memento.ritualState=num(1);
                    else if(f.space==0x71e9cb84 && str(0)=="quest_state_"+character)memento.questState=num(1);
                    else throw runtime_error("Unknown ritual field");
                } else if(symbol==canal) {
                    auto& g=out.grate;
                    if(f.space==0x1f61c67f && f.symbol==0x99201f25) {
                        check(str(0)=="quest_personal_item_canal_door" && str(1)=="targetname","Unknown grate query");
                        result=Array::Entities;
                    } else if(level && f.space==0xad23e503 && f.symbol==0x1ab5ebec) {
                        check(g.signal.empty() && locals.size()==5 && get<Array>(locals[4])==Array::Entities,
                              "Invalid grate wait");
                        g.signal=str(0);g.pc=pc;return;
                    } else {
                        check(object==0 && f.space==0x1f61c67f && f.symbol==0xa96a2721,"Unknown grate movement");
                        g.distance=get<Vertical>(stack.at(0)).z;
                        g.duration=number(stack.at(1));
                        check(g.distance<0 && g.distance>=-128 && g.duration>0 && g.duration<=5,"Bad grate movement");
                    }
                } else if(symbol==crane) {
                    auto& c=out.crane;
                    if(level && f.space==0xad23e503 && f.symbol==0x1ab5ebec) {
                        check(c.signal.empty() && locals.empty(),"Duplicate crane wait");
                        c.signal=str(0);c.pc=pc;return;
                    } else if(level && f.space==0x71e9cb84 && f.symbol==0x74d6b22f) {
                        check(str(0)=="junction_crane_state" && c.started>=0,"Unexpected crane field");
                        c.state=num(1);
                    } else {
                        check(f.space==0x1f61c67f && f.symbol==drop && str(0)=="memento_magician_drop",
                              "Unexpected crane release");
                        run(drop,depth+1,stack);
                    }
                } else if(symbol==portal) {
                    check(level && f.space==0x71e9cb84 && str(0)=="keeper_spawn_portals","Invalid portal field");
                    if(f.symbol==0x7922262b)result=portalBits;
                    else {
                        check(f.symbol==0x74d6b22f,"Unknown portal method");
                        portalBits=num(1);
                    }
                } else if(symbol==keepers && guards.start>=0) {
                    auto& a=guards;
                    bool local=f.space==0x1f61c67f;
                    if(local && f.symbol==ritualIndex) {
                        run(ritualIndex,depth+1,stack);result=returnValue;
                    } else if(local && f.symbol==portal) {
                        run(portal,depth+1,stack);
                        if(portalBits) {a.open=readyTime;a.mask=portalBits;}
                        else a.close=readyTime;
                    } else if(f.space==0x14b42b8a && f.symbol==0x7faf4c39) {
                        check(str(0)=="memento_spawn_point_"+character,"Bad Keeper query");
                        result=Array::Entities;
                    } else if(level && f.space==0xb8707f8e && f.symbol==0xbcf7d3ea) {
                        check(get<Array>(stack.at(0))==Array::Entities,"Missing Keeper portals");
                    } else if(f.space==0x52bfb19e && f.symbol==0xd974570f) {
                        auto point=get<Entity>(stack.at(2)).index;
                        check(get<Entity>(stack.at(0)).index==2 && str(1)=="memento_keeper_zombie" &&
                              point<entities && a.spawns.size()<entities,"Invalid Keeper spawn");
                        a.spawns.push_back({readyTime,point});result=Entity{3+point};
                    } else if(local && f.symbol==0x2d0c5aa1) {
                        check(object==3+get<Entity>(stack.at(0)).index,"Wrong Keeper portal");
                    } else if(local && f.symbol==0x6e2770d8)result=int(holds_alternative<Group>(stack.at(0)));
                    else if(local && f.symbol==0x7965975d) {
                        check(get<Group>(stack.at(0)).size()==entities,"Incomplete Keeper group");
                    } else throw runtime_error("Unknown Keeper spawn method");
                } else if(symbol==drop || symbol==keepers) {
                    auto& c=memento;
                    auto name="memento_"+character;
                    if(f.space==0x1f61c67f && f.symbol==0x6ada35ba) {
                        check(str(1)=="targetname","Unknown entity selector");
                        if(str(0)==name+"_drop_phrase")result=monostate{};
                        else {check(str(0)=="ritual_zombie_spawner","Unknown ritual entity");result=Entity{2};}
                    } else if(f.space==0x4624f91a && f.symbol==0x836451f4) {
                        check(str(0)==name+"_drop","Unknown memento type");
                        result=str(0).substr(8,str(0).size()-13);
                    } else if(level && f.space==0xf37770c8 && f.symbol==0x1f5d26ed) {
                        check(str(0)=="ritual_"+character && str(1)==name,"Unknown inventory item");
                        c.item=str(1);result=Entity{1};
                    } else if(f.space==0x14b42b8a && f.symbol==0x7922262b) {
                        check(str(0)==name+"_drop_point" && str(1)=="targetname","Missing drop point");
                        result=Entity{0};
                    } else if(object==1 && f.space==0x71e9cb84 && f.symbol==0x74d6b22f) {
                        if(str(0)=="item_glow_fx")c.glow=num(1);
                        else check(str(0)=="set_fade_material" && num(1)==1,"Unknown memento field");
                    } else if(object==1 && f.space==0x1f61c67f && f.symbol==0xbb863f19)c.visible=true;
                    else if(object==1 && f.space==0x1f61c67f && f.symbol==0x310ccafa)c.usable=true;
                    else if(f.space==0x1f61c67f && f.symbol==keepers && symbol==drop)run(keepers,depth+1,stack);
                    else if(level && symbol==keepers && f.space==0xad23e503 && f.symbol==0x1ab5ebec) {
                        check(locals.size()==10 && get<Entity>(locals[8]).index==2,"Bad ritual spawner");
                        guards.pc=pc;guards.district=get<string>(locals[9]);
                        c.found=str(0);return;
                    } else throw runtime_error("Unknown memento method");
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
                if(symbol==roundInterval)interval=number(pop());
                else returnValue=get<int>(pop());
                return;
            case Op::End:check(stack.empty() && !frame && target==Ref::None,"Unfinished map call");return;
            }
        }
        throw runtime_error("Missing GSC end");
    }
};
} // namespace

MapProgram bootZod(int fd,int sharedFd,const vector<string>& districts,size_t hooks,
                   const vector<SwitchBinding>& switches) {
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
        // The round loop resolves its spawn callback from level. Cache
        // the solo results while the shared module is still resident.
        Machine timing(shared.at("scripts/zm/_zm.gsc").bytecode,out,out.serverFields);
        for(int round=1;round<=60;round++) {
            timing.run(Machine::roundInterval,0,{round});
            check(timing.interval>=.1f && timing.interval<=10,"Unexpected zombie spawn interval");
            out.spawnIntervals.push_back(timing.interval);
        }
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
    out.transformerCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod_transformer.gsc").bytecode));
    set<int> ids;
    for(auto& binding:switches) {
        check(ids.insert(binding.circuit).second,"Duplicate circuit");
        out.switches.emplace_back().binding=binding;
    }
    Machine power(*out.transformerCode,out,out.serverFields);
    power.run(Machine::setup);
    for(auto& box:out.switches)
        check(box.ready>=0 && box.interact==2 && box.damagePC && box.powerPC,"Unregistered switch");
    Machine stairs(modules.at("scripts/zm/zm_zod_stairs.gsc").bytecode,out,out.serverFields);
    stairs.run(0x680ab134);
    check(out.stairSwitch.size()==6,"Incomplete stair switch registration");
    out.questCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod_quest.gsc").bytecode));
    out.craftCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod_craftables.gsc").bytecode));
    out.defenseCode=make_shared<Bytes>(std::move(modules.at("scripts/zm/zm_zod_defend_areas.gsc").bytecode));
    Machine quest(*out.questCode,out,out.serverFields);
    quest.run(0x8ac925ef,0,{},"@key");
    quest.run(Machine::canal);
    check(out.grate.pc && count_if(out.switches.begin(),out.switches.end(),
          [&](auto& box){return box.signal==out.grate.signal;})==1,"Missing Canals circuit");
    quest.run(Machine::crane);
    check(out.crane.pc && count_if(out.switches.begin(),out.switches.end(),
          [&](auto& box){return box.signal==out.crane.signal;})==1,"Missing crane circuit");
    check(out.revivePrice>0 && out.revivePrice<10000,"Invalid perk price");
    check(out.initialized && out.waits.size()==3,"Incomplete map setup");
    return out;
}

float MapProgram::Grate::offset(float time) const {
    return started<0 || duration<=0?0:distance*clamp((time-started)/duration,0.f,1.f);
}
bool MapProgram::shockBox(size_t index,float time,string weapon,int damage) {
    auto& box=switches.at(index);
    if(box.interact!=2 || !isfinite(time) || time<box.ready)return false;
    auto trigger=Machine::Entity{unsigned(index)};
    Machine listener(*beastCode,*this,serverFields);
    listener.event={damage,string("@solo"),{},{},{},{},{},{},std::move(weapon)};
    listener.run(Machine::monitor,0,{trigger},{},nullptr,trigger.index);
    if(!listener.triggered)return false;
    Machine vm(*transformerCode,*this,serverFields);
    vm.run(Machine::transformer,0,{trigger},{},nullptr,trigger.index);
    check(!box.interact && box.light==box.binding.circuit &&
          box.startSound=="zmb_bm_interaction_machine_start" && box.loopSound=="zmb_bm_interaction_machine_loop" &&
          box.animation=="p7_fxanim_zm_zod_power_box_bundle","Invalid powered transformer state");
    box.activated=time;
    if(box.signal==grate.signal) {
        grate.started=time;
        Machine(*questCode,*this,serverFields).run(Machine::canal);
        check(!grate.pc && grate.duration>0,"Canals grate did not start");
    }
    if(box.signal==crane.signal) {
        crane.started=time;
        Frame next{Machine::crane,crane.pc,{}};
        Machine(*questCode,*this,serverFields).run(next.symbol,0,{}, {},&next);
        check(crane.wake>time,"Crane did not start");
    }
    return true;
}

bool MapProgram::advanceCrane(float time) {
    if(crane.wake<0 || !isfinite(time) || time<crane.wake)return false;
    Frame next{Machine::crane,crane.pc,{}};
    crane.wake=-1;crane.pc=0;
    Machine(*questCode,*this,serverFields).run(next.symbol,0,{}, {},&next);
    check(crane.positioned && crane.oriented && crane.visible && crane.usable &&
          crane.found=="memento_magician_found","Incomplete memento release");
    return true;
}

bool MapProgram::breakBadgeCrate(float time) {
    if(badge.started>=0 || grate.started<0 || !isfinite(time) || time<grate.started+grate.duration)return false;
    badge.started=time;
    Machine(*questCode,*this,serverFields,Machine::Site::Detective).run(Machine::drop,0,{string("memento_detective_drop")});
    check(badge.pc && badge.wake>time,"Missing detective drop delay");
    return true;
}
bool MapProgram::advanceBadge(float time) {
    if(badge.wake<0 || !isfinite(time) || time<badge.wake)return false;
    badge.wake=-1;
    Machine(*questCode,*this,serverFields,Machine::Site::Detective).run(Machine::drop,0,{string("memento_detective_drop")});
    check(badge.positioned && badge.oriented && badge.visible && badge.usable &&
          badge.found=="memento_detective_found","Incomplete badge drop");
    return true;
}
static void takeMemento(MapProgram& script,Machine::Site site,float time) {
    Machine quest(*script.questCode,script,script.serverFields,site);
    auto& item=quest.memento;
    auto& ambush=quest.guards;
    check(item.visible && item.usable && item.item=="memento_"+quest.character,"No memento to collect");
    check(ambush.pc && isfinite(time) && time>=0,"Missing Keeper wait");
    Machine(*script.craftCode,script,script.serverFields,site).run(Machine::pickupSound,0,{item.item},"@solo");
    check(item.pickupSound=="zmb_zod_memento_pickup","Unexpected memento pickup");
    ambush.start=time;
    quest.run(Machine::keepers,0,{ambush.district});
    check(ambush.open>=0 && ambush.mask==(site==Machine::Site::Detective?2:8) &&
          ambush.spawns.size()==2 && ambush.close>ambush.spawns.back().time,"Invalid ambush schedule");
    item.usable=item.visible=false;
    item.glow=0;
}
void MapProgram::takePen(float time) {takeMemento(*this,Machine::Site::Magician,time);}
void MapProgram::takeBadge(float time) {takeMemento(*this,Machine::Site::Detective,time);}

static void placeMemento(MapProgram& script,Machine::Site site) {
    Machine craft(*script.craftCode,script,script.serverFields,site);
    auto& item=craft.memento;
    check(!item.pickupSound.empty() && item.ready.empty(),"No carried memento");
    craft.run(Machine::ritualReady,0,{item.item.substr(8)});
    check(item.ready=="ritual_"+craft.character+"_ready" && item.ritualState==1 && item.questState==2,
          "Incomplete ritual registration");
}
void MapProgram::placePen() {placeMemento(*this,Machine::Site::Magician);}
void MapProgram::placeBadge() {placeMemento(*this,Machine::Site::Detective);}

float MapProgram::spawnInterval(int round) const {
    return spawnIntervals.at(clamp(round,1,60)-1);
}
void MapProgram::startRitual(float time,float endDuration,Site site) {
    Machine vm(*questCode,*this,serverFields,site);
    check(vm.memento.ritualState==1 && !currentRitual().active && !currentRitual().outcomePC &&
          time>=0 && endDuration>0 && endDuration<60,"Invalid ritual start");
    currentSite=site;
    auto& r=currentRitual();
    check(!r.complete,"Ritual already complete");
    r={};
    r.site=site;
    r.started=r.spawnAt=r.defenseAt=time;
    r.endDuration=endDuration;
    vm.run(Machine::beginRite,0,{vm.character,Machine::Entity{0}});
    check(r.active && r.barrier && !r.powerups && r.event=="ritual_"+vm.character+"_start" &&
          r.location && vm.memento.ritualState==2,"Incomplete ritual start");
}
void MapProgram::advanceRitual(float time,bool present,int round,int alive,int point) {
    auto& r=currentRitual();
    bool detective=currentSite==Site::Detective;
    auto& item=detective?badge:crane;
    r.spawn=false;
    if(r.active && (time>=r.defenseAt || time>=r.spawnAt)) {
        check(alive>=0 && alive<=6 && point>=0 && point<(detective?7:4),"Invalid defense state");
        r.present=present;r.round=round;r.alive=alive;r.point=point;r.spawnDelay=spawnInterval(round);
        Machine vm(*defenseCode,*this,serverFields,currentSite);
        if(time>=r.defenseAt)vm.run(Machine::defend);
        if(r.active && time>=r.spawnAt)vm.run(Machine::wave);
        if(!r.active) {
            r.outcomeAt=time;r.spawnPC=0;
            Machine end(*questCode,*this,serverFields,currentSite);
            if(r.complete)end.run(Machine::success,0,{end.character,Machine::Entity{0}});
            else end.run(Machine::failure,0,{end.character});
            check(r.outcomePC && !r.barrier && r.powerups,"Invalid ritual outcome");
        }
    }
    if(r.outcomePC && time>=r.outcomeAt) {
        Machine end(*questCode,*this,serverFields,currentSite);
        if(r.complete)end.run(Machine::success,0,{end.character,Machine::Entity{0}});
        else end.run(Machine::failure,0,{end.character});
        check(!r.outcomePC && (r.complete?(r.relic && r.glow==2 && item.ritualState==3):
              item.ritualState==1),"Invalid ritual cleanup");
    }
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
