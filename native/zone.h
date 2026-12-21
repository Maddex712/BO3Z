#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <memory>
#include <functional>
#include <span>
#include <vector>
#include <map>
#include <set>

namespace t7 {
using Bytes = std::vector<uint8_t>;
struct Texture {
    std::string name, format;
    uint32_t width{}, height{};
    Bytes rgba;
};
struct Result {
    std::string summary;
    Texture texture;
};
Texture inlineImage(const std::string& name,std::span<const uint8_t> bytes);
struct Mesh {
    std::string name;
    std::vector<uint16_t> indices;
    std::vector<float> xyz;
};
struct MapInfo {
    uint32_t references{}, missing{}, images{}, meshes{};
};
struct ScriptStats {
    unsigned modules{}, includes{}, exports{}, imports{}, matched{}, entryBytes{};
};
struct ProgramInfo { ScriptStats server, client; };
// Caller retains fd. Only the patch's uncompressed block is live during each call.
void streamPatch(int fd,const std::function<void(std::span<const uint8_t>)>& consume);
void streamCore(int fd,const std::function<void(std::span<const uint8_t>)>& consume);
struct ZoneLink {
    std::string from,to,flag;
    int enabled,sourceWeight,targetWeight;
};
struct SwitchBinding { std::string target; int circuit; };
struct MapProgram {
    struct Transformer {
        SwitchBinding binding;
        float ready=-1,activated=-1;
        int interact=0,light=0;
        size_t damagePC=0,powerPC=0;
        std::string signal,animation,startSound,loopSound;
    };
    std::vector<Transformer> switches;
    std::map<std::string,size_t> stairSwitch;
    std::shared_ptr<const Bytes> transformerCode;
    bool shockBox(size_t index,float time,std::string weapon,int damage);
    struct Pickup {
        std::string model,label;
        unsigned callback=0;
        int duration=0;
    };
    std::map<std::string,Pickup> pickups;
    std::map<std::string,int> settings;
    struct Frame {
        unsigned symbol;
        size_t pc;
        std::vector<std::string> locals;
    };
    struct Thread {
        std::vector<Frame> frames;
        std::vector<std::string> required;
        std::string endOn;
    };
    std::shared_ptr<const Bytes> code,beastCode,questCode;
    bool keyVisible=false,keyGlow=false;
    std::string keyAnimation;
    void revealKey();
    struct Memento {
        std::string signal,found,item,pickupSound,ready;
        int ritualState=0,questState=0;
        size_t pc=0;
        float started=-1,wake=-1;
        int state=0,glow=0;
        bool positioned=false,oriented=false,visible=false,usable=false;
    } crane,badge;
    struct Grate {
        std::string signal;
        size_t pc=0;
        float started=-1,duration=0,distance=0;
        float offset(float time) const;
    } grate;
    struct Ambush {
        size_t pc=0;
        std::string district;
        float start=-1,open=-1,close=-1;
        int mask=0;
        struct Spawn {float time;unsigned point;};
        std::vector<Spawn> spawns;
    } ambush,badgeAmbush;
    std::shared_ptr<const Bytes> craftCode;
    bool advanceCrane(float time);
    bool breakBadgeCrate(float time);
    bool advanceBadge(float time);
    void takeBadge(float time);
    void takePen(float time);
    void placePen();
    void placeBadge();
    enum class Site { Magician,Detective };
    struct Ritual {
        Site site=Site::Magician;
        size_t defensePC=0,spawnPC=0,outcomePC=0;
        float started=0,defenseAt=0,spawnAt=0,outcomeAt=0,endDuration=0;
        float progress=0,duration=0,step=0,grace=0,spawnDelay=0;
        int inside=-1,round=0,alive=0,point=-1,location=0,glow=0;
        bool present=false,active=false,complete=false,relic=false,powerups=true;
        bool barrier=false,spawn=false;
        std::string event;
    } ritual,detectiveRitual;
    Site currentSite=Site::Magician;
    const Ritual& currentRitual() const {return currentSite==Site::Magician?ritual:detectiveRitual;}
    Ritual& currentRitual() {return currentSite==Site::Magician?ritual:detectiveRitual;}
    std::shared_ptr<const Bytes> defenseCode;
    std::vector<float> spawnIntervals;
    float spawnInterval(int round) const;
    void startRitual(float time,float endDuration,Site site=Site::Magician);
    void advanceRitual(float time,bool present,int round,int alive,int point);
    int beastCharges=0;
    float mana=0;
    bool manaEmpty=false;
    std::vector<float> hookReady;
    void changeCharges(int delta);
    void changeMana(float delta);
    std::map<uint32_t,int> serverFields,clientFields;
    std::vector<ZoneLink> links;
    std::vector<std::pair<std::string,std::string>> triggers;
    std::map<std::string,int> zones;
    std::vector<std::string> initial;
    unsigned instructions=0;
    int revivePrice=0;
    std::map<std::string,Thread> waits;
    std::map<std::string,std::map<uint32_t,int>> districtFields;
    bool initialized=false;
    void resumeDistricts(const std::set<std::string>& flags);
};
// Runs the map-local startup exports with native zone bindings.
MapProgram bootZod(int mapPatchFd,int sharedPatchFd,const std::vector<std::string>& districts,size_t hooks,
                   const std::vector<SwitchBinding>& switches);
class Scripts {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Scripts();
    ~Scripts();
    void addShared(int patchFd);
    ProgramInfo select(const std::string& map,int patchFd);
};
// A map's own index can contain references to data in other packages.
// The catalog keeps its own descriptors until destruction.
class Catalog {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Catalog();
    ~Catalog();
    void mount(std::string name,int fd);
    MapInfo select(const std::string& package);
    unsigned addImages(const std::string& package,const std::string& prefix);
    Texture image(unsigned index) const;
    // Return a reference into the current package. Invalid after select().
    const std::string& imageName(unsigned index) const;
    uint64_t imagePixels(unsigned index) const;
    Bytes meshPayload(uint64_t key,unsigned size) const;
    // Advances cursor past unsupported mesh layouts, returning only rigid geometry.
    Mesh nextMesh(unsigned& cursor) const;
};
// The caller owns the seekable descriptor. All I/O uses positional reads.
Result load(int fd, unsigned image = 0);
struct Source {
    uint64_t size;
    virtual void readAt(uint64_t pos, void* dst, size_t n) const = 0;
    virtual ~Source() = default;
};
Result load(const Source& source, unsigned image = 0);
void draw(const Texture& image, int viewportWidth, int viewportHeight);
void drawMesh(const Mesh& mesh, int width, int height, float angle);
}
