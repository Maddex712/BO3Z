#include "scene.h"
#include "walk.h"
#include <SDL2/SDL.h>
#include <GLES3/gl3.h>
#include <png.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
using namespace std;
namespace fs=std::filesystem;

struct File {
    int fd;
    explicit File(const fs::path& path):fd(open(path.c_str(),O_RDONLY|O_CLOEXEC)) {
        if(fd<0) throw runtime_error("Missing "+path.filename().string());
    }
    ~File(){close(fd);}
};
struct Display {
    SDL_Window* window=nullptr;
    SDL_GLContext context=nullptr;
    explicit Display(bool batch) {
        if(SDL_Init(SDL_INIT_VIDEO)) throw runtime_error(SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
        window=SDL_CreateWindow("BO3Z | Shadows of Evil | Solo",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
            1280,720,SDL_WINDOW_OPENGL|(batch?SDL_WINDOW_HIDDEN:SDL_WINDOW_RESIZABLE));
        if(!window || !(context=SDL_GL_CreateContext(window))) throw runtime_error(SDL_GetError());
        if(!batch) SDL_GL_SetSwapInterval(1);
        cout<<glGetString(GL_RENDERER)<<endl;
    }
    ~Display(){SDL_GL_DeleteContext(context);SDL_DestroyWindow(window);SDL_Quit();}
};

t7::Bytes readback(int w,int h) {
    t7::Bytes pixels(w*h*4);
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    if(glGetError()) throw runtime_error("World readback failed");
    return pixels;
}
void save(const string& path,const t7::Bytes& pixels,int w,int h) {
    png_image image{};
    image.version=PNG_IMAGE_VERSION;
    image.width=w;
    image.height=h;
    image.format=PNG_FORMAT_RGBA;
    if(!png_image_write_to_file(&image,path.c_str(),0,pixels.data(),-4*w,nullptr))
        throw runtime_error("PNG write failed");
}

#include "play.h"

int main(int argc,char** argv) try {
    if(argc<2 || argc>3) throw runtime_error("usage: viewer zone [local capture directory]");
    bool batch=argc==3;
    fs::path zone=argv[1];
    t7::Catalog catalog;
    vector<fs::path> paths;
    for(auto& entry:fs::directory_iterator(zone))
        if(entry.is_regular_file() && !entry.is_symlink() && entry.path().extension()==".xpak")
            paths.push_back(entry.path());
    sort(paths.begin(),paths.end());
    for(auto& path:paths) catalog.mount(path.stem().string(),File(path).fd);
    auto info=catalog.select("zm_zod");
    if(info.missing) throw runtime_error("Missing shared zm_zod XPAK objects");
    auto world=t7::loadZod(File(zone/"zm_zod.ff").fd,catalog,info.images);
    world.program=t7::bootZod(File(zone/"zm_zod_patch.ff").fd,File(zone/"zm_patch.ff").fd,world.districts,world.hooks.size(),world.switches);
    cout<<world.program.waits.size()<<" district threads waiting, "<<world.lights.size()<<" map lights"<<endl;
    cout<<"Zod script instructions "<<world.program.instructions<<", links "<<world.program.links.size()
        <<", gates "<<world.gates.size()<<", areas "<<world.volumes.size()<<", entrances "<<world.spawnLocations.size()<<endl;
    uint64_t total=0,texturedArea=0;
    for(const auto& s:world.surfaces) {
        const auto& m=world.materials.at(s.material);
        if(m.hidden || (m.overlay && m.image<0)) continue;
        total+=s.count/3;
        if(m.image>=0 || m.mask>=0 || m.occlusion>=0) texturedArea+=s.count/3;
    }
    cout<<"Color, mask or occlusion bindings on "<<texturedArea<<"/"<<total<<" drawable triangle instances"<<endl;
    t7::Walker walker(world);
    cout<<world.brushes.size()<<" solid prisms"<<endl;
    if(batch && string_view(argv[2])=="--walk-test") {
        for(auto spawn:world.spawns) {
            walker.reset(spawn);
            auto p=walker.feet();
            if(p[2]<122 || p[2]>134) throw runtime_error("Unexpected spawn floor");
            cout<<"spawn "<<p[0]<<" "<<p[1]<<" ground "<<p[2]<<endl;
            walker.move(.20f,0,0,true);
            if(walker.grounded() || walker.feet()[2]<p[2]+15) throw runtime_error("Jump failed");
            for(int i=0;i<8;i++) walker.move(.1f,0,0);
            if(!walker.grounded() || abs(walker.feet()[2]-p[2])>.5f) throw runtime_error("Landing failed");
            for(auto dir:{t7::Vec{1,0},t7::Vec{0,1},t7::Vec{0,-1},t7::Vec{-1,0}}) {
                walker.reset(spawn);
                for(int i=0;i<20;i++) walker.move(.1f,dir[0]*190,dir[1]*190);
                auto q=walker.feet();
                cout<<"  "<<dir[0]<<","<<dir[1]<<" -> "<<q[0]<<" "<<q[1]<<" "<<q[2]<<endl;
                if(q[2]<60 || q[2]>240) throw runtime_error("Escaped the alley");
                if(dir[0]>0 && q[0]-p[0]<280) throw runtime_error("Could not walk down the alley");
                if(dir[1]<0 && (q[1]<-5459 || q[1]>-5456))
                    throw runtime_error("South wall stop disagrees with map");
                if(spawn[0]==776 && dir[1]>0 && abs(q[1]+5238)>.1f)
                    throw runtime_error("Storefront clip brush missed");
            }
        }
        walker.reset(world.spawns[0]);
        for(int i=0;i<10;i++) walker.move(.1f,150,-105);
        auto truckStop=walker.feet();
        cout<<"Truck approach "<<truckStop[0]<<" "<<truckStop[1]<<" "<<truckStop[2]<<endl;
        if(!walker.grounded() || abs(truckStop[0]-991)>3 || abs(truckStop[1]+5378)>3)
            throw runtime_error("Unexpected slide or stop at the truck");
        return 0;
    }
    cout<<world.placed<<"/"<<world.nearby<<" map props, "<<world.vertices.size()<<" vertices"<<endl;
    Display display(batch);
    t7::Scene scene(world,catalog);
    cout<<scene.textures()<<" textures uploaded"<<endl;
    auto spawn=[&](int i) {
        walker.reset(world.spawns.at(i));
        t7::Camera c{walker.eye(),0,0};
        return c;
    };
    t7::Camera c=spawn(0);
    bool soloTestMode=batch && string_view(argv[2])=="--solo-test";
    if(batch && !soloTestMode) {
        if(string_view(argv[2])=="--smoke") {
            scene.draw(c,960,540);
            auto first=readback(960,540);
            SDL_GL_SwapWindow(display.window);
            scene.draw(c,960,540,false);
            if(first==readback(960,540)) throw runtime_error("Texture toggle had no effect");
            SDL_GL_SwapWindow(display.window);
            for(int i=0;i<24;i++) walker.move(1.f/60,180,0);
            c.eye=walker.eye();
            if(c.eye[0]<925 || !walker.grounded()) throw runtime_error("No walking progress");
            scene.draw(c,960,540);
            if(first==readback(960,540)) throw runtime_error("Moving the camera had no effect");
            scene.draw(spawn(0),960,540);
            if(first!=readback(960,540)) throw runtime_error("Spawn reset changed the frame");
            cout<<"PASS texture toggle, movement and spawn reset"<<endl;
            c=spawn(0);
            scene.draw(c,1280,720);
            glFinish();
            auto begin=SDL_GetPerformanceCounter();
            constexpr int frames=120;
            for(int frame=0;frame<frames;frame++) {
                walker.move(1.f/60,180,0,frame==40);
                c.eye=walker.eye();
                c.yaw=.24f*sin(frame*.052f);
                scene.draw(c,1280,720);
                SDL_GL_SwapWindow(display.window);
            }
            glFinish();
            double seconds=double(SDL_GetPerformanceCounter()-begin)/SDL_GetPerformanceFrequency();
            cout<<frames<<" walking frames in "<<seconds<<" s, "<<frames/seconds
                <<" fps (hidden 1280x720), end "<<c.eye[0]<<","<<c.eye[1]<<","<<c.eye[2]<<endl;
            if(!walker.grounded() || c.eye[0]<1190 || c.eye[2]<180 || c.eye[2]>200)
                throw runtime_error("Walking route failed");
            return 0;
        }
        fs::create_directories(argv[2]);
        t7::Bytes last;
        for(int i=0;i<6;i++) {
            c=spawn(i==4?3:0);
            if(i<4)c.yaw=i*1.5707963f;
            if(i==5){c.eye[2]+=1150;c.pitch=-.65f;c.yaw=1.5707963f;}
            unsigned tris=scene.draw(c,1280,720);
            auto pixels=readback(1280,720);
            size_t visible=0,change=0;
            for(size_t p=0;p<pixels.size();p+=4) {
                visible+=abs(int(pixels[p])-int(pixels[4*1280*(p/(4*1280))]))>5;
                change+=last.empty() || abs(int(last[p])-pixels[p])>4;
            }
            cout<<"view "<<i<<" submits "<<tris<<" triangles, "<<visible<<" contrast, "<<change<<" changed pixels"<<endl;
            if(!tris || visible<20000 || change<20000) throw runtime_error("Static or empty view");
            save((fs::path(argv[2])/("view"+to_string(i)+".png")).string(),pixels,1280,720);
            last=move(pixels);
        }
        return 0;
    }
    t7::loadWallBuy(world,File(zone/"core_common.ff").fd,catalog,info.images);
    t7::Retail assets(world,File(zone/"zm_common.ff").fd,File(zone/"en_core_ui.ff").fd);
    Match match(walker,world,assets);
    t7::Actors actors(world,catalog,assets);
    Hud hud(assets,actors);
    auto banks=fs::exists(zone/"zm_common.all.sabl")?zone:zone/"snd/all";
    File bank(banks/"zm_common.all.sabl"),levelBank(banks/"zm_zod.all.sabl");
    if(soloTestMode) {
        soloTest(display,scene,match,actors,hud,bank.fd,levelBank.fd);
        match.game.reset();match.screen=Screen::ready;
    }
    Sound sound(!soloTestMode,bank.fd,levelBank.fd);
    bool textured=true,fly=false,jump=false;
    auto& game=match.game;
    auto mouse=[&] {
        if(!soloTestMode)SDL_SetRelativeMouseMode(match.explore || match.screen==Screen::playing?SDL_TRUE:SDL_FALSE);
        SDL_SetWindowTitle(display.window,match.explore?
            (fly?"BO3Z | Fly | F to walk | Tab for solo":"BO3Z | Walk | F to fly | Tab for solo"):
            "BO3Z | Shadows of Evil | Solo");
    };
    uint32_t before=SDL_GetTicks();
    for(unsigned frame=0;;++frame) {
        SDL_Event e;
        t7::Input input;
        if(soloTestMode) {
            if(frame==7) {
                if(match.screen!=Screen::playing || game.mag!=7 || game.reload<=0 ||
                   game.camera.yaw>=0 || walker.grounded())throw runtime_error("SDL controls failed");
                cout<<"PASS SDL start, look, fire, jump, reload, pause and resume"<<endl;
                return 0;
            }
            SDL_Event scripted{};
            if(frame==0 || frame==2) {
                scripted.type=SDL_MOUSEBUTTONDOWN;scripted.button.button=SDL_BUTTON_LEFT;
            } else if(frame==1) {
                scripted.type=SDL_MOUSEMOTION;scripted.motion.xrel=12;
            } else {
                constexpr SDL_Keycode actions[]{SDLK_SPACE,SDLK_r,SDLK_ESCAPE,SDLK_RETURN};
                scripted.type=SDL_KEYDOWN;scripted.key.keysym.sym=actions[frame-3];
            }
            if(SDL_PushEvent(&scripted)!=1)throw runtime_error("Could not queue test input");
        }
        while(SDL_PollEvent(&e)) {
            if(e.type==SDL_QUIT) return 0;
            if(e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST) {
                if(match.explore) {match.explore=false;match.screen=Screen::ready;}
                match.pause();mouse();continue;
            }
            if(e.type==SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym==SDLK_TAB &&
               match.screen!=Screen::playing) {
                match.explore=!match.explore;
                match.screen=Screen::ready;
                game.reset();c=game.camera;fly=jump=false;mouse();continue;
            }
            if(!match.explore) {
                bool key=e.type==SDL_KEYDOWN && !e.key.repeat;
                bool left=e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT;
                if(key && e.key.keysym.sym==SDLK_ESCAPE) {
                    if(match.screen!=Screen::playing)return 0;
                    match.pause();mouse();continue;
                }
                if(match.screen!=Screen::playing) {
                    if(key && match.screen!=Screen::paused &&
                       (e.key.keysym.sym==SDLK_LEFT || e.key.keysym.sym==SDLK_RIGHT))
                        game.selectDistrict((game.district+(e.key.keysym.sym==SDLK_LEFT?5:1))%6);
                    if((left && match.screen!=Screen::dead) || (key && e.key.keysym.sym==SDLK_RETURN)) {
                        match.start();mouse();
                    }
                    continue;
                }
                if(e.type==SDL_MOUSEMOTION) {
                    float sensitivity=.00225f/game.camera.zoom;
                    game.camera.yaw-=sensitivity*e.motion.xrel;
                    game.camera.pitch=clamp(game.camera.pitch-sensitivity*e.motion.yrel,-1.52f,1.52f);
                }
                input.fire|=left;
                input.swapGun|=e.type==SDL_MOUSEWHEEL;
                if(key) switch(e.key.keysym.sym) {
                    case SDLK_SPACE:input.jump=true;break;
                    case SDLK_v:input.melee=true;break;
                    case SDLK_b:input.supply=true;break;
                    case SDLK_e:input.interact=true;break;
                    case SDLK_q:input.swapGun=true;break;
                    case SDLK_r:input.reload=true;break;
                }
                continue;
            }
            if(e.type==SDL_KEYDOWN) {
                auto key=e.key.keysym.sym;
                if(key==SDLK_ESCAPE) return 0;
                if(key>=SDLK_1 && key<=SDLK_4) c=spawn(key-SDLK_1);
                if(key==SDLK_t && !e.key.repeat) textured=!textured;
                if(key==SDLK_SPACE && !e.key.repeat && !fly) jump=true;
                if(key==SDLK_f && !e.key.repeat) {
                    fly=!fly;
                    if(!fly) c.eye=walker.eye();
                    mouse();
                }
            }
            if(e.type==SDL_MOUSEMOTION) {
                c.yaw-=.0025f*e.motion.xrel;
                c.pitch=clamp(c.pitch-.0025f*e.motion.yrel,-1.55f,1.55f);
            }
        }
        uint32_t now=SDL_GetTicks();
        auto k=SDL_GetKeyboardState(nullptr);
        float dt=soloTestMode?1.f/60:min(.25f,.001f*(now-before));
        float speed=k[SDL_SCANCODE_LSHIFT]?(fly?620:275):165;
        before=now;
        float f=k[SDL_SCANCODE_W]-k[SDL_SCANCODE_S],d=k[SDL_SCANCODE_D]-k[SDL_SCANCODE_A];
        if(!match.explore) {
            input.forward=f;input.right=d;input.sprint=k[SDL_SCANCODE_LSHIFT];
            input.aim=(SDL_GetMouseState(nullptr,nullptr)&SDL_BUTTON_RMASK)!=0;
            auto prev=match.screen;
            match.update(dt,input);
            if(prev!=match.screen)mouse();
            if(match.screen==Screen::playing || match.screen==Screen::dead)sound.play(game);
            else sound.ambience(0);
            int w,h;SDL_GL_GetDrawableSize(display.window,&w,&h);
            if(w && h){
                actors.draw(scene,game,w,h,textured);
                hud.draw(game,match.screen,w,h);
                SDL_GL_SwapWindow(display.window);
            }
            if(!w || !h || match.screen!=Screen::playing)SDL_Delay(30);
            continue;
        }
        float scale=speed/max(1.f,hypot(f,d));
        float vx=scale*(cos(c.yaw)*f+sin(c.yaw)*d),vy=scale*(sin(c.yaw)*f-cos(c.yaw)*d);
        if(fly) {
            c.eye[0]+=dt*vx;c.eye[1]+=dt*vy;
            c.eye[2]+=dt*speed*(k[SDL_SCANCODE_E]-k[SDL_SCANCODE_Q]);
        } else {
            walker.move(dt,vx,vy,jump);
            c.eye=walker.eye();
        }
        jump=false;
        int w,h;
        SDL_GL_GetDrawableSize(display.window,&w,&h);
        if(w && h){scene.draw(c,w,h,textured);SDL_GL_SwapWindow(display.window);}
        else SDL_Delay(50);
    }
} catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
