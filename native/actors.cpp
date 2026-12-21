#include "actors.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace t7 {
namespace {
using namespace std;
const char* vertex=R"(#version 300 es
layout(location=0) in vec3 position;
layout(location=1) in vec2 tex;
layout(location=2) in vec4 weights;
layout(location=3) in uvec4 bones;
uniform vec3 eye,origin;
uniform mat3 axes;
uniform vec2 zoom;
uniform int kind;
uniform float yaw,stride,reach,fall,flinch,clockTime,aim,kick,load,knife,sway;
out vec2 uv;
out vec3 pos;
mat2 rot(float a){float s=sin(a),c=cos(a);return mat2(c,s,-s,c);}
vec3 pose(vec3 v,int j){
    // Map the bind-pose influences to the principal limb chains. Other joints
    // follow the torso. These cycles are procedural, independent of XAnim.
    bool leg=(j==4||j==5||j==7||(j>=13&&j<=16)||j==18||j==19||j==23||j==24);
    if(leg) {
        float s=(j==4||j==13||j==15||j==18||j==23)?1.:-1.;
        float swing=s*sin(stride);
        float bend=max(0.,s*cos(stride));
        if(j==15||j==16||j==18||j==19||j==23||j==24)
            v.xz=rot(-.43*bend)*(v.xz-vec2(.5,20.))+vec2(.5,20.);
        v.xz=rot(.28*swing+.21*bend)*(v.xz-vec2(0.,38.))+vec2(0.,38.);
        v.z-=1.25*swing*swing;
        return v;
    }
    if(j>=35){
        float side=sign(v.y);
        float wave=side*sin(stride+.5);
        float lift=.58+.19*side+.27*wave+reach*.72;
        v.xz=rot(lift)*(v.xz-vec2(0,55))+vec2(0,55);
        vec2 shoulder=vec2(0.,side*7.);
        v.xy=rot(-side*(.23+.16*reach))*(v.xy-shoulder)+shoulder;
    }
    float torso=smoothstep(37.,52.,v.z);
    v.xz=rot(-torso*(.24+.043*sin(stride*2.)+.23*reach-.31*flinch))*
          (v.xz-vec2(0,39))+vec2(0,39);
    v.y+=torso*1.8*cos(stride);
    v.z+=torso*(.5*sin(clockTime*3.)-.75*cos(stride*2.));
    return v;
}
void main(){
    uv=tex;
    vec3 v=position;
    if(kind==5 || kind==6 || kind==7) {
        const vec2 corners[4]=vec2[4](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));
        uv=corners[gl_VertexID];
        if(kind==6 || kind==7) {
            pos=origin+(kind==6?vec3(uv*vec2(19.,15.),1.2):vec3(-uv.x*30.,.5,uv.y*30.));
            vec3 q=axes*(pos-eye);
            gl_Position=vec4(q.xy*zoom,q.z*1.00024417-8.00097668,q.z);
            return;
        }
        v=vec3(9.5,0.,3.16);
    }
    if(kind>=2){
        // First-person view uses its own depth range and field of view.
        float lift=sin(load*3.14159);
        if(kind==4) {
            bool left=v.y>0.;
            v.x-=16.12;
            v.y+=left?-6.92:6.91;
            v.z=(v.z+14.)*.87-1.55;
            float arm=clamp((-v.x-1.)/7.,0.,1.);
            v.z-=arm*4.;
            v.y+=(left?1.:-1.)*arm*3.;
            if(left) {
                v+=vec3(2.2,1.,3.1);
                v.y+=smoothstep(.04,.24,abs(load-.54))*32.;
            } else {
                float bend=smoothstep(.5,2.,v.y)*smoothstep(.25,1.8,v.x);
                v.x-=bend*1.65;
                v.y-=bend*.81;
            }
        }
        v.xz=rot(kick*.20+.55*lift-knife*.8)*v.xz;
        v.yz=rot(-.8*lift-.14*(1.-aim)-knife*1.3)*v.yz;
        v.xy=rot(.205*(1.-aim)+lift*.4+knife*.62)*v.xy;
        v+=vec3(11.7-kick*1.25+knife*3.,-4.9*(1.-aim)+sway+.9*lift+knife*3.,
                -6.55+aim*2.43+kick*.42-lift*.65-knife*5.+.06*sin(clockTime*2.7));
        if(kind==5)v.yz+=uv*2.6;
        pos=v;
        gl_Position=vec4(-v.y*zoom.x,v.z*zoom.y,v.x*1.005-.501,v.x);
    } else {
        if(kind==0) {
            v=vec3(0.);
            for(int k=0;k<4;++k) if(weights[k]>0.)
                v+=weights[k]*pose(position,int(bones[k]));
        } else v=pose(position,22);
        v.xz=rot(fall*1.53)*v.xz;
        v.z+=6.*fall-24.*smoothstep(.72,1.,fall);
        v.xy=rot(yaw)*v.xy;
        pos=v+origin;
        vec3 q=axes*(pos-eye);
        gl_Position=vec4(q.xy*zoom,q.z*1.00024417-8.00097668,q.z);
    }
})";
const char* fragment=R"(#version 300 es
precision highp float;
precision highp int;
uniform sampler2D colorMap;
uniform sampler2D metalMap;
uniform int kind;
uniform bool eyes;
uniform float flinch,kick;
uniform vec3 eye;
in vec2 uv;
in vec3 pos;
out vec4 color;
void main(){
    if(kind==7) {
        vec4 ink=texture(colorMap,vec2(.5)+uv*vec2(.5,-.5));
        color=vec4(ink.rgb*1.35,ink.a);
        return;
    }
    if(kind==5) {
        float a=atan(uv.y,uv.x);
        float r=length(uv)*(.9+.2*cos(7.*a)+.18*sin(11.*a));
        color=vec4(1.,.88-.67*r,.52-.5*r,(1.-smoothstep(.03,.76,r))*smoothstep(.59,.98,kick));
        return;
    }
    if(kind==6) {
        color=vec4(.012,.008,.018,.62*(1.-smoothstep(.2,1.,length(uv))));
        return;
    }
    vec4 albedo=texture(colorMap,uv);
    vec3 n=normalize(cross(dFdx(pos),dFdy(pos)));
    vec3 view=normalize(kind>=2?-pos:eye-pos);
    if(dot(n,view)<0.) n=-n;
    if(eyes){color=vec4(1.,.52,.045,1.);return;}
    if(albedo.a<.36) discard;
    vec3 sun=normalize(vec3(-.35,-.48,1.));
    float diffuse=max(0.,dot(n,sun));
    float spec=pow(max(0.,dot(n,normalize(sun+view))),16.);
    float rim=pow(1.-max(0.,dot(n,view)),3.);
    vec3 rgb=albedo.rgb*(vec3(.59,.66,.78)+vec3(.72,.61,.44)*diffuse);
    if(kind>=2){
        if(kind==2) {
            vec3 metal=texture(metalMap,uv).rgb;
            float edge=pow(1.-abs(n.z),4.);
            rgb+=metal*(.16+.19*diffuse+.16*rim+.075*edge)*vec3(.91,.99,1.18);
        }
        rgb+=vec3(.27,.31,.36)*spec+vec3(.06,.07,.09)*rim;
        rgb+=vec3(.77,.39,.09)*kick*kick*max(0.,n.x+.32);
    } else {
        rgb+=vec3(.13,.16,.21)*rim+.06*spec;
        rgb+=vec3(.36,.039,.018)*flinch;
        rgb=mix(rgb,vec3(.22,.27,.36),min(length(eye-pos)*.00047,.55));
    }
    color=vec4(rgb,1.);
})";
struct Buffer {
    GLuint vao{},buffers[3]{};
    const Model* m=nullptr;
    void init(const Model& model) {
        m=&model;
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(3,buffers);
        glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
        glBufferData(GL_ARRAY_BUFFER,m->vertices.size()*sizeof(WorldVertex),m->vertices.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),(void*)offsetof(WorldVertex,u));
        glBindBuffer(GL_ARRAY_BUFFER,buffers[1]);
        glBufferData(GL_ARRAY_BUFFER,m->skin.size()*sizeof(Skin),m->skin.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(Skin),nullptr);
        glEnableVertexAttribArray(3);
        glVertexAttribIPointer(3,4,GL_UNSIGNED_SHORT,sizeof(Skin),(void*)offsetof(Skin,joints));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[2]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,m->indices.size()*4,m->indices.data(),GL_STATIC_DRAW);
        glBindVertexArray(0);
    }
    ~Buffer(){glDeleteVertexArrays(1,&vao);glDeleteBuffers(3,buffers);}
};
}
struct Actors::Impl {
    GLuint shader=sceneProgram(vertex,fragment);
    Buffer bodies[2],heads[2],gun,hands,burst;
    int metal=-1,chalk=-1;
    map<int,GLuint> maps;
    GLint loc(const char* name) {return glGetUniformLocation(shader,name);}
    void value(const char* name,float x){glUniform1f(loc(name),x);}
    void prepare(Buffer& buffer,const Model& m,const Catalog& catalog,int extra=-1) {
        buffer.init(m);
        auto ids=m.images;
        if(extra>=0) ids.push_back(extra);
        for(int id:ids) {
            if(id<0 || maps.contains(id)) continue;
            auto image=catalog.image(id);
            GLuint& tex=maps[id];
            glGenTextures(1,&tex);
            glBindTexture(GL_TEXTURE_2D,tex);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        }
    }
    void draw(Buffer& b,int kind) {
        glBindVertexArray(b.vao);
        unsigned first=0;
        for(size_t i=0;i<b.m->counts.size();++i) {
            // The speed loader is separate and requires the original reload track.
            if(kind==2 && i) break;
            int image=b.m->images[i];
            glUniform1i(loc("kind"),kind);
            glUniform1i(loc("eyes"),image<0);
            if(image>=0) glBindTexture(GL_TEXTURE_2D,maps.at(image));
            glDrawElements(GL_TRIANGLES,b.m->counts[i],GL_UNSIGNED_INT,(void*)(size_t(first)*4));
            first+=b.m->counts[i];
        }
    }
    void sprite(int kind) {
        glBindVertexArray(0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,kind==5?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1i(loc("kind"),kind);
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);
    }
    ~Impl(){for(auto& [id,t]:maps)glDeleteTextures(1,&t);glDeleteProgram(shader);}
};
Actors::Actors(const World& world,const Catalog& catalog):impl(make_unique<Impl>()) {
    glActiveTexture(GL_TEXTURE0);
    for(int i=0;i<2;++i) {
        impl->prepare(impl->bodies[i],world.bodies[i],catalog);
        impl->prepare(impl->heads[i],world.heads[i],catalog);
    }
    impl->prepare(impl->hands,world.hands,catalog);
    impl->metal=world.metal;
    impl->prepare(impl->gun,world.revolver,catalog,world.metal);
    impl->chalk=world.chalk;
    impl->prepare(impl->burst,world.burst,catalog,world.chalk);
    glBindTexture(GL_TEXTURE_2D,0);
    if(glGetError()) throw runtime_error("Actor upload failed");
}
Actors::~Actors()=default;
void Actors::draw(Scene& scene,const Solo& s,int w,int h,bool textures) {
    auto& r=*impl;
    auto c=s.camera;
    float cx=cos(c.yaw),sx=sin(c.yaw),cy=cos(c.pitch),sy=sin(c.pitch);
    float axes[]={sx,-cx*sy,cx*cy,-cx,-sx*sy,sx*cy,0,cy,sy};
    scene.draw(c,w,h,textures,[&](float zx,float zy){
        glUseProgram(r.shader);
        glUniform2f(r.loc("zoom"),zx,zy);
        glUniform3fv(r.loc("eye"),1,c.eye.data());
        glUniformMatrix3fv(r.loc("axes"),1,GL_FALSE,axes);
        r.value("clockTime",s.elapsed);
        glUniform3fv(r.loc("origin"),1,s.wall.data());
        glBindTexture(GL_TEXTURE_2D,r.maps.at(r.chalk));
        r.sprite(7);
        for(auto& e:s.enemies) {
            glUniform3fv(r.loc("origin"),1,e.feet.data());
            if(e.fall<.6f)r.sprite(6);
            r.value("yaw",e.yaw);r.value("stride",e.stride);
            r.value("reach",sin(e.windup*7.9f));
            r.value("fall",min(1.f,e.fall*1.03f));
            r.value("flinch",e.hurt/.14f);
            r.draw(r.bodies[e.id%2],0);
            r.draw(r.heads[(e.id/2)%2],1);
        }
    });
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(r.shader);
    glUniform2f(r.loc("zoom"),1.72f*h/w,1.72f);
    r.value("aim",s.aim);r.value("kick",s.kick/.135f);
    r.value("load",s.reload/1.65f);r.value("knife",sin(s.knife*6.98f));
    r.value("sway",sin(s.bob)*s.pace*(1-s.aim)*.24f);
    glUniform1i(r.loc("metalMap"),3);
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,r.maps.at(r.metal));
    glActiveTexture(GL_TEXTURE0);
    if(s.burst)r.draw(r.burst,3);
    else r.draw(r.gun,2);
    r.draw(r.hands,4);
    if(s.kick>.08f) {
        glDisable(GL_DEPTH_TEST);
        r.sprite(5);
    }
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);glDisable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D,0);
    glUseProgram(0);
    if(glGetError()) throw runtime_error("Actor draw failed");
}
}
