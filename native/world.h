#pragma once
#include "zone.h"
#include <array>

namespace t7 {
using Vec = std::array<float,3>;
struct WorldVertex {
    Vec position;
    float u,v;
    uint32_t color;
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
};
struct Brush { Vec lo,hi; std::vector<Vec> rim; };
struct World {
    std::vector<WorldVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Surface> surfaces;
    std::vector<Material> materials;
    std::vector<Vec> spawns;
    std::vector<Transform> transforms;
    std::vector<Brush> brushes;
    unsigned fixedTriangles{},fixedSurfaces{},nearby{},placed{};
    unsigned checkedSurfaces{};
};
World loadZod(int fd,const Catalog& packages,unsigned imageCount);
}
