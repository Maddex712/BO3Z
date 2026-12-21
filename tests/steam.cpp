#include "zone.h"
#include "world.h"
#include "solo.h"
#ifndef BO3Z_CPU_ONLY
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace fs=std::filesystem;
using namespace std;

struct Input {
    int fd;
    explicit Input(const fs::path& path):fd(open(path.c_str(),O_RDONLY|O_CLOEXEC)) {
        if (fd<0) throw runtime_error("Unable to open "+path.string());
    }
    ~Input(){close(fd);}
};

// Compare decoded bytes across Linux and the NDK's ARM64 build on a PC.
struct Fingerprint {
    uint64_t value=14695981039346656037ull;
    template<class T> void add(const vector<T>& data) {
        for (auto b:as_bytes(span(data))) value=(value^to_integer<uint8_t>(b))*1099511628211ull;
    }
};

#ifndef BO3Z_CPU_ONLY
struct Surface {
    static constexpr int side=256;
    EGLDisplay display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLContext context;
    EGLSurface surface;
    Surface() {
        EGLint fmt[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                      EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
                      EGL_DEPTH_SIZE,16,EGL_NONE};
        EGLint v[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        EGLint dims[]={EGL_WIDTH,side,EGL_HEIGHT,side,EGL_NONE};
        EGLConfig config; EGLint count=0;
        if (!eglInitialize(display,nullptr,nullptr) || !eglChooseConfig(display,fmt,&config,1,&count) || !count)
            throw runtime_error("Missing EGL configuration.");
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,v);
        surface=eglCreatePbufferSurface(display,config,dims);
        if (!eglMakeCurrent(display,surface,surface,context)) throw runtime_error("EGL context unavailable.");
        cout << glGetString(GL_RENDERER) << endl;
    }
    ~Surface() {
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglDestroySurface(display,surface);
        eglDestroyContext(display,context);
        eglTerminate(display);
    }
    t7::Bytes pixels() const {
        t7::Bytes out(side*side*4);
        glReadPixels(0,0,side,side,GL_RGBA,GL_UNSIGNED_BYTE,out.data());
        if (glGetError()) throw runtime_error("Readback failed.");
        return out;
    }
    void verifyTexture(const t7::Texture& tex) const {
        t7::draw(tex,side,side);
        auto framebuffer=pixels();
        GLint v[4];
        glGetIntegerv(GL_VIEWPORT,v);
        if(v[2]<1 || v[3]<1 || v[0]<0 || v[1]<0 || v[0]+v[2]>side || v[1]+v[3]>side)
            throw runtime_error("Texture viewport out of bounds");
        for(int y=0;y<v[3];++y) for(int x=0;x<v[2];++x) {
            int u=(2*x+1)*tex.width/(2*v[2]);
            int t=(2*(v[3]-1-y)+1)*tex.height/(2*v[3]);
            auto src=tex.rgba.begin()+4*(t*tex.width+u);
            auto dst=framebuffer.begin()+4*((y+v[1])*side+x+v[0]);
            if(!equal(src,src+4,dst)) throw runtime_error("Texture pixel mismatch");
        }
    }
    size_t coverage(const t7::Mesh& mesh) const {
        t7::drawMesh(mesh,side,side,0.37f);
        auto first=pixels();
        t7::drawMesh(mesh,side,side,1.43f);
        auto second=pixels();
        size_t lit=0,changed=0;
        for(size_t i=0;i<first.size();i+=4) {
            if(first[i]>32) ++lit;
            if(first[i]!=second[i]) ++changed;
        }
        return changed>8 ? lit : 0;
    }
};
#endif

int main(int argc,char** argv) try {
    if (argc==3 && string_view(argv[1])=="--script-test") {
        t7::Scripts scripts;
        auto p=scripts.select("zm_test",Input(argv[2]).fd);
        if(p.server.modules!=1 || p.client.modules!=1)
            throw runtime_error("Incorrect script dependency count");
        return 0;
    }
    if (argc<2 || argc>3) throw runtime_error("usage: steam-test /path/to/zone [map]");
    fs::path dir=argv[1];
    t7::Catalog catalog;
    vector<fs::path> files;
    for (const auto& f:fs::directory_iterator(dir)) {
        if (f.is_regular_file() && !f.is_symlink()) files.push_back(f.path());
    }
    sort(files.begin(),files.end());
    size_t ff=0,xp=0;
    for (const auto& file:files) {
        if (file.extension()==".ff") {
            auto result=t7::load(Input(file).fd);
            if (result.summary.empty()) throw runtime_error(file.string());
            ++ff;
        } else if (file.extension()==".xpak") {
            catalog.mount(file.stem().string(),Input(file).fd);
            ++xp;
        }
    }
    cout<<ff<<" fastfile directories, "<<xp<<" XPAKs"<<endl;
    t7::Scripts scripts;
    scripts.addShared(Input(dir/"core_patch.ff").fd);
    scripts.addShared(Input(dir/"zm_patch.ff").fd);
#ifndef BO3Z_CPU_ONLY
    Surface screen;
#endif
    unsigned maps=0,refs=0,images=0,meshes=0,missing=0;
    for (const auto& file:files) {
        string name=file.stem().string();
        if (file.extension()!=".ff" || !name.starts_with("zm_") || name.ends_with("_patch")
            || name=="zm_common" || name=="zm_levelcommon" || name=="zm_common_all" || name=="zm_patch") continue;
        if (argc==3 && name!=argv[2]) continue;
        auto info=catalog.select(name);
        auto program=scripts.select(name,Input(dir/(name+"_patch.ff")).fd);
        if (!program.server.entryBytes || !program.client.entryBytes)
            throw runtime_error("Missing compiled map scripts");
        cout<<"scripts="<<program.server.modules<<"+"<<program.client.modules
            <<" matching-symbols="<<program.server.matched+program.client.matched
            <<"/"<<program.server.imports+program.client.imports<<" ";
        refs+=info.references; missing+=info.missing;
        cout<<name<<" refs="<<info.references<<" missing="<<info.missing
            <<" textures="<<info.images<<" meshes="<<info.meshes<<flush;
        if (info.images<3 || !info.meshes) throw runtime_error("Missing map data");
        Fingerprint digest;
        for (unsigned i:{0u,info.images/2,info.images-1}) {
            auto texture=catalog.image(i);
            if (texture.rgba.empty() || texture.rgba.size()!=4ull*texture.width*texture.height)
                throw runtime_error("Texture read failed");
            digest.add(texture.rgba);
#ifndef BO3Z_CPU_ONLY
            screen.verifyTexture(texture);
#endif
            ++images;
        }
        unsigned cursor=0;
        for (unsigned n=0;n<3;) {
            auto mesh=catalog.nextMesh(cursor);
            if (mesh.indices.empty() || cursor>256) throw runtime_error("No validated geometry");
#ifndef BO3Z_CPU_ONLY
            if(screen.coverage(mesh)<32) throw runtime_error("Mesh render failed");
#endif
            digest.add(mesh.xyz);
            digest.add(mesh.indices);
            if (!n) cout<<" first="<<mesh.name<<" vertices="<<mesh.xyz.size()/3<<" triangles="<<mesh.indices.size()/3;
            ++n; ++meshes;
        }
        cout<<" candidates="<<cursor<<" sample="<<hex<<digest.value<<dec<<endl;
        if(name=="zm_zod") {
            auto w=t7::loadZod(Input(file).fd,catalog,info.images);
            w.program=t7::bootZod(Input(dir/"zm_zod_patch.ff").fd,Input(dir/"zm_patch.ff").fd,w.districts,w.hooks.size(),w.switches);
            if(w.basins.size()!=15 || w.keyCrate.size()!=2 || w.program.keyVisible ||
               w.program.beastCharges!=3 || w.program.mana!=1)throw runtime_error("Beast startup failed");
            {
                auto state=w.program;
                state.changeCharges(1);
                if(state.beastCharges!=3)throw runtime_error("Beast charge cap failed");
                state.changeCharges(-1);
                state.changeMana(-.5f);
                if(state.beastCharges!=2 || state.mana!=.5f || state.manaEmpty)
                    throw runtime_error("Beast player state mismatch");
                state.changeMana(-.75f);
                if(!state.manaEmpty || state.mana!=0)throw runtime_error("Missing empty mana notification");
                state.changeMana(1);state.changeCharges(1);
                state.revealKey();
                if(!state.keyVisible || !state.keyGlow || state.keyAnimation.empty() ||
                   state.beastCharges!=3 || state.mana!=1 || state.manaEmpty || w.program.keyVisible)
                    throw runtime_error("Quest or mana state leaked across sessions");
            }
            if(w.program.pickups.size()!=4 || w.program.pickups.at("insta_kill").duration!=30 ||
               w.program.pickups.at("double_points").duration!=30 || w.program.settings.at("zombie_powerup_drop_increment")!=2000 ||
               w.program.settings.at("zombie_powerup_drop_max_per_round")!=4)
                throw runtime_error("Power-up registration failed");
            if(w.program.links.size()!=159 || w.program.triggers.size()!=23 || w.program.serverFields.size()!=4 ||
               w.program.clientFields.size()!=2 || !w.program.initialized || w.program.waits.size()!=3 ||
               w.program.districtFields.size()!=3 || w.districts.size()!=4 || w.lights.size()<100 ||
               w.gates.size()!=15 || w.volumes.size()!=62 || w.spawnLocations.size()!=119)
                throw runtime_error("Map script or entity regression");
            for(auto& [district,task]:w.program.waits) {
                auto flag=task.required.at(0);
                constexpr unsigned field=0xf380b01d;
                if(flag!="connect_"+district+"_to_junction" || w.program.districtFields.at(district).at(field)!=0)
                    throw runtime_error("Incorrect district thread binding");
                auto p=w.program;
                p.resumeDistricts({"connect_start_to_junction"});
                if(p.instructions!=w.program.instructions)throw runtime_error("Woke unrelated thread");
                p.resumeDistricts({flag});
                auto after=p.waits.at(district);
                auto count=p.instructions;
                if(count<=w.program.instructions || after.required.size()!=2 || after.endOn.empty())
                    throw runtime_error("District wait did not advance");
                auto early=w.program,interrupted=p;
                early.resumeDistricts({flag,after.endOn});
                interrupted.resumeDistricts({flag,after.endOn});
                p.resumeDistricts({flag,after.required[1]});
                if(p.instructions!=count || p.districtFields.at(district).at(field))
                    throw runtime_error("Partial flag set completed a district");
                p.resumeDistricts({flag,after.required[0],after.required[1]});
                for(auto completed:{&early,&interrupted,&p}) {
                    unsigned done=completed->instructions;
                    completed->resumeDistricts({flag,after.endOn});
                    if(completed->waits.contains(district) || completed->waits.size()!=2 ||
                       completed->districtFields.at(district).at(field)!=1 || completed->instructions!=done)
                        throw runtime_error("District completion or replay regression");
                }
            }
            t7::loadWallBuy(w,Input(dir/"core_common.ff").fd,catalog,info.images);
            Fingerprint geometry;
            geometry.add(w.indices);
            geometry.add(w.vertices);
            unsigned matches[4]{};
            unsigned neon=0,fixtures=0;
            bool basin=false,teak=false,rainShell=false,truckShading=false;
            for(auto& m:w.materials) {
                if(m.name.starts_with("veh_t7_zmb_1931_flatebed_rain_decal"))rainShell=m.overlay;
                if(m.name=="mtl_veh_t7_zmb_1931_pickup_fenders_rusty")
                    truckShading=m.mask>=0 && m.occlusion>=0 && m.secondary!=t7::Vec{1,1,1};
                if(m.emission>=0) {
                    if(m.name.ends_with("_off"))throw runtime_error("Inactive fixture is glowing");
                    if(m.name.find("signage_neon")!=string::npos)++neon;
                    else ++fixtures;
                }
                if(m.name=="p7_zm_zod_beast_basin" && m.image>=0 &&
                   catalog.imageName(m.image)=="i_mtl_p7_zm_zod_beast_basin_c")basin=true;
                if(m.name=="t7_wood_planks_weathered_teak" && m.image>=0 &&
                   catalog.imageName(m.image)=="i_t7_wood_planks_weatherd_teak_c")teak=true;
            }
            if(!neon || !fixtures || !basin || !teak)throw runtime_error("Missing map lighting or color maps");
            if(!rainShell || !truckShading)throw runtime_error("Missing flatbed material layers");
            unsigned facade=0;
            bool trim=false;
            for(auto& s:w.surfaces)if(s.object!=~0u && w.materials.at(s.object).name=="3ab6ecf5a") {
                ++facade;
                auto& m=w.materials.at(s.material);
                if(m.name=="t7_brick_trim_worn_dirty_tan_wet")trim=true;
            }
            if(facade!=35 || !trim)throw runtime_error("Incomplete alley facade materials");
            for(auto& m:w.materials) ++matches[unsigned(m.match)];
            geometry.add(w.transforms);
            for(auto& brush:w.brushes) geometry.add(brush.rim);
            geometry.add(w.entrances);
            for(auto& [type,pickup]:w.program.pickups) {
                const auto& model=w.powerModels.at(pickup.model);
                if(model.vertices.empty() || model.indices.empty() || model.images.size()!=1)
                    throw runtime_error("Missing power-up mesh for "+type);
                geometry.add(model.vertices);geometry.add(model.indices);
                geometry.add(catalog.image(model.images.front()).rgba);
            }
            unsigned actorVertices=0;
            for(auto m:{&w.revolver,&w.hands,&w.burst,&w.bodies[0],&w.bodies[1],&w.heads[0],&w.heads[1],
                        &w.tentacles[0],&w.tentacles[1],&w.summoningKey,&w.keeper}) {
                if(m->vertices.empty() || m->skin.size()!=m->vertices.size() || m->counts.size()!=m->images.size())
                    throw runtime_error("Actor mesh regression");
                geometry.add(m->indices);geometry.add(m->vertices);geometry.add(m->skin);
                actorVertices+=m->vertices.size();
            }
            if(w.entrances.size()!=4) throw runtime_error("Starting zone entries changed");
            t7::Retail assets(w,Input(dir/"zm_common.ff").fd,Input(dir/"en_core_ui.ff").fd);
            auto sounds=t7::samples(Input(dir/"snd/all/zm_common.all.sabl").fd,Input(dir/"snd/all/zm_zod.all.sabl").fd);
            if(w.program.revivePrice!=500 || assets.hud.size()!=24 || assets.font.empty() || sounds.size()!=size_t(t7::Cue::count))
                throw runtime_error("Unexpected HUD or sound bank");
            geometry.add(assets.font);
            if(w.hooks.size()!=17 || w.program.hookReady.size()!=w.hooks.size() ||
               w.gargoyle.counts.size()!=2 || w.gargoyle.images.size()!=2)
                throw runtime_error("Incomplete grapple setup");
            {
                auto script=w.program;
                if(script.switches.size()!=16 || w.boxes.size()!=16 || assets.boxIdle.frames.size()!=35 ||
                   assets.boxStart.frames.size()!=17)throw runtime_error("Missing electrical boxes");
                for(size_t i=0;i<script.switches.size();i++) {
                    auto& box=script.switches[i];
                    if(abs(box.ready-i*.05)>.001 || box.light || box.interact!=2 ||
                       script.shockBox(i,box.ready-.01f,"zombie_beast_lightning_dwl",1) ||
                       script.shockBox(i,1,"pistol_burst",1) ||
                       script.shockBox(i,1,"zombie_beast_lightning_dwl",0))
                        throw runtime_error("Invalid trigger accepted");
                    string weapon="zombie_beast_lightning_dwl";
                    if(i%3)weapon+=to_string(1+i%3);
                    if(!script.shockBox(i,2,weapon,1) || box.light!=w.switches.at(i).circuit ||
                       box.signal!="power_on"+to_string(box.light) || box.interact ||
                       script.shockBox(i,3,weapon,1) || box.activated!=2 || w.program.switches[i].light)
                        throw runtime_error("Transformer script state mismatch");
                }
                auto& grate=script.grate;
                if(grate.signal!="power_on23" || grate.pc || grate.started!=2 || grate.duration!=1 ||
                   grate.offset(1)!=0 || grate.offset(2.5f)!=-32 || grate.offset(4)!=-64 ||
                   w.program.grate.offset(4)!=0 || !w.canalTransform)
                    throw runtime_error("Incorrect Canals grate motion");
                auto& badge=script.badge;
                if(script.breakBadgeCrate(2.9f) || !script.breakBadgeCrate(3) ||
                   script.breakBadgeCrate(3.1f) || script.advanceBadge(3.09f) ||
                   badge.visible || !script.advanceBadge(3.11f) || !badge.visible || !badge.usable ||
                   script.advanceBadge(4) || w.program.badge.started>=0)
                    throw runtime_error("Incorrect detective drop schedule");
                script.takeBadge(4);
                auto& guards=script.badgeAmbush;
                if(badge.visible || badge.usable || guards.mask!=2 || guards.start!=4 || guards.spawns.size()!=2 ||
                   guards.pc || abs(guards.close-5.85f)>.001f || script.ambush.start>=0 ||
                   assets.canalBreak.frames.size()!=211 || assets.canalBreak.events.size()!=1 ||
                   assets.canalBreak.events.front().second!=t7::Cue::bigBreak)
                    throw runtime_error("Incorrect detective ambush");
                auto& c=script.crane;
                if(c.signal!="power_on20" || c.state!=1 || c.started!=2 || c.wake!=11.5f ||
                   script.advanceCrane(11.49f) || c.visible || !script.advanceCrane(11.5f) ||
                   !c.visible || !c.usable || c.glow!=3 || script.advanceCrane(20))
                    throw runtime_error("Incorrect crane schedule");
                script.takePen(12);
                auto& a=script.ambush;
                if(a.pc || a.start!=12 || a.mask!=8 || a.open!=.25f || abs(a.close-5.85f)>.001f ||
                   a.spawns.size()!=2 || a.spawns[0].point!=0 || a.spawns[1].point!=1 ||
                   abs(a.spawns[0].time-2.75f)>.001f || abs(a.spawns[1].time-2.8f)>.001f)
                    throw runtime_error("Incorrect Keeper portal sequence");
                if(w.keeperSpawns.size()!=2 || assets.keeperRun.frames.size()!=58 ||
                   assets.keeperAttack.frames.size()!=32 || abs(assets.keeperStrike-.6f)>.001f ||
                   assets.keeperAim(0,0)[2]<55 || assets.keeperAim(0,0)[2]>85)
                    throw runtime_error("Keeper animation mismatch");
                if(c.visible || c.usable || c.glow || c.found!="memento_magician_found")
                    throw runtime_error("Invalid pen inventory");
                script.placePen();
                if(c.ritualState!=1 || c.questState!=2 || c.ready!="ritual_magician_ready" || w.program.crane.state)
                    throw runtime_error("Invalid magician quest fields");
                script.placeBadge();
                if(badge.ready!="ritual_detective_ready" || badge.ritualState!=1 || badge.questState!=2 ||
                   c.ready!="ritual_magician_ready" || w.program.badge.ritualState)
                    throw runtime_error("Detective placement changed another quest");
                auto tag=assets.ritualFrame(w,{},0).pen.at(0).translation;
                auto base=w.detectiveAnchor;
                for(int i=0;i<3;i++)base[i]+=tag[i];
                bool supported=false;
                for(auto& s:w.surfaces)if(s.object!=~0u && w.materials.at(s.object).name=="p7_zm_zod_table_ritual" &&
                    base[0]>=s.lo[0] && base[0]<=s.hi[0] && base[1]>=s.lo[1] && base[1]<=s.hi[1] &&
                    abs(base[2]-s.hi[2])<1.f)supported=true;
                if(!supported)throw runtime_error("No pedestal under the detective badge");
                if(w.defenseSpawns.size()!=4 || w.defenseHalf!=t7::Vec{552,381.5f,128} ||
                   assets.ritualStart.frames.size()!=61 || assets.ritualLoop.frames.size()!=31 ||
                   assets.ritualEnd.frames.size()!=211 || assets.ritualFast.frames.size()!=16 ||
                   assets.ritualIdle.frames.size()!=51 || assets.victimIntro.frames.size()!=417 ||
                   assets.victimLoop.frames.size()!=129 || assets.victimOutro.frames.size()!=102 ||
                   assets.wormIdle.frames.size()!=406 || assets.ritualEnd.events.size()!=3 ||
                   abs(assets.victimExit-55.f/30)>.001f || abs(assets.keyVanish-175.f/30)>.001f)
                    throw runtime_error("Unexpected magician defense assets");
                if(script.spawnInterval(1)!=2.f || abs(script.spawnInterval(2)-1.9f)>.0001f ||
                   abs(script.spawnInterval(10)-1.260499f)>.0001f || script.spawnInterval(75)!=.1f)
                    throw runtime_error("Incorrect solo spawn interval");
                auto& r=script.ritual;
                script.startRitual(15,assets.ritualEnd.duration());
                for(int tick=0;tick<=390;tick++) {
                    script.advanceRitual(15+tick/60.f,false,1,6,0);
                    if(r.spawn)throw runtime_error("Ignored defense actor limit");
                }
                if(r.active || r.outcomePC || r.complete || r.relic || !r.powerups || r.barrier ||
                   r.event!="ritual_magician_fail" || c.ritualState!=1 || r.progress!=0)
                    throw runtime_error("Cannot retry failed ritual");
                auto expectScene=[&](float time,bool key,bool victim,bool worm,bool pen=false) {
                    auto frame=assets.ritualFrame(w,r,time);
                    if(bool(frame.key)!=key || frame.victim.size()!=(victim?295u:0u) ||
                       frame.worm.size()!=(worm?40u:0u) || frame.pen.size()!=size_t(pen))
                        throw runtime_error("Incorrect ritual actors at "+to_string(time));
                };
                expectScene(22,false,false,false,true);
                script.startRitual(25,assets.ritualEnd.duration());
                int spawns=0;
                for(int tick=0;tick<1700;tick++) {
                    script.advanceRitual(25+tick/60.f,tick<90 || tick>=240,1,0,spawns%4);
                    spawns+=r.spawn;
                    float now=25+tick/60.f;
                    if(tick==90)expectScene(now,true,false,false,true);
                    if(tick==1320)expectScene(now,true,false,false);
                    if(tick==200 || tick==965 || tick==990 || tick==1210 || tick==1300)expectScene(now,true,true,false);
                    if(tick==1370)expectScene(now,true,false,true);
                    if(tick==1580 || tick==1670)expectScene(now,false,false,true);
                    if(tick==600 && (!r.active || !r.barrier || r.powerups || r.grace!=5 ||
                       r.duration!=20 || abs(r.progress-50)>.51f))
                        throw runtime_error("Wrong defense progress after reentry");
                    if(tick==1300 && (!r.complete || r.relic || !r.outcomePC))
                        throw runtime_error("Incorrect ritual ending wait");
                }
                if(r.event!="ritual_magician_succeed" || !r.relic || r.glow!=2 || r.outcomePC ||
                   r.progress!=100 || c.ritualState!=3 || c.questState!=3 || spawns<10 || spawns>11)
                    throw runtime_error("Incorrect magician reward");
                // Leave the first worm on its pedestal through a failed
                // attempt and a successful defense in the other district.
                auto& ruby=script.detectiveRitual;
                script.startRitual(55,assets.ritualEnd.duration(),t7::MapProgram::Site::Detective);
                if(!ruby.active || ruby.location!=2 || ruby.duration!=25 || abs(ruby.step-.4f)>.0001f ||
                   ruby.event!="ritual_detective_start")
                    throw runtime_error("Incorrect Ruby Rabbit start");
                for(int i=0;i<400;i++)script.advanceRitual(55+i/60.f,false,1,0,i%7);
                if(ruby.event!="ritual_detective_fail" || ruby.complete || badge.ritualState!=1 || !r.relic)
                    throw runtime_error("Failed detective ritual damaged magician reward");
                script.startRitual(62,assets.ritualEnd.duration(),t7::MapProgram::Site::Detective);
                int portals=0;
                for(int i=0;i<1700;i++) {
                    script.advanceRitual(62+i/60.f,true,1,0,portals%7);
                    if(ruby.spawn)portals++;
                    if(i==380 && assets.ritualFrame(w,ruby,62+i/60.f).victim.size()!=295)
                        throw runtime_error("Missing partner at Ruby Rabbit");
                }
                if(portals<7 || !ruby.complete || !ruby.relic || ruby.glow!=2 || badge.ritualState!=3 ||
                   ruby.event!="ritual_detective_succeed" || !r.relic || c.ritualState!=3)
                    throw runtime_error("Incomplete pair of ritual rewards");
                r.relic=false;
                expectScene(91,false,false,false);
                if(assets.cargo.frames.size()!=356 || assets.crane.frames.size()!=561 ||
                   assets.cargoVisibility.size()!=11 || assets.cargoVisibility[8].first<.75f ||
                   assets.cargoVisibility[8].first!=assets.cargoVisibility[9].second)
                    throw runtime_error("Missing crate break animation");
                if(assets.canalVisibility.size()!=11 || abs(assets.canalVisibility[8].first*210-3)>.01f ||
                   assets.canalVisibility[8].first!=assets.canalVisibility[9].second)
                    throw runtime_error("Canals crate visibility timing");
                // The back boards stay vertical in the final Canals model.
                // Recompose the joint orientation with its rotated storage pose.
                auto& board=assets.canalBreak.frames.back().at(17).rotation;
                auto& stored=w.cargoRig.bind.at(17).rotation;
                float qdot=board[3]*stored[3];
                for(int i=0;i<3;i++)qdot-=board[i]*stored[i];
                if(abs(abs(qdot)-1)>.001f)throw runtime_error("Rotated Canals debris");
                auto& delta=assets.cargo.frames.back().at(0).translation;
                float angle=2*atan2(w.craneRig.bind.at(2).rotation[2],w.craneRig.bind.at(2).rotation[3]);
                auto& p=w.crateStart.pos;
                auto& q=w.crateEnd.pos;
                if(hypot(p[0]+cos(angle)*delta[0]-sin(angle)*delta[1]-q[0],
                         p[1]+sin(angle)*delta[0]+cos(angle)*delta[1]-q[1])>4 ||
                   abs(p[2]+delta[2]-q[2])>.1f)
                    throw runtime_error("Crate missed its landing");
            }
            for(size_t i=0;i<w.hooks.size();i++)if(abs(w.program.hookReady[i]-float(i)*.05f)>.0001f)
                throw runtime_error("Grapple script timing changed");
            geometry.add(catalog.image(w.wormGlow).rgba);
            geometry.add(w.partner.vertices);geometry.add(w.partner.indices);geometry.add(w.partner.skin);
            for(int i:w.partner.images) {
                if(i==-2)geometry.add(w.partnerLens.rgba);
                else geometry.add(catalog.image(i).rgba);
            }
            for(auto mesh:{&w.staircase,&w.stairClip,&w.grill,&w.crane,&w.cargo,&w.pen,&w.badge,&w.ritualKey,&w.victim,&w.relic,&w.circle}) {
                geometry.add(mesh->vertices);geometry.add(mesh->indices);geometry.add(mesh->skin);
                for(int i:mesh->images)geometry.add(catalog.image(i).rgba);
            }
            geometry.add(w.powerBox.vertices);geometry.add(w.powerBox.indices);
            for(int i:w.powerBox.images)geometry.add(catalog.image(i).rgba);
            geometry.add(w.gargoyle.vertices);geometry.add(w.gargoyle.indices);
            for(int i:w.gargoyle.images)geometry.add(catalog.image(i).rgba);
            for(float x:{-1.f,-.998f,0.f,.99f,1.f}) {
                auto target=t7::Vec{x*350,350*sqrt(1-x*x),7};
                auto pose=assets.anchorClaw(w.beastRig[0],assets.grapplePull.frames.front(),target,1);
                auto& joint=pose[94];
                auto [a,b,c,d]=joint.rotation;
                auto dir=t7::Vec{1-2*(b*b+c*c),2*(a*b+c*d),2*(a*c-b*d)};
                for(int i=0;i<3;++i) {
                    float diff=joint.translation[i]+dir[i]*w.beastRig[0].bind[94].translation[0]-target[i];
                    if(!isfinite(diff) || abs(diff)>.001f)throw runtime_error("Claw anchor drift");
                }
            }
            for(auto& [key,image]:assets.hud) geometry.add(image.rgba);
            size_t poses=0;
            for(auto clip:{&assets.walk,&assets.alternate,&assets.attack,&assets.death,&assets.idle,&assets.fire,&assets.reload,
                           &assets.burstIdle,&assets.burstFire,&assets.burstReload,&assets.burstEmpty,&assets.melee,
                           &assets.beastIdle[0],&assets.beastIdle[1],&assets.beastStrike[0],&assets.beastRaise[0],
                           &assets.beastRun[0],&assets.beastShock,&assets.keyIdle,&assets.crane,&assets.cargo,
                           &assets.keeperRun,&assets.keeperAttack,&assets.ritualStart,&assets.ritualLoop,&assets.ritualEnd,
                           &assets.ritualFast,&assets.ritualIdle,&assets.victimIntro,&assets.victimLoop,
                           &assets.victimOutro,&assets.wormIdle,
                           &assets.grappleOut,&assets.grapplePull,&assets.grappleIn,&assets.boxStart,&assets.boxIdle}) {
                if(clip->frames.size()<2 || !(clip->fps>0)) throw runtime_error("Missing XAnim frames");
                poses+=clip->frames.size();
            }
            t7::Walker player(w);
            {
                auto ray=[&](float z){return player.trace({1440,-3490,z},{1,0,0},50);};
                if(abs(ray(132)-16)>.01f)throw runtime_error("Canals grate starts open");
                player.moveGrate(-16);
                if(abs(ray(121)-16)>.01f || ray(144)<25)throw runtime_error("Grate collision lost during travel");
                player.moveGrate(-64);
                if(ray(132)<25)throw runtime_error("Invisible clip remains in Canals");
            }
            t7::Solo game(player,w,assets);
            if(abs(player.trace({1440,-3490,132},{1,0,0},50)-16)>.01f)
                throw runtime_error("Canals grate failed to reset");
            for(int tick=0;tick<180;++tick) {
                t7::Input input;
                input.fire=tick==1;
                input.reload=tick==32;
                game.advance(1.f/60,input);
            }
            vector<t7::Cue> events;
            for(auto event:game.sounds) if(event==t7::Cue::load || event>=t7::Cue::latch) events.push_back(event);
            if(events!=vector{t7::Cue::load,t7::Cue::latch,t7::Cue::shellsOut,t7::Cue::shellsIn,t7::Cue::close}
                || assets.burstReload.events.size()!=2 || assets.burstEmpty.events.size()!=4)
                throw runtime_error("Reload notify order changed");
            if(game.alive()!=2 || game.mag!=8 || game.reserve!=31)
                throw runtime_error("Round one spawn or reload failed");
            for(int tick=0;tick<1800 && game.health;++tick) game.advance(1.f/60,{});
            if(game.health) throw runtime_error("No lethal contact at spawn");
            game.reset();
            if(game.health!=100 || game.alive() || game.reserve!=32)
                throw runtime_error("Round reset failed");
            // Exercise every callback independent of the random drop order.
            auto take=[&](string type) {
                game.drops.push_back({type,player.feet()});
                game.advance(1.f/60,{});
                if(!game.drops.empty() || !game.pickupMessage)throw runtime_error("Uncollected "+type);
            };
            game.drops.push_back({"nuke",player.feet(),.01f});
            game.advance(1.f/60,{});
            if(!game.drops.empty() || game.pickupId || game.points!=500)throw runtime_error("Expired pickup applied");
            game.reserve=1;game.mag=3;game.ownsBurst=true;
            take("full_ammo");
            if(game.mag!=3 || game.reserve!=64)throw runtime_error("Max Ammo modified clip or missed reserve");
            game.advance(1.f/60,{.swapGun=true});
            if(!game.burst || game.reserve!=120)throw runtime_error("Stored weapon missed Max Ammo");
            game.reset();
            take("double_points");take("insta_kill");
            if(game.doublePoints<29.9f || game.instaKill!=30)throw runtime_error("Timed pickup duration");
            auto target=player.feet();
            target[0]+=55;
            game.camera.yaw=game.camera.pitch=0;
            game.enemies.push_back({target,0,1000});
            game.advance(1.f/60,{.melee=true});
            if(game.kills!=1 || game.points!=760)throw runtime_error("Timed pickups failed on melee");
            for(int i=0;i<180;++i)game.advance(1.f/60,{});
            int alive=game.alive();
            take("nuke");
            if(!alive || game.alive() || game.kills!=alive+1 || game.points!=1560)
                throw runtime_error("Nuke damage or Double Points failed");
            game.doublePoints=game.instaKill=.01f;
            game.advance(1.f/60,{});
            if(game.doublePoints || game.instaKill)throw runtime_error("Timed effect never expired");
            take("insta_kill");
            game.reset();
            if(game.pickupId || game.instaKill || game.pickupMessage)throw runtime_error("Pickup survived restart");
            if(assets.beastIdle[0].frames.size()!=358 || assets.beastIdle[1].frames.size()!=358 ||
               assets.keyIdle.frames.size()!=61)throw runtime_error("Incorrect Beast animation length");
            for(int i=0;i<160 && game.basin()<0;++i) {
                auto eye=game.camera.eye;
                auto closest=*min_element(w.basins.begin(),w.basins.end(),[&](auto a,auto b) {
                    return hypot(a[0]-eye[0],a[1]-eye[1])<hypot(b[0]-eye[0],b[1]-eye[1]);
                });
                game.camera.yaw=atan2(closest[1]-eye[1],closest[0]-eye[0]);
                game.advance(1.f/60,{.forward=1});
            }
            auto human=game.player.feet();
            game.advance(1.f/60,{.interact=true});
            if(!game.beast || game.scripts.beastCharges!=2)throw runtime_error("Basin activation failed");
            for(int i=0;i<1498;++i)game.advance(1.f/60,{});
            if(!game.beast || game.scripts.mana>.003f)throw runtime_error("Early Beast timeout");
            game.advance(1.f/60,{});
            if(game.beast || game.basin()>=0 || !game.scripts.manaEmpty || player.feet()!=human)
                throw runtime_error("Automatic Beast return failed");
            // Use a fixed street position to isolate grapple selection and
            // cancellation from the full walking route tested by the viewer.
            auto face=[&](t7::Vec target) {
                auto p=game.camera.eye;
                game.camera.yaw=atan2(target[1]-p[1],target[0]-p[0]);
                game.camera.pitch=atan2(target[2]-p[2],hypot(target[0]-p[0],target[1]-p[1]));
            };
            for(bool cancel:{true,false}) {
                game.reset();
                player.reset(human);game.camera.eye=player.eye();
                face(w.basins.at(2));game.advance(1.f/60,{.interact=true});
                for(int i=0;i<55;i++)game.advance(1.f/60,{});
                face(w.hooks.at(8).pos);
                if(!game.beast || game.hookTarget()>=0)throw runtime_error("Grapple through obstruction");
                player.reset({2264,-5332,130});game.camera.eye=player.eye();
                face(w.hooks[8].pos);
                game.advance(1.f/120,{.aim=true});
                for(int i=0;i<33;i++)game.advance(1.f/60,{});
                if(game.pulling!=8 || player.grounded())throw runtime_error("Short grapple tap lost");
                if(cancel)game.advance(1.f/60,{.interact=true});
                else {
                    for(int i=0;i<65;i++)game.advance(1.f/60,{.aim=true});
                    if(game.pulling>=0 || !player.grounded() || abs(player.feet()[2]-382.5f)>2)
                        throw runtime_error("Unsafe grapple landing");
                    game.advance(1.f/60,{.interact=true});
                }
                if(game.beast || game.pulling>=0 || !player.grounded() || player.feet()!=human)
                    throw runtime_error("Failed grapple return");
            }
            if(w.stairs.size()!=5 || assets.stairsOpen.events.size()!=8 || assets.grillOpen.events.size()!=3)
                throw runtime_error("Missing stair bundles or notifies");
            for(auto& [name,route]:w.stairs) {
                auto p=route.base.pos;
                float c=cos(route.base.yaw),s=sin(route.base.yaw);
                for(bool power:{false,true}) {
                    game.reset();
                    if(power) {
                        size_t index=game.scripts.stairSwitch.at(name);
                        if(!game.scripts.shockBox(index,1,"zombie_beast_lightning_dwl",1))
                            throw runtime_error("No stair trigger");
                        game.elapsed=1;
                        for(int i=0;i<90;i++)game.advance(1.f/60,{});
                        if(game.flags.contains(route.flag))throw runtime_error("Stairs open before clip ends");
                        for(int i=0;i<75;i++)game.advance(1.f/60,{});
                        if(!game.flags.contains(route.flag) ||
                           count(game.sounds.begin(),game.sounds.end(),t7::Cue::stairLatch)!=1 ||
                           count(game.sounds.begin(),game.sounds.end(),t7::Cue::step0)!=2)
                            throw runtime_error("Stair event or path missing");
                    }
                    player.reset({p[0]-60*c,p[1]-60*s,p[2]+10});
                    for(int i=0;i<105;i++)player.move(1.f/60,165*c,165*s);
                    auto at=player.feet();
                    float along=(at[0]-p[0])*c+(at[1]-p[1])*s;
                    if(power?(along<210 || at[2]<p[2]+116):along>=0)
                        throw runtime_error("Stair collision regression in "+name);
                }
            }
            game.reset();
            if(w.brushes.size()<33000 || w.placed<58000) throw runtime_error("Placement or collision regression");
            cout<<"world="<<w.checkedSurfaces<<" static="<<w.fixedSurfaces
                <<" triangles="<<w.fixedTriangles<<" spawns="<<w.spawns.size()
                <<" props="<<w.placed<<"/"<<w.nearby<<" brushes="<<w.brushes.size()
                <<" actorVertices="<<actorVertices
                <<" instructions="<<w.program.instructions<<" neon="<<neon<<" fixtures="<<fixtures<<" poses="<<poses<<" hud="<<assets.hud.size()<<" solo=ok"
                <<" inline="<<matches[1]<<" name="<<matches[2]<<" variant="<<matches[3]
                <<" neutral="<<matches[0]<<" geometry="<<hex<<geometry.value<<dec<<endl;
        }
        ++maps;
    }
    cout<<"maps="<<maps<<" refs="<<refs<<" missing="<<missing<<" textures="<<images
        <<" rigid meshes="<<meshes<<endl;
#ifndef BO3Z_CPU_ONLY
    cout<<"Verified texture pixels and drew each mesh at two angles"<<endl;
#endif
    return maps && !missing ? 0 : 1;
} catch(const exception& e) {
    cerr<<" error: "<<e.what()<<endl;
    return 1;
}
