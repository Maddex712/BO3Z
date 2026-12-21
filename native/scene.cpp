#include "scene.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace t7 {
namespace {
using namespace std;
const char* vs=R"(#version 300 es
layout(location=0) in vec3 pos;
layout(location=1) in vec2 uv;
uniform vec3 eye,forwardAxis,rightAxis,upAxis;
uniform vec2 zoom;
uniform mat3 basis;
uniform vec3 origin;
out highp vec2 st;
out highp vec3 world;
void main(){
    world=basis*pos+origin;
    vec3 v=world-eye;
    float d=dot(v,forwardAxis);
    gl_Position=vec4(dot(v,rightAxis)*zoom.x,dot(v,upAxis)*zoom.y,
                     d*1.00024417-8.00097668,d);
    st=uv;
})";
const char* fs=R"(#version 300 es
precision highp float;
in vec2 st;
in vec3 world;
uniform vec3 eye;
uniform sampler2D baseMap;
uniform int mode;
uniform vec3 lamps[12];
uniform int lampCount;
uniform bool emissive;
out vec4 pixel;
void main(){
    vec3 view=eye-world;
    vec3 n=normalize(cross(dFdx(world),dFdy(world)));
    vec4 albedo=mode==0?vec4(.36,.34,.31,1.):texture(baseMap,st);
    if(mode==2 && albedo.a<.38)discard;
    float dist=length(view);
    vec3 light=vec3(.34,.42,.57)*(.90+.48*n.z);
    light+=vec3(.47,.59,.8)*max(dot(n,normalize(vec3(-.44,.52,.72))),0.);
    light+=vec3(.24,.25,.34)*max(0.,dot(n,normalize(view)))/(1.+dist*dist/90000.);
    for(int i=0;i<lampCount;i++){
        vec3 dir=lamps[i]-world;
        float r2=dot(dir,dir);
        float attenuation=pow(clamp(1.-r2/115600.,0.,1.),2.)/(1.+r2/5400.);
        light+=vec3(3.7,1.92,.65)*attenuation*max(0.,dot(n,normalize(dir)));
    }
    vec3 c=albedo.rgb*light;
    if(emissive)c=vec3(1.,.85,.55);
    float haze=1.-exp(-.00040*dist);
    pixel=vec4(mix(c,vec3(.17,.235,.34),haze),1.);
})";

// Sample the actual depth buffer to darken corners and contact points.
const char* screenVS=R"(#version 300 es
out highp vec2 uv;
void main(){
    uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    gl_Position=vec4(uv*2.-1.,0.,1.);
})";
const char* screenFS=R"(#version 300 es
precision highp float;
in vec2 uv;
out vec4 pixel;
uniform highp sampler2D depthMap;
uniform sampler2D sceneMap;
uniform vec2 zoom;
vec3 point(vec2 coord){
    float depth=texture(depthMap,coord).r;
    float z=4.00048834/(1.000122085-depth);
    return vec3((coord*2.-1.)/zoom,1.)*z;
}
void main(){
    vec3 p=point(uv);
    vec3 n=normalize(cross(dFdy(p),dFdx(p)));
    if(n.z>0.)n=-n;
    vec3 c=texture(sceneMap,uv).rgb;
    if(p.z<2400.){
        vec2 stepDir=vec2(1.,0.);
        float occ=0.;
        float radius=min(19.,.13*p.z);
        for(int i=0;i<20;i++){
            float t=(float(i)+.5)/20.;
            vec2 at=uv+stepDir*zoom*(t*t*.49*radius/p.z);
            vec3 diff=point(at)-p;
            float d=length(diff);
            float cone=dot(n,diff)/max(.04,d);
            occ+=max(cone-.07,0.)*max(0.,1.-d/radius);
            stepDir=mat2(-.73737,.67549,-.67549,-.73737)*stepDir;
        }
        c*=1.-clamp(occ*.19,0.,.66)*(1.-smoothstep(1250.,2400.,p.z));
    } else if(p.z>30000.) {
        c=mix(vec3(.25,.29,.38),vec3(.08,.13,.23),uv.y);
    }
    pixel=vec4(c,1.);
})";
GLuint program(const char* vertex=vs,const char* fragment=fs) {
    GLuint id=glCreateProgram();
    auto add=[&](GLenum type,const char* src) {
        GLuint s=glCreateShader(type);
        glShaderSource(s,1,&src,nullptr);
        glCompileShader(s);
        GLint ok=0;
        glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
        if(!ok) {
            char log[1024]{};
            glGetShaderInfoLog(s,sizeof(log),nullptr,log);
            glDeleteShader(s);
            glDeleteProgram(id);
            throw runtime_error(log);
        }
        glAttachShader(id,s);
        glDeleteShader(s);
    };
    add(GL_VERTEX_SHADER,vertex);
    add(GL_FRAGMENT_SHADER,fragment);
    glLinkProgram(id);
    GLint linked=0;
    glGetProgramiv(id,GL_LINK_STATUS,&linked);
    if(!linked) {glDeleteProgram(id);throw runtime_error("World shaders failed to link");}
    return id;
}
float dot(Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
struct Draw {
    Vec center,extent;
    unsigned first,count;
    GLuint texture;
    bool overlay;
    unsigned transform;
    bool lamp;
};
}

struct Scene::Impl {
    GLuint shader=0,vao=0,buffers[2]{};
    map<int,GLuint> images;
    vector<Draw> draws;
    vector<Transform> transforms;
    vector<Vec> lights;
    GLuint post=0,target=0,color=0,depth=0;
    int w=0,h=0;
    void resize(int width,int height) {
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        if(width==w && height==h) return;
        w=width;h=height;
        for(auto tex:{color,depth}) {
            bool z=tex==depth;
            glBindTexture(GL_TEXTURE_2D,tex);
            glTexImage2D(GL_TEXTURE_2D,0,z?GL_DEPTH_COMPONENT24:GL_RGBA8,w,h,0,
                         z?GL_DEPTH_COMPONENT:GL_RGBA,z?GL_UNSIGNED_INT:GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER,z?GL_DEPTH_ATTACHMENT:GL_COLOR_ATTACHMENT0,
                                   GL_TEXTURE_2D,tex,0);
        }
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw runtime_error("Scene framebuffer incomplete");
    }
    ~Impl() {
        for(auto& [index,id]:images) glDeleteTextures(1,&id);
        glDeleteBuffers(2,buffers);
        glDeleteVertexArrays(1,&vao);
        glDeleteProgram(shader);
        glDeleteProgram(post);
        glDeleteTextures(1,&color);
        glDeleteTextures(1,&depth);
        glDeleteFramebuffers(1,&target);
    }
};

Scene::Scene(const World& w,const Catalog& catalog):impl(make_unique<Impl>()) {
    auto& r=*impl;
    r.shader=program();
    r.post=program(screenVS,screenFS);
    glGenFramebuffers(1,&r.target);
    glGenTextures(1,&r.color);
    glGenTextures(1,&r.depth);
    r.transforms=w.transforms;
    glGenVertexArrays(1,&r.vao);
    glBindVertexArray(r.vao);
    glGenBuffers(2,r.buffers);
    glBindBuffer(GL_ARRAY_BUFFER,r.buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,w.vertices.size()*sizeof(WorldVertex),w.vertices.data(),GL_STATIC_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),nullptr);
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<void*>(offsetof(WorldVertex,u)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,r.buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,w.indices.size()*sizeof(uint32_t),w.indices.data(),GL_STATIC_DRAW);
    glActiveTexture(GL_TEXTURE0);
    for(auto& s:w.surfaces) {
        auto& m=w.materials.at(s.material);
        if(m.hidden || (m.overlay && m.image<0)) continue;
        GLuint tex=0;
        if(m.image>=0) {
            auto [it,fresh]=r.images.emplace(m.image,0);
            if(fresh) {
                auto t=catalog.image(m.image);
                glGenTextures(1,&it->second);
                glBindTexture(GL_TEXTURE_2D,it->second);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,t.width,t.height,0,GL_RGBA,GL_UNSIGNED_BYTE,t.rgba.data());
                glGenerateMipmap(GL_TEXTURE_2D);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            }
            tex=it->second;
        }
        bool bulb=m.name.find("light_bulb")!=string::npos;
        Draw d{{},{},s.first,s.count,tex,m.overlay,s.transform,bulb};
        for(unsigned i=0;i<3;i++) {
            d.center[i]=.5f*(s.lo[i]+s.hi[i]);
            d.extent[i]=.5f*(s.hi[i]-s.lo[i]);
        }
        r.draws.push_back(d);
        if(bulb || m.name.find("light_fixture_led")!=string::npos ||
            m.name.find("light_sconce")!=string::npos || m.name.find("light_hanging_vintage")!=string::npos)
            r.lights.push_back(d.center);
    }
    glBindVertexArray(0);
    if(glGetError()) throw runtime_error("World upload failed");
    stable_sort(r.draws.begin(),r.draws.end(),[](const Draw& a,const Draw& b) {
        return tie(a.overlay,a.texture)<tie(b.overlay,b.texture);
    });
}
Scene::~Scene()=default;
size_t Scene::textures() const {return impl->images.size();}

unsigned Scene::draw(const Camera& c,int width,int height,bool textured) {
    auto& r=*impl;
    r.resize(width,height);
    glViewport(0,0,width,height);
    glClearColor(.24f,.31f,.42f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glUseProgram(r.shader);
    glBindVertexArray(r.vao);
    glActiveTexture(GL_TEXTURE0);
    auto loc=[&](const char* s){return glGetUniformLocation(r.shader,s);};
    auto distance=[&](Vec a){
        for(int i=0;i<3;i++) a[i]-=c.eye[i];
        return dot(a,a);
    };
    sort(r.lights.begin(),r.lights.end(),[&](Vec a,Vec b){return distance(a)<distance(b);});
    int n=min<size_t>(12,r.lights.size());
    glUniform1i(loc("lampCount"),n);
    if(n) glUniform3fv(loc("lamps[0]"),n,r.lights[0].data());
    GLint emissive=loc("emissive");
    int previousLamp=-1;
    const float cx=cos(c.yaw),sx=sin(c.yaw),cy=cos(c.pitch),sy=sin(c.pitch);
    Vec f{cx*cy,sx*cy,sy},right{sx,-cx,0},up{-cx*sy,-sx*sy,cy};
    glUniform3fv(loc("eye"),1,c.eye.data());
    glUniform3fv(loc("forwardAxis"),1,f.data());
    glUniform3fv(loc("rightAxis"),1,right.data());
    glUniform3fv(loc("upAxis"),1,up.data());
    float zy=1.67f,zx=zy*float(height)/width;
    glUniform2f(loc("zoom"),zx,zy);
    GLint mode=loc("mode");
    GLint origin=loc("origin"),basis=loc("basis");
    unsigned transform=~0u;
    Vec planes[5]{f,f,f,f,f};
    for(int i=0;i<3;i++){
        planes[1][i]+=right[i]*zx;
        planes[2][i]-=right[i]*zx;
        planes[3][i]+=up[i]*zy;
        planes[4][i]-=up[i]*zy;
    }
    GLuint bound=~0u;
    int last=-1;
    unsigned tris=0;
    for(auto& d:r.draws) {
        if(!textured && d.overlay) continue;
        Vec v;
        for(int i=0;i<3;i++) v[i]=d.center[i]-c.eye[i];
        bool visible=true;
        for(auto& p:planes) {
            if(dot(v,p)+dot(d.extent,{abs(p[0]),abs(p[1]),abs(p[2])})<0) {visible=false;break;}
        }
        if(!visible) continue;
        if(previousLamp!=int(d.lamp)) {
            glUniform1i(emissive,d.lamp);
            previousLamp=d.lamp;
        }
        if(transform!=d.transform) {
            transform=d.transform;
            const auto& t=r.transforms.at(transform);
            Vec axes[]={t.x,t.y,t.z};
            glUniformMatrix3fv(basis,1,GL_FALSE,axes[0].data());
            glUniform3fv(origin,1,t.origin.data());
        }
        int current=textured && d.texture?(d.overlay?2:1):0;
        if(last!=current) {
            glUniform1i(mode,current);
            if(current==2) {glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-1);}
            last=current;
        }
        if(current && bound!=d.texture) {glBindTexture(GL_TEXTURE_2D,d.texture);bound=d.texture;}
        glDrawElements(GL_TRIANGLES,d.count,GL_UNSIGNED_INT,
                       reinterpret_cast<void*>(size_t(d.first)*sizeof(uint32_t)));
        tris+=d.count/3;
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glUseProgram(r.post);
    glUniform2f(glGetUniformLocation(r.post,"zoom"),zx,zy);
    glUniform1i(glGetUniformLocation(r.post,"depthMap"),1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,r.depth);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,r.color);
    glDrawArrays(GL_TRIANGLES,0,3);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,0);
    glUseProgram(0);
    if(glGetError()) throw runtime_error("World draw failed");
    return tris;
}
}
