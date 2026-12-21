#include "scene.h"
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
        window=SDL_CreateWindow("BO3Z | zm_zod | Fly camera",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
            1280,720,SDL_WINDOW_OPENGL|(batch?SDL_WINDOW_HIDDEN:SDL_WINDOW_RESIZABLE));
        if(!window || !(context=SDL_GL_CreateContext(window))) throw runtime_error(SDL_GetError());
        if(!batch) SDL_SetRelativeMouseMode(SDL_TRUE);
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
    cout<<world.placed<<"/"<<world.nearby<<" nearby props, "<<world.vertices.size()<<" vertices"<<endl;
    Display display(batch);
    t7::Scene scene(world,catalog);
    cout<<scene.textures()<<" textures uploaded"<<endl;
    auto spawn=[&](int i) {
        t7::Camera c{world.spawns.at(i),0,0};
        c.eye[2]+=60;
        return c;
    };
    t7::Camera c=spawn(0);
    if(batch) {
        if(string_view(argv[2])=="--smoke") {
            scene.draw(c,960,540);
            auto first=readback(960,540);
            SDL_GL_SwapWindow(display.window);
            scene.draw(c,960,540,false);
            if(first==readback(960,540)) throw runtime_error("Texture toggle had no effect");
            SDL_GL_SwapWindow(display.window);
            c.eye[0]+=72;
            scene.draw(c,960,540);
            if(first==readback(960,540)) throw runtime_error("Moving the camera had no effect");
            scene.draw(spawn(0),960,540);
            if(first!=readback(960,540)) throw runtime_error("Spawn reset changed the frame");
            cout<<"PASS texture toggle, movement and spawn reset"<<endl;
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
    bool textured=true;
    uint32_t before=SDL_GetTicks();
    for(;;) {
        SDL_Event e;
        while(SDL_PollEvent(&e)) {
            if(e.type==SDL_QUIT) return 0;
            if(e.type==SDL_KEYDOWN) {
                auto key=e.key.keysym.sym;
                if(key==SDLK_ESCAPE) return 0;
                if(key>=SDLK_1 && key<=SDLK_4) c=spawn(key-SDLK_1);
                if(key==SDLK_t) textured=!textured;
            }
            if(e.type==SDL_MOUSEMOTION) {
                c.yaw-=.0025f*e.motion.xrel;
                c.pitch=clamp(c.pitch-.0025f*e.motion.yrel,-1.55f,1.55f);
            }
        }
        uint32_t now=SDL_GetTicks();
        auto k=SDL_GetKeyboardState(nullptr);
        float step=min(.1f,.001f*(now-before))*(k[SDL_SCANCODE_LSHIFT]?620:165);
        before=now;
        float f=step*(k[SDL_SCANCODE_W]-k[SDL_SCANCODE_S]);
        float d=step*(k[SDL_SCANCODE_D]-k[SDL_SCANCODE_A]);
        c.eye[0]+=cos(c.yaw)*f+sin(c.yaw)*d;
        c.eye[1]+=sin(c.yaw)*f-cos(c.yaw)*d;
        c.eye[2]+=step*(k[SDL_SCANCODE_E]-k[SDL_SCANCODE_Q]);
        int w,h;
        SDL_GL_GetDrawableSize(display.window,&w,&h);
        if(w && h){scene.draw(c,w,h,textured);SDL_GL_SwapWindow(display.window);}
        else SDL_Delay(50);
    }
} catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
