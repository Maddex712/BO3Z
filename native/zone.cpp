#include "zone.h"
#include "lz4/lz4.h"
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fcntl.h>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <zlib.h>

namespace t7 {
namespace {
using namespace std;
constexpr size_t MiB = 1 << 20;
void require(bool valid, const char* message) {
    if (!valid) throw runtime_error(message);
}
template<class T> T le(const uint8_t* p) {
    static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);
    T value;
    memcpy(&value, p, sizeof(value));
    return value;
}
struct Local final : Source {
    int fd;
    explicit Local(int descriptor) : fd(descriptor) {
        struct stat s{};
        require(!fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_size >= 16,
                "Choose a local, seekable Steam file of at least 16 bytes.");
        size = s.st_size;
    }
    void readAt(uint64_t pos, void* dst, size_t n) const override {
        auto* out = static_cast<uint8_t*>(dst);
        while (n) {
            ssize_t got = pread(fd, out, n, pos);
            if (got < 0 && errno == EINTR) continue;
            require(got > 0, "File read failed.");
            pos += got; out += got; n -= got;
        }
    }
};
struct File {
    const Source& src;
    const uint64_t size;
    explicit File(const Source& source) : src(source), size(source.size) {}
    void check(uint64_t pos, uint64_t n) const {
        require(pos <= size && n <= size - pos, "Range exceeds the file. Check the download.");
    }
    void read(uint64_t pos, void* dst, size_t n) const {
        check(pos, n);
        if(n) src.readAt(pos,dst,n);
    }
    template<size_t N> array<uint8_t,N> at(uint64_t pos) const {
        array<uint8_t,N> b;
        read(pos,b.data(),N);
        return b;
    }
};

// Pull only enough uncompressed data to reach the zone directory.
// Decompression and file reads are bounded independently of total map size.
class ZoneStream {
    const File& file;
    uint64_t pos;
    Bytes block;
    size_t cursor = 0;
public:
    unsigned blocks = 0;
    ZoneStream(const File& f, uint64_t start) : file(f), pos(start) {}
    void next() {
        for (;;) {
            auto h = file.at<16>(pos);
            auto packed = le<uint32_t>(&h[0]), plain = le<uint32_t>(&h[4]);
            auto span = le<uint32_t>(&h[8]);
            require(span && le<uint32_t>(&h[12]) == pos, "Invalid zone block position or end of stream.");
            if (!plain) {
                pos = (pos + 16 + 8*MiB-1) & ~(uint64_t(8*MiB)-1);
                continue;
            }
            require(packed && packed <= span && packed <= 16*MiB && plain <= 16*MiB,
                    "Invalid or unsupported zone block length.");
            file.check(pos+16,span);
            Bytes src(packed);
            file.read(pos+16,src.data(),packed);
            block.resize(plain);
            uLongf n = plain;
            require(uncompress(block.data(),&n,src.data(),packed)==Z_OK && n==plain,
                    "Invalid zlib zone block.");
            pos += 16 + span;
            cursor = 0;
            ++blocks;
            return;
        }
    }
    void pull(void* dest, size_t length) {
        auto* dst = static_cast<uint8_t*>(dest);
        while (length) {
            if (cursor == block.size()) next();
            auto take = min(length,block.size()-cursor);
            memcpy(dst,block.data()+cursor,take);
            dst += take; cursor += take; length -= take;
        }
    }
    void stream(uint64_t length,const function<void(span<const uint8_t>)>& consume) {
        while (length) {
            next();
            require(block.size()<=length,"Patch block exceeds declared size.");
            consume(block);
            length-=block.size();
        }
    }
};

Result directory(const File& file, const uint8_t* h) {
    auto version = le<uint32_t>(h+8);
    require(version==0x251 || version==0x265,"Unsupported T7 fastfile revision.");
    require(h[14]==0,"This fastfile is not for PC.");
    require(!h[15],"Encrypted zones are unsupported.");
    require(h[13]==1,"Only zlib fastfiles are supported.");
    ZoneStream in(file,version==0x251 ? 0x248 : 0x638);
    uint8_t prefix[48];
    in.pull(prefix,sizeof(prefix));
    auto strings=le<uint32_t>(prefix), assets=le<uint32_t>(prefix+32);
    require(strings <= MiB && assets <= MiB,"Implausible zone directory size.");
    ostringstream msg;
    msg << "T7 fastfile 0x" << hex << version << dec << "\n" << strings
        << " strings   /   " << assets << " asset records";
    // Slot zero is normally null. Only inline markers consume a string.
    // The on-disk XAsset table immediately follows the final terminator,
    // even when the in-memory structures require 8-byte alignment.
    Bytes pointers(size_t(strings)*8);
    in.pull(pointers.data(),pointers.size());
    size_t count=0;
    for (unsigned i=0; i<strings; ++i) {
        auto ref=le<uint64_t>(pointers.data()+8*i);
        if (!ref) continue;
        require(ref==UINT64_MAX,"Unsupported string reference.");
        uint8_t c;
        do {
            require(++count<=16*MiB,"Oversized string pool.");
            in.pull(&c,1);
        } while (c);
    }
    uint8_t record[16];
    array<unsigned,256> types{};
    for (unsigned i=0;i<assets;i++) {
        in.pull(record,16);
        auto type=le<uint32_t>(record);
        require(type<types.size(),"Unsupported asset record layout.");
        ++types[type];
    }
    msg << "\n" << in.blocks << " blocks read   /   "
        << count_if(types.begin(),types.end(),[](unsigned x){ return x!=0; }) << " asset types";
    return {msg.str(),{}};
}

struct Object { uint64_t begin, size; };
struct ImageInfo {
    string name, format, kind;
    unsigned width=0,height=0,size=0;
};
ImageInfo metadata(string_view props) {
    ImageInfo m;
    while (!props.empty()) {
        auto split=props.find('\n');
        auto line=props.substr(0,split);
        props.remove_prefix(split==props.npos ? props.size() : split+1);
        auto colon=line.find(':');
        if (colon==line.npos) continue;
        auto key=line.substr(0,colon), v=line.substr(colon+1);
        while (!v.empty() && v.front()==' ') v.remove_prefix(1);
        while (!v.empty() && (v.back()=='\r' || v.back()==0 || v.back()==' ')) v.remove_suffix(1);
        if (v.empty()) continue;
        if (key=="name") m.name=v.substr(0,256);
        else if (key=="type") m.kind=v.substr(0,32);
        else if (key=="format") m.format=v.substr(0,32);
        else {
            unsigned n{};
            auto r=from_chars(v.data(),v.data()+v.size(),n);
            if (r.ec!=errc{} || r.ptr!=v.data()+v.size()) continue;
            // T7 XPAK metadata stores the axes transposed.
            if (key=="width") m.height=n;
            if (key=="height") m.width=n;
            if (key=="size0") m.size=n;
        }
    }
    return m;
}

Bytes unpack(const File& file, Object obj, unsigned size) {
    require(size && size<=64*MiB && obj.size<=128*MiB,"Texture exceeds the stream budget.");
    Bytes out(size);
    uint64_t pos=0, written=0;
    while (written<size) {
        require(pos<=obj.size && obj.size-pos>=128,"Truncated XPAK command group.");
        auto h=file.at<128>(obj.begin+pos);
        pos+=128;
        auto n=le<uint32_t>(&h[0]);
        require(n && n<=30,"Invalid XPAK command count.");
        for (unsigned i=0;i<n;i++) {
            auto cmd=le<uint32_t>(&h[8+4*i]);
            unsigned len=cmd&0xffffff;
            require(len && len<=obj.size-pos,"Truncated XPAK command.");
            auto* dst=out.data()+written;
            if ((cmd>>24)==0) {
                require(len<=size-written,"Raw texture block overrun.");
                file.read(obj.begin+pos,dst,len);
                written+=len;
            } else if ((cmd>>24)==3) {
                Bytes buf(len);
                file.read(obj.begin+pos,buf.data(),len);
                int decoded=LZ4_decompress_safe(reinterpret_cast<const char*>(buf.data()),
                        reinterpret_cast<char*>(dst),len,int(size-written));
                require(decoded>0,"Corrupt LZ4 texture block.");
                written+=decoded;
            } else if ((cmd>>24)!=0xcf) throw runtime_error("Unsupported XPAK block codec.");
            // 0xcf fills a package boundary without contributing output bytes.
            pos+=len;
        }
        pos=(pos+127)&~uint64_t(127);
    }
    return out;
}

using Decoder=void(*)(const void*,void*,int);
Decoder decoder(string_view f) {
    if (f=="BC1" || f=="BC1_SRGB") return bcdec_bc1;
    if (f=="BC2" || f=="BC2_SRGB") return bcdec_bc2;
    if (f=="BC3" || f=="BC3_SRGB") return bcdec_bc3;
    if (f=="BC4") return bcdec_bc4;
    if (f=="BC5") return bcdec_bc5;
    if (f=="BC7" || f=="BC7_SRGB") return bcdec_bc7;
    return nullptr;
}
Texture decode(const ImageInfo& m, const Bytes& src) {
    auto fn=decoder(m.format);
    unsigned stride=(fn==bcdec_bc1 || fn==bcdec_bc4) ? 8 : 16;
    auto nx=(m.width+3)/4, ny=(m.height+3)/4;
    require(fn && nx*ny*stride<=src.size(),"Incomplete base mip.");
    Texture t{m.name,m.format,m.width,m.height,Bytes(size_t(m.width)*m.height*4)};
    for (unsigned y=0;y<ny;y++) for (unsigned x=0;x<nx;x++) {
        alignas(16) uint8_t pixels[64];
        const auto* block=src.data()+(y*nx+x)*stride;
        if (fn==bcdec_bc4 || fn==bcdec_bc5) {
            alignas(16) uint8_t channels[32];
            unsigned step=fn==bcdec_bc4 ? 1 : 2;
            fn(block,channels,4*step);
            for (unsigned j=0;j<16;++j) {
                pixels[4*j]=channels[step*j];
                pixels[4*j+1]=channels[step*j+step-1];
                pixels[4*j+2]=step==1 ? channels[j] : 0;
                pixels[4*j+3]=255;
            }
        } else fn(block,pixels,16);
        for (unsigned row=0;row<4 && 4*y+row<m.height;row++) {
            auto dst=t.rgba.data()+((4*y+row)*m.width+4*x)*4;
            memcpy(dst,pixels+16*row,min(4u,m.width-4*x)*4);
        }
    }
    return t;
}

struct Package {
    uint64_t data, count, table, entries, index, length;
    explicit Package(const File& f) {
        auto h=f.at<120>(0);
        require(!memcmp(h.data(),"KAPI",4) && le<uint16_t>(&h[6])==10,"Expected a T7 v10 XPAK.");
        auto field=[&](unsigned offset){return le<uint64_t>(&h[offset]);};
        data=field(32); count=field(48); table=field(56);
        entries=field(96); index=field(104); length=field(112);
        require(count<=MiB && entries<=MiB && data<=f.size && length<=64*MiB,"Invalid XPAK table.");
        f.check(table,count*24);
        f.check(index,length);
    }
    template<class Fn> void objects(const File& f,Fn fn) const {
        Bytes bytes(count*24);
        f.read(table,bytes.data(),bytes.size());
        for (size_t i=0;i<count;i++) {
            auto p=bytes.data()+i*24;
            uint64_t off=le<uint64_t>(p+8), len=le<uint64_t>(p+16)&0x00ffffffffffffffULL;
            require(off<=f.size-data,"Invalid object offset.");
            f.check(data+off,len);
            fn(le<uint64_t>(p), Object{data+off,len});
        }
    }
    template<class Fn> void visit(const File& f,Fn fn) const {
        Bytes bytes(length);
        f.read(index,bytes.data(),length);
        size_t pos=0;
        for (size_t i=0;i<entries;i++) {
            require(length-pos>=16,"Short XPAK index.");
            auto row=bytes.data()+pos;
            auto key=le<uint64_t>(row), len=le<uint64_t>(row+8);
            pos+=16;
            require(len<=length-pos && len<=64*1024,"Invalid XPAK metadata length.");
            if (!fn(key,metadata(string_view(reinterpret_cast<const char*>(row+16),len)))) break;
            pos+=len;
        }
    }
};

bool displayable(const ImageInfo& m) {
    return decoder(m.format) && m.size && m.width && m.height &&
           m.width<=4096 && m.height<=4096 && m.size<=64*MiB;
}

Result xpak(const File& file,unsigned wanted) {
    Package pkg(file);
    unordered_map<uint64_t,Object> objects;
    objects.reserve(pkg.count);
    pkg.objects(file,[&](uint64_t key,Object obj){objects.emplace(key,obj);});
    unsigned found=0;
    Result result;
    pkg.visit(file,[&](uint64_t key,const ImageInfo& m){
        auto it=objects.find(key);
        if (it==objects.end() || !displayable(m) || found++!=wanted) return true;
        result.texture=decode(m,unpack(file,it->second,m.size));
        ostringstream info;
        info << "T7 XPAK   /   " << pkg.count << " objects\nImage " << wanted+1 << "   /   "
             << m.width << " x " << m.height << "   /   " << m.format;
        result.summary=info.str();
        return false;
    });
    if (!result.summary.empty()) return result;
    if (wanted) throw out_of_range("End of texture list.");
    return {"T7 XPAK   /   "+to_string(pkg.count)+" objects\nChoose the zone folder for shared data.",{}};
}

// Only accept a single zero-based 16-bit triangle stream with tightly packed
// float3 positions followed by 16-byte attributes. Layouts requiring surface
// offsets, additional streams or skinning are deliberately left unresolved.
Mesh rigid(const string& name,const Bytes& raw) {
    if (raw.size()%16 || raw.size()<112) return {};
    size_t vertices=0;
    for (size_t p=0;p+16<=raw.size();p+=16) {
        size_t end=p+((12*vertices+15)&~size_t(15))+16*vertices;
        if (end>raw.size() || vertices>=65536) break;
        if (end<raw.size()) {
            for (unsigned j=0;j<16;j+=2)
                vertices=max(vertices,size_t(le<uint16_t>(raw.data()+p+j))+1);
            continue;
        }
        if (vertices<3 || p/2>vertices*12) break;
        size_t count=p/2;
        while (count && !le<uint16_t>(raw.data()+2*(count-1))) --count;
        count=(count+2)/3*3;
        if (!count || count>p/2 || p-count*2>=16) break;
        Mesh out{name,vector<uint16_t>(count),vector<float>(vertices*3)};
        memcpy(out.indices.data(),raw.data(),count*2);
        memcpy(out.xyz.data(),raw.data()+p,vertices*12);
        vector<bool> used(vertices,false);
        for (auto index:out.indices) {
            if (index>=vertices) return {};
            used[index]=true;
        }
        if (find(used.begin(),used.end(),false)!=used.end()) return {};
        for (float v:out.xyz) {
            if (!isfinite(v) || abs(v)>1e6f || (v!=0 && abs(v)<1e-25f)) return {};
        }
        for (size_t i=0;i<count;i+=3) {
            auto a=out.indices[i], b=out.indices[i+1], c=out.indices[i+2];
            if (a==b || a==c || b==c) return {};
        }
        return out;
    }
    return {};
}

struct Owned {
    int fd;
    explicit Owned(int input):fd(fcntl(input,F_DUPFD_CLOEXEC,0)) {
        require(fd>=0,"Cannot retain package descriptor.");
    }
    Owned(const Owned&)=delete;
    ~Owned(){close(fd);}
};
struct Archive {
    Owned handle;
    Local source;
    Package pkg;
    explicit Archive(int fd):handle(fd),source(handle.fd),pkg(File(source)) {}
};
struct Location { const Archive* archive; Object object; };
struct Entry { Location loc; ImageInfo info; };
} // namespace

Texture inlineImage(const string& name,span<const uint8_t> bytes) {
    string_view view(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    auto p=view.find(name+'\0');
    require(p!=view.npos && p>=112,"Missing HUD image");
    if(name=="t7_hud_zm_beastmode_grapplehook") {
        // The map embeds this image under a material with a shared name.
        size_t pos=p+328;
        require(pos<=bytes.size() && bytes.size()-pos==4096 &&
                le<uint16_t>(bytes.data()+pos-72)==64 && le<uint16_t>(bytes.data()+pos-70)==64 &&
                le<uint32_t>(bytes.data()+pos-32)==4096 && le<uint32_t>(bytes.data()+pos-24)==99,
                "Unsupported grapple HUD image");
        return decode({name,"BC7_SRGB","image",64,64,4096},Bytes(bytes.begin()+pos,bytes.end()));
    }
    auto h=bytes.data()+p;
    unsigned width=le<uint16_t>(h-72),height=le<uint16_t>(h-70),size=le<uint32_t>(h-32);
    size_t data=p+name.size()+1;
    if(name=="i_c_zom_zod_supp_partner_glasses2_g") {
        require(width==128 && height==128 && size==10936 && le<uint32_t>(h-24)==80 &&
                data+size<=bytes.size(),"Unknown partner lens format");
        return decode({name,"BC4","image",width,height,size},Bytes(bytes.begin()+data,bytes.begin()+data+size));
    }
    require(width>0 && height>0 && width<=2048 && height<=2048 &&
            le<uint32_t>(h-24)==98 && size==((width+3)/4)*((height+3)/4)*16 &&
            data+size<=bytes.size(),"Unsupported inline HUD layout");
    return decode({name,"BC7","image",width,height,size},Bytes(bytes.begin()+data,bytes.begin()+data+size));
}
void streamPatch(int fd,const function<void(span<const uint8_t>)>& consume) {
    Local source(fd);
    File file(source);
    auto header=file.at<0x98>(0);
    require(!memcmp(header.data(),"TAff0000",8) && le<uint32_t>(&header[8])==0x251 &&
            header[13]==1 && !header[14] && !header[15],"Expected a T7 PC zlib patch.");
    auto length=le<uint64_t>(&header[0x90]);
    require(length && length<=512*MiB,"Invalid zone length.");
    ZoneStream(file,0x248).stream(length,consume);
}

void streamCore(int fd,const function<void(span<const uint8_t>)>& consume) {
    Local source(fd);
    File file(source);
    auto header=file.at<0x98>(0);
    constexpr size_t length=0x219fbfed;
    require(!memcmp(header.data(),"TAff0000",8) && le<uint32_t>(&header[8])==0x251 &&
            header[13]==1 && !header[14] && !header[15] && le<uint64_t>(&header[0x90])==length,
            "Unsupported core_common revision.");
    ZoneStream(file,0x248).stream(length,consume);
}

struct Catalog::Impl {
    unordered_map<string,unique_ptr<Archive>> archives;
    unordered_map<uint64_t,Location> index;
    vector<Entry> images,meshes;
};
Catalog::Catalog():impl(make_unique<Impl>()) {}
Catalog::~Catalog()=default;

void Catalog::mount(string name,int fd) {
    require(impl->archives.size()<256 && !impl->archives.contains(name),"Duplicate or excessive package count.");
    auto archive=make_unique<Archive>(fd);
    auto* ptr=archive.get();
    require(impl->index.size()+ptr->pkg.count<=2*MiB,"Too many mounted objects.");
    vector<pair<uint64_t,Object>> rows;
    rows.reserve(ptr->pkg.count);
    ptr->pkg.objects(File(ptr->source),[&](uint64_t key,Object o){ rows.emplace_back(key,o); });
    impl->archives.emplace(std::move(name),std::move(archive));
    for (const auto& [key,o]:rows) impl->index.try_emplace(key,Location{ptr,o});
}

MapInfo Catalog::select(const string& package) {
    auto it=impl->archives.find(package);
    require(it!=impl->archives.end(),"Missing map package.");
    const Archive& a=*it->second;
    const File file(a.source);
    unordered_map<uint64_t,Object> local;
    a.pkg.objects(file,[&](uint64_t key,Object obj){ local.emplace(key,obj); });
    MapInfo stats;
    vector<Entry> images,meshes;
    require(a.pkg.entries<=150000,"Too many map references.");
    a.pkg.visit(file,[&](uint64_t key,ImageInfo m) {
        ++stats.references;
        auto found=impl->index.find(key);
        if (found==impl->index.end()) {
            ++stats.missing;
            return true;
        }
        Location loc=found->second;
        auto own=local.find(key);
        if (own!=local.end()) loc={&a,own->second};
        if (displayable(m)) images.push_back({loc,std::move(m)});
        else if (m.kind=="mesh" && m.size && m.size<=16*MiB)
            meshes.push_back({loc,std::move(m)});
        return true;
    });
    stats.images=images.size();
    stats.meshes=meshes.size();
    impl->images.swap(images);
    impl->meshes.swap(meshes);
    return stats;
}

unsigned Catalog::addImages(const string& package,const string& prefix) {
    auto& archive=*impl->archives.at(package);
    require(archive.pkg.entries<=150000,"Too many shared references.");
    archive.pkg.visit(File(archive.source),[&](uint64_t key,ImageInfo m){
        if(m.name.starts_with(prefix) && displayable(m)) {
            auto it=impl->index.find(key);
            if(it!=impl->index.end())impl->images.push_back({it->second,std::move(m)});
        }
        return true;
    });
    return impl->images.size();
}
Texture Catalog::image(unsigned index) const {
    if (index>=impl->images.size()) throw out_of_range("End of texture list.");
    auto& [loc,m]=impl->images[index];
    return decode(m,unpack(File(loc.archive->source),loc.object,m.size));
}
const string& Catalog::imageName(unsigned index) const {
    return impl->images.at(index).info.name;
}
uint64_t Catalog::imagePixels(unsigned index) const {
    const auto& m=impl->images.at(index).info;
    return uint64_t(m.width)*m.height;
}
Bytes Catalog::meshPayload(uint64_t key,unsigned size) const {
    auto it=impl->index.find(key);
    if(it==impl->index.end()) return {};
    const auto& loc=it->second;
    return unpack(File(loc.archive->source),loc.object,size);
}
Mesh Catalog::nextMesh(unsigned& cursor) const {
    while (cursor<impl->meshes.size()) {
        auto& [loc,m]=impl->meshes[cursor++];
        auto mesh=rigid(m.name,unpack(File(loc.archive->source),loc.object,m.size));
        if (!mesh.indices.empty()) return mesh;
    }
    return {};
}

Result load(int fd,unsigned image) {
    return load(Local(fd),image);
}
Result load(const Source& source,unsigned image) {
    File file(source);
    auto h=file.at<16>(0);
    if (!memcmp(h.data(),"TAff0000",8)) return directory(file,h.data());
    if (!memcmp(h.data(),"KAPI",4)) return xpak(file,image);
    throw runtime_error("Choose a T7 PC .ff or .xpak from the Steam zone directory.");
}
}
