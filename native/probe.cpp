#include "zone.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <stdexcept>
#include <cstdlib>
#include <algorithm>
#include <cstring>

// Developer tool only. Request byte ranges on stdout and receive them on
// stdin over one adb shell -T session. No device network listener is needed.
struct PipeSource final : t7::Source {
    mutable uint64_t start=0;
    mutable t7::Bytes cache;
    explicit PipeSource(uint64_t length) { size=length; }
    void readAt(uint64_t pos,void* dst,size_t n) const override {
        auto* out=static_cast<uint8_t*>(dst);
        while(n) {
            if(pos<start || pos-start>=cache.size()) {
                start=pos;
                cache.resize(std::min<uint64_t>(size-pos,256*1024));
                printf("READ %llu %zu\n",static_cast<unsigned long long>(pos),cache.size());
                fflush(stdout);
                for (auto& b:cache) {
                    int ch=getc_unlocked(stdin);
                    if (ch==0x1b) {
                        ch=getc_unlocked(stdin);
                        if (ch!=';' && ch!=':' && ch!='-')
                            throw std::runtime_error("Invalid ADB escape");
                        ch-=0x20;
                    }
                    if (ch==EOF) throw std::runtime_error("Short ADB transfer");
                    b=static_cast<uint8_t>(ch);
                }
            }
            auto take=std::min<size_t>(n,cache.size()-(pos-start));
            memcpy(out,cache.data()+(pos-start),take);
            n-=take; pos+=take; out+=take;
        }
    }
};

static void render(const t7::Texture& t) {
    auto d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d,nullptr,nullptr)) throw std::runtime_error("EGL unavailable");
    EGLConfig config;
    EGLint count=0;
    EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                    EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    if (!eglChooseConfig(d,attrs,&config,1,&count) || !count) throw std::runtime_error("No ES3 config");
    EGLint ctx[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    EGLint pb[]={EGL_WIDTH,int(t.width),EGL_HEIGHT,int(t.height),EGL_NONE};
    auto context=eglCreateContext(d,config,EGL_NO_CONTEXT,ctx);
    auto surface=eglCreatePbufferSurface(d,config,pb);
    if (!eglMakeCurrent(d,surface,surface,context)) throw std::runtime_error("EGL surface failed");
    t7::draw(t,t.width,t.height);
    t7::Bytes pixels(t.rgba.size());
    glReadPixels(0,0,t.width,t.height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GPU readback failed");
    size_t stride=4*t.width;
    for (size_t y=0;y<t.height;y++) for (size_t x=0;x<stride;x++)
        if (pixels[y*stride+x]!=t.rgba[(t.height-1-y)*stride+x])
            throw std::runtime_error("GPU readback differs from decoded texture");
    printf("%s | %zu pixels matched | first %02x%02x%02x%02x | last %02x%02x%02x%02x\n",
           glGetString(GL_RENDERER),pixels.size()/4,t.rgba[0],t.rgba[1],t.rgba[2],t.rgba[3],
           pixels[stride-4],pixels[stride-3],pixels[stride-2],pixels[stride-1]);
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(d,surface);
    eglDestroyContext(d,context);
    eglTerminate(d);
}
int main(int argc,char** argv) {
    if (argc<2 || argc>3) { puts("usage: t7probe file.ff|file.xpak [image-index]"); return 2; }
    bool pipe=!strncmp(argv[1],"pipe:",5);
    int fd=pipe ? -1 : open(argv[1],O_RDONLY|O_CLOEXEC);
    if (!pipe && fd<0) { perror("open"); return 2; }
    try {
        unsigned index=argc==3 ? std::stoul(argv[2]) : 0;
        auto result=pipe ? t7::load(PipeSource(std::stoull(argv[1]+5)),index) : t7::load(fd,index);
        puts(result.summary.c_str());
        if (!result.texture.rgba.empty()) render(result.texture);
        if(fd>=0) close(fd);
        return 0;
    } catch (const std::exception& ex) {
        if(fd>=0) close(fd);
        fprintf(stderr,"error: %s\n",ex.what());
        return 1;
    }
}
