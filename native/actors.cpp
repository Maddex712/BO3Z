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
layout(location=4) in vec4 meshNormal;
out highp vec3 surfaceNormal;
uniform vec3 eye,origin;
uniform mat3 axes;
uniform vec2 zoom;
uniform int kind;
uniform vec4 jRot[110];
uniform vec3 jPos[110];
// Full actor rigs exceed the GLES 3.0 default vertex uniform limit.
// The largest palette fits in one 16 KiB uniform block.
layout(std140) uniform WideRig {vec4 cRot[295];vec4 cPos[295];};
uniform bool wideRig;
uniform float yaw,clockTime,aim,sway,armSide;
uniform vec3 alignView;
out vec2 uv;
out vec3 pos;
mat2 rot(float a){float s=sin(a),c=cos(a);return mat2(c,s,-s,c);}
vec3 spin(vec3 v,int j){
    vec4 q=wideRig?cRot[j]:jRot[j];
    return v+2.*cross(q.xyz,cross(q.xyz,v)+q.w*v);
}
vec3 pose(vec3 v,int j){return spin(v,j)+(wideRig?cPos[j].xyz:jPos[j]);}
void skin(out vec3 v){
    v=vec3(0.);
    surfaceNormal=vec3(0.);
    for(int k=0;k<4;k++) if(weights[k]>0.) {
        int j=int(bones[k]);
        v+=weights[k]*pose(position,j);
        surfaceNormal+=weights[k]*spin(meshNormal.xyz*2.-1.,j);
    }
}
void main(){
    uv=tex;
    vec3 v=position;
    if(kind==6 || kind==7) {
        const vec2 corners[4]=vec2[4](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));
        uv=corners[gl_VertexID];
        pos=origin+(kind==6?vec3(uv*vec2(19.,15.),1.2):vec3(-uv.x*30.,.5,uv.y*30.));
        vec3 q=axes*(pos-eye);
        gl_Position=vec4(q.xy*zoom,q.z*1.00024417-8.00097668,q.z);
        return;
    }
    if((kind>=2 && kind<=4) || kind==9){
        // First-person view uses its own depth range and field of view.
        skin(v);
        if(kind==9)v+=vec3(0.,armSide*10.*(1.-smoothstep(5.,17.,v.x)),-.6);
        else v+=vec3(-3.,-.8+sway,-2.2+.06*sin(clockTime*2.7))+aim*alignView;
        pos=v;
        // The tentacle roots wrap behind the camera during a sprint.
        // Clip that section before it fills the view at the weapon near plane.
        float z=kind==9?v.x*1.02-10.1:v.x*1.005-.501;
        gl_Position=vec4(-v.y*zoom.x,v.z*zoom.y,z,v.x);
    } else {
        if(kind==23 || kind==29 || kind==30) {
            v=pose(position,0);
            surfaceNormal=spin(meshNormal.xyz*2.-1.,0);
        } else if(kind==5 || kind==8 || kind==12 || kind==13 || kind==20 || kind==21 || kind==26 || kind==27)
            surfaceNormal=meshNormal.xyz*2.-1.;
        else if(kind==0 || kind==10 || kind==11 || kind>=14)skin(v);
        else {
            v=pose(position,39);
            surfaceNormal=spin(meshNormal.xyz*2.-1.,39);
        }
        surfaceNormal.xy=rot(yaw)*surfaceNormal.xy;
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
uniform vec3 baseTint,layerTint;
uniform float flinch,kick;
uniform vec3 eye;
uniform vec4 ritualLight;
uniform mat3 axes;
in vec2 uv;
in vec3 pos;
in vec3 surfaceNormal;
out vec4 color;
void main(){
    if(kind==7) {
        vec4 ink=texture(colorMap,vec2(.5)+uv*vec2(.5,-.5));
        color=vec4(ink.rgb*1.35,ink.a);
        return;
    }

    if(kind==6) {
        color=vec4(.012,.008,.018,.62*(1.-smoothstep(.2,1.,length(uv))));
        return;
    }
    vec4 albedo=texture(colorMap,uv);
    vec3 n=normalize(surfaceNormal);
    bool firstPerson=(kind>=2 && kind<=4) || kind==9;
    vec3 view=normalize(firstPerson?-pos:eye-pos);
    if(dot(n,view)<0.) n=-n;
    if(eyes){color=vec4(1.,.52,.045,1.);return;}
    vec3 sun=normalize(vec3(-.35,-.48,1.));
    float diffuse=max(0.,dot(n,sun));
    float spec=pow(max(0.,dot(n,normalize(sun+view))),16.);
    float rim=pow(1.-max(0.,dot(n,view)),3.);
    if(kind==8) {
        // The drop models carry a single-channel occlusion texture.
        vec3 gold=vec3(1.,.69,.16)*(.54+.64*diffuse)*albedo.r;
        color=vec4(gold+vec3(1.,.91,.54)*spec+vec3(.08,1.,.35)*(.16+.88*rim),1.);
        return;
    }
    if(kind==21) {
        color=vec4(albedo.rgb*mix(.42,2.8,flinch),albedo.a);
        return;
    }
    // Use the same light as the room. Viewmodel coordinates are
    // forward, left, up, while the camera matrix gives right, up, forward.
    vec3 fire=vec3(0.);
    if(ritualLight.w>0.) {
        vec3 delta=ritualLight.xyz-pos;
        if(firstPerson) {
            vec3 q=axes*(ritualLight.xyz-eye);
            delta=vec3(q.z,-q.x,q.y)-pos;
        }
        float d2=dot(delta,delta);
        float glow=max(0.,1.-d2/(ritualLight.w*ritualLight.w));
        fire=vec3(1.,.15,.035)*glow*glow*(.35+max(0.,dot(n,delta)*inversesqrt(1.+d2)));
    }
    if(kind==24) {
        // The spectacles use a gloss map. Draw the lenses over the eyes.
        color=vec4(vec3(.28,.35,.41)+spec+fire*.3,.09+.36*rim+.18*albedo.r);
        return;
    }
    if(kind==25) {
        color=vec4(vec3(1.,.73,.36)*(.24+.48*diffuse+spec*albedo.r+fire),1.);
        return;
    }
    if(kind==22) {
        vec3 glow=texture(metalMap,uv).rgb;
        color=vec4(albedo.rgb*(.68+.65*diffuse+fire)+spec*.22+glow*vec3(1.,.49,.18)*(1.+flinch),1.);
        return;
    }
    if(kind==26 || kind==29) {
        // The badge face has engraved normals and no diffuse map.
        vec2 xy=albedo.rg*2.-1.;
        vec3 a=dFdx(pos),b=dFdy(pos);
        vec2 u=dFdx(uv),v=dFdy(uv);
        vec3 t=cross(b,n)*u.x+cross(n,a)*v.x;
        vec3 l=cross(b,n)*u.y+cross(n,a)*v.y;
        float scale=inversesqrt(max(1e-16,max(dot(t,t),dot(l,l))));
        vec3 relief=normalize((t*xy.x+l*xy.y)*scale+n*sqrt(max(.001,1.-dot(xy,xy))));
        float light=max(0.,dot(relief,sun));
        float shine=pow(max(0.,dot(relief,normalize(sun+view))),24.);
        color=vec4(vec3(.28+.55*light+shine)+fire+flinch*vec3(.29,.15,.04)*(.25+rim),1.);
        return;
    }
    if(kind==27 || kind==30)albedo.rgb*=sqrt(vec3(.039546,.033865,.03068));
    if(kind==20 || kind==23 || kind==27 || kind==30) {
        color=vec4(albedo.rgb*(.85+.65*diffuse+fire)+spec*.36+flinch*vec3(.46,.24,.05)*(.25+rim),1.);
        return;
    }
    if(kind==10 || kind==11) {
        vec3 brass=kind==11?albedo.rgb:mix(vec3(.32,.175,.04),vec3(.96,.72,.30),albedo.r);
        color=vec4(brass*(.81+.74*diffuse)+spec+vec3(.31,.17,.48)*rim+vec3(.42,.22,.055)*flinch,1.);
        return;
    }
    if(kind==18) {
        // The mechanical assembly uses a single-channel occlusion atlas.
        vec3 steel=albedo.rrr*(vec3(.28,.34,.41)+vec3(.43,.34,.25)*diffuse);
        color=vec4(steel+spec*.18+rim*.05,1.);
        return;
    }
    if((kind>=14 && kind<=17) || kind==28) {
        // Painted and bare metal use a layer mask. The dial, decals and
        // label are color textures. The pilot light has its own surface.
        if(kind==17) {
            color=vec4(albedo.rgb*(.55+diffuse)+.28*spec,.18+.43*rim);
            return;
        }
        if(kind==14 || kind==28)albedo=vec4(mix(baseTint,layerTint,albedo.r),1.);
        else if(albedo.a<.3)discard;
        else albedo.rgb*=baseTint;
        vec3 finish=albedo.rgb*(vec3(.64,.71,.83)+diffuse)+spec*.27+rim*.08;
        if(kind==28)finish=finish*1.15/(1.+.33*finish);
        if(kind==16)finish+=flinch>0.?vec3(.18,1.,.5):baseTint;
        color=vec4(mix(finish,vec3(.22,.27,.36),min(length(eye-pos)*.00047,.55)),1.);
        return;
    }
    if(kind==13) {
        color=vec4(albedo.rgb*(.45+flinch*2.4),1.);
        return;
    }
    if(albedo.a<.36) discard;
    if(kind==9) {
        color=vec4(albedo.rgb*(vec3(.77,.66,.88)+diffuse+fire)+vec3(.38,.16,.52)*rim+.28*spec,1.);
        return;
    }
    vec3 rgb=albedo.rgb*(vec3(.59,.66,.78)+vec3(.72,.61,.44)*diffuse+fire);
    if(kind>=2 && kind<=4){
        if(kind==2) {
            vec3 metal=texture(metalMap,uv).rgb;
            float edge=pow(1.-abs(n.z),4.);
            rgb+=metal*(.16+.19*diffuse+.16*rim+.075*edge)*vec3(.91,.99,1.18);
        }
        rgb+=vec3(.27,.31,.36)*spec+vec3(.06,.07,.09)*rim;
        rgb+=vec3(.77,.39,.09)*kick*kick*max(0.,n.x+.32);
    } else {
        rgb+=vec3(.13,.16,.21)*rim+.06*spec;
        if(kind!=12)rgb+=vec3(.36,.039,.018)*flinch;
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
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4,4,GL_UNSIGNED_INT_2_10_10_10_REV,GL_TRUE,sizeof(WorldVertex),(void*)offsetof(WorldVertex,normal));
        if(!m->skin.empty()) {
            glBindBuffer(GL_ARRAY_BUFFER,buffers[1]);
            glBufferData(GL_ARRAY_BUFFER,m->skin.size()*sizeof(Skin),m->skin.data(),GL_STATIC_DRAW);
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(Skin),nullptr);
            glEnableVertexAttribArray(3);
            glVertexAttribIPointer(3,4,GL_UNSIGNED_SHORT,sizeof(Skin),(void*)offsetof(Skin,joints));
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[2]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,m->indices.size()*4,m->indices.data(),GL_STATIC_DRAW);
        glBindVertexArray(0);
    }
    ~Buffer(){glDeleteVertexArrays(1,&vao);glDeleteBuffers(3,buffers);}
};
}
struct Actors::Impl {
    GLuint shader=sceneProgram(vertex,fragment);
    Buffer bodies[2],heads[2],gun,hands,burst,gate,keeper,ritualKey,relic,circle,victim,partner;
    Buffer tentacles[2],key,gargoyle,powerBox,stairs,grill,crane,cargo,pen,badge;
    GLuint wideBuffer=0;
    void widePalette(const Pose& pose) {
        array<Quat,590> joints{};
        if(pose.size()>295)throw runtime_error("Oversized bone palette");
        for(size_t i=0;i<pose.size();i++) {
            joints[i]=pose.at(i).rotation;
            auto p=pose[i].translation;
            joints[i+295]={p[0],p[1],p[2],0};
        }
        glBindBuffer(GL_UNIFORM_BUFFER,wideBuffer);
        glBufferData(GL_UNIFORM_BUFFER,sizeof(joints),joints.data(),GL_STREAM_DRAW);
    }
    map<string,Buffer> power;
    int metal=-1,chalk=-1;
    map<string,GLuint> ui;
    GLuint panel=0;
    void palette(const Pose& pose,int count=105,int first=0) {
        array<Quat,110> q;
        array<Vec,110> p;
        for(int i=0;i<count;i++){q[i]=pose[first+i].rotation;p[i]=pose[first+i].translation;}
        glUniform4fv(loc("jRot[0]"),count,q[0].data());
        glUniform3fv(loc("jPos[0]"),count,p[0].data());
    }
    map<int,GLuint> maps;
    GLint loc(const char* name) {return glGetUniformLocation(shader,name);}
    void value(const char* name,float x){glUniform1f(loc(name),x);}
    void prepare(Buffer& buffer,const Model& m,const Catalog& catalog,int joints,int extra=-1,
                 const Texture* embedded=nullptr) {
        // A palette contains only the active model's joints.
        if(joints)
            for(auto& skin:m.skin)for(size_t i=0;i<skin.weights.size();i++)
                if(skin.weights[i] && skin.joints[i]>=joints)throw runtime_error("Invalid mesh joint index");
        buffer.init(m);
        auto ids=m.images;
        if(extra>=0) ids.push_back(extra);
        for(int id:ids) {
            if((id<0 && !(id==-2 && embedded)) || maps.contains(id)) continue;
            auto image=id==-2?*embedded:catalog.image(id);
            GLuint& tex=maps[id];
            glGenTextures(1,&tex);
            glBindTexture(GL_TEXTURE_2D,tex);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        }
    }
    void draw(Buffer& b,int kind,const Material* surfaces=nullptr,
              const vector<pair<float,float>>* visibility=nullptr,float phase=0) {
        glBindVertexArray(b.vao);
        unsigned first=0,glass=0;
        bool glasses=&b==&victim || &b==&partner;
        size_t pane=&b==&victim?5:&b==&partner?15:6;
        for(size_t i=0;i<b.m->counts.size();++i) {
            if(visibility) {
                auto [from,to]=visibility->at(i);
                if(phase<from || phase>=to){first+=b.m->counts[i];continue;}
            }
            if((kind==14 || glasses) && i==pane) {
                glass=first;first+=b.m->counts[i];continue;
            }
            int image=b.m->images[i];
            int part=kind==10 && (i==0 || i==6 || i==7)?11:kind==12 && i==1?13:kind;
            if(&b==&victim && i==7)part=25;
            if(&b==&partner && i==10)part=18;
            if(&b==&badge && i==1)part=kind+1;
            if(surfaces) {
                if(kind==18)part=surfaces[i].mask>=0?14:surfaces[i].occlusion>=0?18:15;
                else part=i==8?16:i==0 || i==7 || i==10?15:14;
                if(&b==&cargo && i==7)part=28;
                glUniform3fv(loc("baseTint"),1,surfaces[i].tint.data());
                glUniform3fv(loc("layerTint"),1,surfaces[i].secondary.data());
            }
            glUniform1i(loc("kind"),part);
            glUniform1i(loc("eyes"),image<0);
            if(image>=0) glBindTexture(GL_TEXTURE_2D,maps.at(image));
            glDrawElements(GL_TRIANGLES,b.m->counts[i],GL_UNSIGNED_INT,(void*)(size_t(first)*4));
            first+=b.m->counts[i];
        }
        if(glass) {
            // Draw the lenses after the face and the glass after the dial.
            glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glUniform1i(loc("kind"),glasses?24:17);
            glBindTexture(GL_TEXTURE_2D,maps.at(b.m->images[pane]));
            glDrawElements(GL_TRIANGLES,b.m->counts[pane],GL_UNSIGNED_INT,(void*)(size_t(glass)*4));
            glDepthMask(GL_TRUE);glDisable(GL_BLEND);
        }
    }
    void sprite(int kind) {
        glBindVertexArray(0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1i(loc("kind"),kind);
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);
    }
    ~Impl(){
        glDeleteBuffers(1,&wideBuffer);
        for(auto& [key,t]:ui)glDeleteTextures(1,&t);
        glDeleteProgram(panel);
        for(auto& [id,t]:maps)glDeleteTextures(1,&t);
        glDeleteProgram(shader);
    }
};
Actors::Actors(const World& world,const Catalog& catalog,const Retail& source):impl(make_unique<Impl>()),assets(source) {
    impl->panel=sceneProgram(R"(#version 300 es
uniform vec4 rect;
out vec2 uv;
void main(){
    uv=vec2(gl_VertexID&1,gl_VertexID>>1);
    gl_Position=vec4(rect.xy+uv*rect.zw,0.,1.);
})",R"(#version 300 es
precision highp float;
in vec2 uv;
uniform sampler2D imageMap;
uniform vec4 tint;
uniform float sweep;
out vec4 color;
void main(){
    vec2 v=uv-.5;
    if(sweep<1. && atan(-v.x,v.y)*.15915494+.5>sweep)discard;
    color=texture(imageMap,uv)*tint;
})");
    glActiveTexture(GL_TEXTURE0);
    for(auto& [key,t]:source.hud) {
        auto& id=impl->ui[key];
        glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,t.width,t.height,0,GL_RGBA,GL_UNSIGNED_BYTE,t.rgba.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    }
    glActiveTexture(GL_TEXTURE0);
    for(int i=0;i<2;++i) {
        impl->prepare(impl->bodies[i],world.bodies[i],catalog,105);
        impl->prepare(impl->heads[i],world.heads[i],catalog,0);
    }
    impl->prepare(impl->keeper,world.keeper,catalog,130);
    impl->prepare(impl->hands,world.hands,catalog,110);
    impl->prepare(impl->gate,world.gate,catalog,0);
    impl->prepare(impl->stairs,world.staircase,catalog,73);
    impl->prepare(impl->pen,world.pen,catalog,0);
    impl->prepare(impl->badge,world.badge,catalog,0);
    impl->prepare(impl->ritualKey,world.ritualKey,catalog,45);
    impl->prepare(impl->victim,world.victim,catalog,295);
    impl->prepare(impl->partner,world.partner,catalog,295,-1,&world.partnerLens);
    impl->prepare(impl->relic,world.relic,catalog,40,world.wormGlow);
    impl->prepare(impl->circle,world.circle,catalog,0);
    impl->prepare(impl->crane,world.crane,catalog,31);
    impl->prepare(impl->cargo,world.cargo,catalog,273);
    glGenBuffers(1,&impl->wideBuffer);
    impl->widePalette(source.cargo.frames.front());
    glUniformBlockBinding(impl->shader,glGetUniformBlockIndex(impl->shader,"WideRig"),0);
    impl->prepare(impl->grill,world.grill,catalog,104);
    impl->prepare(impl->gargoyle,world.gargoyle,catalog,0);
    impl->prepare(impl->powerBox,world.powerBox,catalog,3);
    for(auto& [name,model]:world.powerModels)impl->prepare(impl->power[name],model,catalog,0);
    impl->prepare(impl->key,world.summoningKey,catalog,41);
    for(int i=0;i<2;i++)impl->prepare(impl->tentacles[i],world.tentacles[i],catalog,world.beastRig[i].rig.size());
    impl->metal=world.metal;
    impl->prepare(impl->gun,world.revolver,catalog,16,world.metal);
    impl->chalk=world.chalk;
    impl->prepare(impl->burst,world.burst,catalog,15,world.chalk);
    glBindTexture(GL_TEXTURE_2D,0);
    if(glGetError()) throw runtime_error("Actor upload failed");
}
Actors::~Actors()=default;
void Actors::panels(const Solo& s,int w,int h) {
    auto& r=*impl;
    glUseProgram(r.panel);glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    float unit=min(w/1100.f,h/720.f),width=w/unit,height=h/unit;
    GLint sweep=glGetUniformLocation(r.panel,"sweep");
    glUniform1f(sweep,1);
    auto draw=[&](string key,float left,float top,float sx,float sy,Vec color,float alpha){
        glBindTexture(GL_TEXTURE_2D,r.ui.at(key));
        glUniform4f(glGetUniformLocation(r.panel,"rect"),left*2/width-1,1-top*2/height,2*sx/width,-2*sy/height);
        glUniform4f(glGetUniformLocation(r.panel,"tint"),color[0],color[1],color[2],alpha);
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    };
    draw("panel_rnd",0,height-200,224,200,{.03,.015,.01},.9);
    if(s.hookTarget()>=0)draw("grapple",width*.5f-32,height*.5f-32,64,64,{1,1,1},1);
    if(!s.beast) {
        draw("panel_ammo",width-328,height-192,328,192,{.03,.015,.01},.9);
        draw("ammo_elmclipamo",width-151,height-97,72,72,{1,.72,.44},1);
        draw("ammo_elmttlamo",width-69,height-73,40,32,{1,.72,.44},1);
    }
    if(s.recovery>0) {
        float x=(width-160)*.5f,y=(height-160)*.5f;
        float progress=1-s.recovery/Solo::recoveryTime;
        draw("revive_glow",x,y,160,160,{.25,.64,1},.82f);
        draw("revive_ringmiddle",x,y,160,160,{.46,.78,1},1);
        glUniform1f(sweep,progress);
        draw("revive_ringtop",x,y,160,160,{1,1,1},1);
        glUniform1f(sweep,1);
        draw("revive_skull",x,y,160,160,{1,1,1},1);
    }
    if(s.round<=5) {
        // Each of the first four files contains one stroke. The fifth
        // crosses all four and therefore uses the full width.
        for(int i=1;i<=s.round;++i) {
            auto key="rnd_mrk"+to_string(i)+"def";
            auto& t=assets.hud.at(key);
            float x=i==5?24:24+22*(i-1);
            draw(key,x,height-115+(132-t.height)*.25f,t.width*.66f,t.height*.66f,{3,2,2},1);
        }
    } else {
        float x=23;
        for(char digit:to_string(s.round)){
            draw(string("rnd_nmbr")+digit,x,height-114,50,75,{2,2,2},1);
            x+=40;
        }
    }
    glDisable(GL_BLEND);glBindTexture(GL_TEXTURE_2D,0);glUseProgram(0);
}
void Actors::draw(Scene& scene,const Solo& s,int w,int h,bool textures) {
    auto& r=*impl;
    auto c=s.camera;
    float cx=cos(c.yaw),sx=sin(c.yaw),cy=cos(c.pitch),sy=sin(c.pitch);
    float axes[]={sx,-cx*sy,cx*cy,-cx,-sx*sy,sx*cy,0,cy,sy};
    vector<Vec> lights;
    vector<Buffer*> pickups;
    for(auto& drop:s.drops) {
        if(drop.lifespan<5 && fmod(drop.lifespan,.4f)<.12f)continue;
        auto p=drop.pos;
        p[2]+=38+3*sin(s.elapsed*3);
        lights.push_back(p);
        pickups.push_back(&r.power.at(s.scripts.pickups.at(drop.type).model));
    }
    auto& rite=s.scripts.currentRitual();
    auto& light=s.scripts.currentSite==MapProgram::Site::Detective?s.map.detectiveAnchor:s.map.ritualAnchor.pos;
    bool lit=rite.active || (rite.complete && rite.outcomePC);
    scene.draw(c,w,h,textures,[&](float zx,float zy){
        glUseProgram(r.shader);
        glBindBufferBase(GL_UNIFORM_BUFFER,0,r.wideBuffer);
        glUniform2f(r.loc("zoom"),zx,zy);
        glUniform3fv(r.loc("eye"),1,c.eye.data());
        glUniformMatrix3fv(r.loc("axes"),1,GL_FALSE,axes);
        glUniform4f(r.loc("ritualLight"),light[0],light[1],light[2]+32,lit?235:0);
        r.value("clockTime",s.elapsed);
        glUniform3fv(r.loc("origin"),1,s.wall.data());
        glBindTexture(GL_TEXTURE_2D,r.maps.at(r.chalk));
        r.sprite(7);
        r.value("flinch",0);
        for(auto& g:s.map.gates)if(s.closed(g)) {
            glUniform3fv(r.loc("origin"),1,g.pos.data());
            r.value("yaw",g.yaw);r.draw(r.gate,5);
        }
        auto& state=s.scripts.crane;
        auto& base=s.map.craneBase;
        if(hypot(base.pos[0]-c.eye[0],base.pos[1]-c.eye[1])<2000) {
            float age=state.state?s.elapsed-state.started:0;
            glUniform3fv(r.loc("origin"),1,base.pos.data());
            r.value("yaw",base.yaw);
            r.palette(assets.crane.sample(age/assets.crane.duration()),31);
            r.draw(r.crane,18,s.map.craneMaterials.data());
            // The moving crate is relative to the link joint, whose
            // rotation differs from the static model's orientation.
            auto q=s.map.craneRig.bind.at(2).rotation;
            r.value("yaw",base.yaw+2*atan2(q[2],q[3]));
            glUniform3fv(r.loc("origin"),1,s.map.crateStart.pos.data());
            float phase=min(age/assets.cargo.duration(),1.f);
            r.widePalette(assets.cargo.sample(phase));
            glUniform1i(r.loc("wideRig"),1);
            r.draw(r.cargo,18,s.map.cargoMaterials.data(),&assets.cargoVisibility,phase);
            glUniform1i(r.loc("wideRig"),0);
        }
        auto& crate=s.map.badgeCrate;
        if(hypot(crate.pos[0]-c.eye[0],crate.pos[1]-c.eye[1])<1600) {
            auto& badge=s.scripts.badge;
            float phase=badge.started<0?0:min((s.elapsed-badge.started)/assets.canalBreak.duration(),1.f);
            glUniform3fv(r.loc("origin"),1,crate.pos.data());
            r.value("yaw",crate.yaw);
            r.widePalette(assets.canalBreak.sample(phase));
            glUniform1i(r.loc("wideRig"),1);
            r.draw(r.cargo,18,s.map.cargoMaterials.data(),&assets.canalVisibility,phase);
            glUniform1i(r.loc("wideRig"),0);
            if(badge.visible) {
                auto& p=s.map.badgeDrop;
                glUniform3fv(r.loc("origin"),1,p.pos.data());
                r.value("yaw",p.yaw);r.value("flinch",badge.glow?1:0);
                r.draw(r.badge,26);r.value("flinch",0);
            }
        }
        auto drawCircle=[&](const World::Placement& circle,bool lit) {
            if(hypot(circle.pos[0]-c.eye[0],circle.pos[1]-c.eye[1])>=1600)return;
            glUniform3fv(r.loc("origin"),1,circle.pos.data());
            r.value("yaw",circle.yaw);r.value("flinch",lit?1:0);
            glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,lit?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);r.draw(r.circle,21);glDepthMask(GL_TRUE);glDisable(GL_BLEND);
            r.value("flinch",0);
        };
        auto drawRitual=[&](const MapProgram::Ritual& rite,bool detective) {
            auto& circle=detective?s.map.detectiveCircle:s.map.ritualCircle;
            bool active=rite.active || (rite.complete && rite.outcomePC);
            drawCircle(circle,active);
            if(!active && !rite.relic && !(detective?s.badgePlaced:s.penPlaced))return;
            if(hypot(circle.pos[0]-c.eye[0],circle.pos[1]-c.eye[1])>=1600)return;
            auto frame=assets.ritualFrame(s.map,rite,s.elapsed);
            World::Placement anchor=detective?World::Placement{s.map.detectiveAnchor,circle.yaw}:s.map.ritualAnchor;
            glUniform3fv(r.loc("origin"),1,anchor.pos.data());
            r.value("yaw",anchor.yaw);
            if(frame.key) {
                r.value("flinch",1);
                r.palette(*frame.key,45);r.draw(r.ritualKey,10);
                r.value("flinch",0);
            }
            if(!frame.pen.empty()) {
                r.palette(frame.pen,1);
                if(detective)r.draw(r.badge,29);
                else r.draw(r.pen,23);
            }
            if(!frame.victim.empty()) {
                r.widePalette(frame.victim);
                glUniform1i(r.loc("wideRig"),1);
                r.draw(detective?r.partner:r.victim,0);
                glUniform1i(r.loc("wideRig"),0);
            }
            if(!frame.worm.empty()) {
                r.value("flinch",rite.glow?.72f+.28f*sin(s.elapsed*4):0);
                glUniform1i(r.loc("metalMap"),3);
                glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,r.maps.at(s.map.wormGlow));
                glActiveTexture(GL_TEXTURE0);
                r.palette(frame.worm,40);r.draw(r.relic,22);r.value("flinch",0);
            }
        };
        drawRitual(s.scripts.ritual,false);
        drawRitual(s.scripts.detectiveRitual,true);
        if(state.visible) {
            auto& p=s.map.penDrop;
            glUniform3fv(r.loc("origin"),1,p.pos.data());
            r.value("yaw",p.yaw);r.value("flinch",state.glow?1:0);
            r.draw(r.pen,20);
            r.value("flinch",0);
        }
        for(auto& [name,route]:s.map.stairs) {
            auto& base=route.base;
            if(hypot(base.pos[0]-c.eye[0],base.pos[1]-c.eye[1])>1050)continue;
            auto& box=s.scripts.switches.at(s.scripts.stairSwitch.at(name));
            float age=box.light?s.elapsed-box.activated:0;
            glUniform3fv(r.loc("origin"),1,base.pos.data());
            r.value("yaw",base.yaw);
            r.palette(assets.stairsOpen.sample(age/assets.stairsOpen.duration()),73);
            r.draw(r.stairs,18,s.map.stairMaterials.data());
            r.palette(assets.grillOpen.sample(age/assets.grillOpen.duration()),104);
            for(auto& gate:route.gates) {
                glUniform3fv(r.loc("origin"),1,gate.pos.data());
                r.value("yaw",gate.yaw);
                r.draw(r.grill,19);
            }
        }
        for(size_t i=0;i<s.map.boxes.size();++i) {
            auto& box=s.map.boxes[i];
            auto& state=s.scripts.switches.at(i);
            float dx=box.pos[0]-c.eye[0],dy=box.pos[1]-c.eye[1];
            if(dx*dx+dy*dy>1200*1200)continue;
            glUniform3fv(r.loc("origin"),1,box.pos.data());
            r.value("yaw",box.yaw);
            r.value("flinch",state.light?1:0);
            float age=state.light?s.elapsed-state.activated:0;
            float start=(assets.boxStart.frames.size()-1)/assets.boxStart.fps;
            float loop=(assets.boxIdle.frames.size()-1)/assets.boxIdle.fps;
            r.palette(age<start?assets.boxStart.sample(age/start):
                      assets.boxIdle.sample(fmod((age-start)/loop,1.f)),3);
            r.draw(r.powerBox,14,s.map.boxMaterials.data());
        }
        for(size_t i=0;i<s.map.hooks.size();++i) {
            auto& hook=s.map.hooks[i];
            float dx=hook.pos[0]-c.eye[0],dy=hook.pos[1]-c.eye[1];
            if(dx*dx+dy*dy>2400*2400)continue;
            glUniform3fv(r.loc("origin"),1,hook.pos.data());
            r.value("flinch",s.beast && s.elapsed>=s.scripts.hookReady.at(i)?1:0);
            r.value("yaw",hook.yaw);r.draw(r.gargoyle,12);
        }
        r.value("flinch",0);
        if(s.scripts.keyVisible) {
            glUniform3fv(r.loc("origin"),1,s.map.keyPos.data());
            r.value("yaw",0);
            r.value("flinch",s.scripts.keyGlow?.72f+.28f*sin(s.elapsed*4):0);
            r.palette(assets.keyIdle.sample(fmod(s.elapsed*assets.keyIdle.fps/60,1.f)),41);
            r.draw(r.key,10);
            r.value("flinch",0);
        }
        for(size_t i=0;i<pickups.size();++i) {
            glUniform3fv(r.loc("origin"),1,lights[i].data());
            r.value("yaw",s.elapsed*1.8f);
            r.draw(*pickups[i],8);
        }
        for(auto& e:s.enemies) {
            if(e.keeper && e.health<=0)continue;
            glUniform3fv(r.loc("origin"),1,e.feet.data());
            if(e.fall<.6f)r.sprite(6);
            r.value("yaw",e.yaw);
            r.value("flinch",e.hurt/.14f);
            if(e.keeper) {
                r.widePalette(assets.keeperPose(e.stride,e.windup));
                glUniform1i(r.loc("wideRig"),1);
                r.draw(r.keeper,0);
                glUniform1i(r.loc("wideRig"),0);
                continue;
            }
            r.palette(assets.pose(e.id,e.stride,e.windup,e.fall));
            r.draw(r.bodies[e.id%2],0);
            r.draw(r.heads[(e.id/2)%2],1);
        }
    },lights,s.crateBroken,!s.district && s.elapsed<.15f,s.revivePowered(),
       lit?&light:nullptr,s.scripts.grate.offset(s.elapsed));
    glClear(GL_DEPTH_BUFFER_BIT);
    if(s.recovery>0) {
        glBindVertexArray(0);glDisable(GL_DEPTH_TEST);glUseProgram(0);
        return;
    }
    glEnable(GL_DEPTH_TEST);
    glUseProgram(r.shader);
    glUniform2f(r.loc("zoom"),1.72f*h/w,1.72f);
    r.value("aim",s.aim);r.value("kick",s.kick/.135f);
    glUniform3f(r.loc("alignView"),0,4.315f,s.burst?2.02f:2.74f);
    r.value("sway",sin(s.bob)*s.pace*(1-s.aim)*.24f);
    glUniform1i(r.loc("metalMap"),3);
    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,r.maps.at(r.metal));
    glActiveTexture(GL_TEXTURE0);
    if(s.beast) {
        for(int i=0;i<2;i++) {
            auto& idle=assets.beastIdle[i];
            auto& run=assets.beastRun[i];
            float travel=s.pullTime-Solo::castTime;
            const Pose& pose=!i && s.pulling>=0?
                (travel<0?assets.grappleOut.sample(s.pullTime/Solo::castTime):
                 travel<s.travelTime?assets.grapplePull.sample(travel/s.travelTime):
                 assets.grappleIn.sample((travel-s.travelTime)/Solo::retractTime)):
                s.knife>0?assets.beastStrike[i].sample(1-s.knife/.8f):
                i && s.shock>0?assets.beastShock.sample(1-s.shock/.8f):
                s.transformed<1.44f?assets.beastRaise[i].sample(s.transformed/1.44f):
                s.pace>.95f?run.sample(fmod(s.transformed*.5f,1.f)):
                idle.sample(fmod(s.transformed*idle.fps/(idle.frames.size()-1),1.f));
            if(!i && s.pulling>=0) {
                auto target=s.map.hooks.at(s.pulling).pos;
                for(int k=0;k<3;k++)target[k]-=c.eye[k];
                // Account for the viewmodel's FOV and vertical adjustment.
                float ahead=cx*target[0]+sx*target[1];
                Vec local{cy*ahead+sy*target[2],(cx*target[1]-sx*target[0])*(1.67f/1.72f),
                          (cy*target[2]-sy*ahead)*(1.67f/1.72f)+.6f};
                float reach=travel<0?s.pullTime/Solo::castTime:1-(travel-s.travelTime)/Solo::retractTime;
                r.palette(assets.anchorClaw(s.map.beastRig[0],pose,local,reach),107);
            } else r.palette(pose,s.map.beastRig[i].rig.size());
            r.value("armSide",i?1.f:-1.f);
            r.draw(r.tentacles[i],9);
        }
    } else {
        auto& idle=s.burst?assets.burstIdle:assets.idle;
        auto& fire=s.burst?assets.burstFire:assets.fire;
        auto& reload=s.burst?(s.mag?assets.burstReload:assets.burstEmpty):assets.reload;
        const Pose& view=s.burst && s.knife>0?assets.melee.sample(1-s.knife/.45f):
                         s.reload>0?reload.sample(1-s.reload/1.65f):
                         s.kick>0?fire.sample(1-s.kick/.135f):idle.frames.front();
        r.palette(view,s.burst?15:16,110);
        if(s.burst)r.draw(r.burst,3);
        else r.draw(r.gun,2);
        r.palette(view,110);
        r.draw(r.hands,4);
    }

    glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);glDisable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D,0);
    glUseProgram(0);
    if(glGetError()) throw runtime_error("Actor draw failed");
}
}
