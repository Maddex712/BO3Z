#pragma once
#include "zone.h"
#include <array>

namespace t7 {
using Vec = std::array<float,3>;
struct WorldVertex {
    Vec position;
    float u,v;
    uint32_t normal; // packed unsigned 10:10:10, high two bits unused here
};
struct Surface {
    Vec lo,hi;
    unsigned first,count,material;
    unsigned transform=0;
    unsigned object=~0u;
};
struct Transform {Vec origin,x,y,z;};
enum class Match { none, slot, name, variant };
struct Material {
    std::string name;
    int image=-1;
    Match match=Match::none;
    bool overlay=false,hidden=false;
    Vec tint{1,1,1};
    Vec secondary{1,1,1};
    int mask=-1,occlusion=-1,emission=-1,detail=-1;
};
struct Brush { Vec lo,hi; std::vector<Vec> rim; bool solid=true; };
struct Skin {
    std::array<uint8_t,4> weights;
    std::array<uint16_t,4> joints;
};
struct Model {
    std::vector<WorldVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Skin> skin;
    std::vector<unsigned> counts;
    std::vector<int> images;
};
using Quat=std::array<float,4>;
struct PoseJoint { Quat rotation; Vec translation; };
using Pose = std::vector<PoseJoint>;
struct Joint {
    std::string name;
    unsigned parent;
    Quat rotation;
    Vec offset;
};
struct ViewModel {
    std::vector<Joint> rig;
    Pose bind{};
    Bytes tracks;
    std::vector<std::string> names;
};
struct ZonePoint {std::string name; Vec pos;};
struct Light {Vec pos,color;float radius;};
struct Gate {std::string flag,target; Vec pos; int cost; float yaw=0;};
struct World {
    MapProgram program;
    Vec canalOrigin{};
    unsigned canalTransform=0,canalBrush=~0u;
    std::vector<std::string> districts;
    std::vector<ZonePoint> volumes,spawnLocations;
    std::vector<Gate> gates;
    std::vector<Light> lights;
    std::vector<Joint> rig;
    ViewModel bloodhound,rk5,keyRig;
    std::vector<WorldVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Surface> surfaces;
    std::vector<Material> materials;
    std::vector<Vec> spawns;
    std::vector<Vec> entrances;
    std::array<Model,2> bodies,heads;
    Model revolver,hands;
    Model burst,gate,summoningKey,gargoyle,powerBox;
    struct Box {Vec pos{},trigger{},light{};float yaw=0;};
    std::vector<Box> boxes;
    std::vector<SwitchBinding> switches;
    std::array<Material,11> boxMaterials;
    ViewModel boxRig,stairRig,grillRig;
    Model staircase,stairClip,grill;
    std::array<Material,12> stairMaterials;
    struct Placement {Vec pos{};float yaw=0;};
    Placement craneBase,crateStart,crateEnd,penDrop,penTable,ritualTable;
    Vec ritualTrigger{},defenseCenter{},defenseHalf{};
    Placement ritualAnchor,ritualCircle;
    Model circle;
    int wormGlow=-1;
    std::vector<Placement> defenseSpawns;
    ViewModel ritualRig,victimRig,wormRig;
    Model victim;
    Model ritualKey,relic;
    std::vector<Placement> keeperSpawns;
    Placement badgeCrate,badgeDrop,detectiveCircle;
    Vec detectiveTrigger{},detectiveAnchor{},detectiveCenter{};
    struct Hull {
        Vec center,half;
        struct Slab {Vec axis;float center,half;};
        std::vector<Slab> slabs;
    };
    std::vector<Hull> detectiveVolume;
    std::vector<Placement> detectiveSpawns;
    Model partner;
    Texture partnerLens;
    ViewModel partnerRig;
    std::vector<Placement> scriptTables;
    Vec badgeTrigger{},badgeHalf{};
    std::vector<Placement> badgeSpawns;
    Model crane,cargo,pen,keeper,badge;
    ViewModel keeperRig;
    ViewModel craneRig,cargoRig;
    std::array<Material,10> craneMaterials;
    std::array<Material,11> cargoMaterials;
    struct Stair {
        std::string flag;
        Placement base;
        std::vector<Placement> gates;
    };
    std::map<std::string,Stair> stairs;
    struct Hook {Vec pos;float yaw;};
    std::vector<Hook> hooks;
    Texture hookIcon;
    std::array<Model,2> tentacles;
    std::array<ViewModel,2> beastRig;
    std::vector<Vec> basins;
    Vec cratePos{},crateTrigger{},keyPos{};
    std::set<unsigned> keyCrate;
    std::map<std::string,Model> powerModels;
    Vec wallBuy{};
    Vec revive{};
    int reviveCircuit=0;
    float reviveYaw=0;
    int chalk=-1;
    int metal=-1;
    std::vector<Transform> transforms;
    std::vector<Brush> brushes;
    unsigned fixedTriangles{},fixedSurfaces{},nearby{},placed{};
    unsigned checkedSurfaces{};
};
World loadZod(int fd,const Catalog& packages,unsigned imageCount);
void loadWallBuy(World&,int coreFd,Catalog& packages,unsigned imageCount);
std::vector<std::string> scriptNames(std::span<const uint8_t> data);
float halfFloat(uint16_t bits);
}
