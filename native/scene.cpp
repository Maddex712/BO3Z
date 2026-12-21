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
layout(location=2) in vec4 meshNormal;
uniform vec3 eye,forwardAxis,rightAxis,upAxis;
uniform vec2 zoom;
uniform mat3 basis;
uniform vec3 origin;
out highp vec2 st;
out highp vec3 world;
out highp vec3 surfaceNormal;
void main(){
    world=basis*pos+origin;
    surfaceNormal=basis*(meshNormal.xyz*2.-1.);
    vec3 v=world-eye;
    float d=dot(v,forwardAxis);
    gl_Position=vec4(dot(v,rightAxis)*zoom.x,dot(v,upAxis)*zoom.y,
                     d*1.00024417-8.00097668,d);
    st=uv;
})";
const char* shadowVS=R"(#version 300 es
layout(location=0) in vec3 pos;
uniform mat3 basis;
uniform vec3 origin,lamp;
uniform int face;
void main(){
    vec3 v=basis*pos+origin-lamp;
    if(face<0){
        gl_Position=vec4((v.xy-vec2(-.32,.39)*v.z)/1160.,-v.z/2600.,1.);
    } else {
        int k=face/2;
        float z=v[k]*((face&1)==0?1.:-1.);
        gl_Position=vec4(v[(k+1)%3],v[(k+2)%3],(394.*z-7680.)/374.,z);
    }
})";
const char* shadowFS=R"(#version 300 es
precision highp float;
void main(){}
)";
const char* fs=R"(#version 300 es
precision highp float;
in vec2 st;
in vec3 world;
in vec3 surfaceNormal;
uniform vec3 eye;
uniform sampler2D baseMap;
uniform sampler2D occlusionMap;
uniform bool hasOcclusion;
uniform int mode;
uniform vec3 lamps[12];
uniform vec4 ritualLight;
uniform vec4 energy[12];
uniform int lampCount;
uniform int emissive;
uniform sampler2D emissionMap,detailMap;
uniform vec3 tint,secondary;
uniform highp sampler2DShadow shadowMap;
uniform vec3 center;
out vec4 pixel;
float lampVisibility(int row,vec3 dir){
    vec3 a=abs(dir);
    int k=a.x>a.y?(a.x>a.z?0:2):(a.y>a.z?1:2);
    float z=a[k];
    if(z<=10.) return 1.;
    vec2 p=vec2(dir[(k+1)%3],dir[(k+2)%3])/z;
    vec2 tile=vec2(k*2+(dir[k]<0.?1:0),row);
    vec2 uv=(tile+clamp(.5+.5*p,.004,.996))/vec2(6.,18.);
    return texture(shadowMap,vec3(uv,(384.-3840./(z-.8))/374.));
}
float daylight(vec3 p){
    vec3 a=p-center;
    vec2 uv=(a.xy-vec2(-.32,.39)*a.z)/2320.+.5;
    float edge=max(abs(uv.x-.5),abs(uv.y-.5));
    if(edge>.49)return 1.;
    float sum=0.;
    for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++){
        vec2 q=uv+vec2(i,j)/1152.;
        sum+=texture(shadowMap,vec3(q.x,(2.+q.y)/3.,.5-a.z/5200.));
    }
    return mix(sum/9.,1.,smoothstep(.39,.49,edge));
}
void main(){
    vec3 view=eye-world;
    vec3 n=normalize(surfaceNormal);
    if(dot(n,view)<0.)n=-n;
    vec4 albedo=mode==0?vec4(.41,.40,.39,1.):texture(baseMap,st);
    if(mode==4 || mode==6) {
        float weight=albedo.r;
        vec3 layer=secondary;
        if(mode==6)layer*=texture(detailMap,st*5.).rgb;
        albedo=vec4(mix(tint,layer,weight)*(.48+.32*weight),1.);
    } else if(mode==7) {
        vec2 ripple=texture(detailMap,st).rg*2.-1.;
        n=normalize(n+vec3(ripple,0.));
        albedo.rgb=texture(baseMap,st+.015*ripple).rgb;
    } else if(mode==5)albedo=vec4(tint*albedo.r,1.);
    else albedo.rgb*=tint;
    if((mode==2 || mode==3) && albedo.a<.38)discard;
    float dist=length(view);
    vec3 light=vec3(.39,.48,.65)*(.90+.48*n.z);
    if(hasOcclusion)light*=texture(occlusionMap,st).r;
    float sun=max(dot(n,normalize(vec3(-.32,.39,1.))),0.);
    if(sun>0.)light+=vec3(.46,.57,.77)*sun*daylight(world+n*1.6);
    light+=vec3(.17,.19,.27)*max(0.,dot(n,normalize(view)))/(1.+dist*dist/90000.);
    for(int i=0;i<lampCount;i++){
        vec3 dir=lamps[i]-world;
        float r2=dot(dir,dir);
        float limit=energy[i].w*energy[i].w;
        if(r2>limit || dot(n,dir)<=0.)continue;
        float attenuation=pow(clamp(1.-r2/limit,0.,1.),2.)/(1.+r2/7200.);
        float shade=lampVisibility(i,n*.9-dir);
        light+=energy[i].rgb*attenuation*dot(n,normalize(dir))*(.10+.90*shade);
    }
    if(ritualLight.w>0.) {
        vec3 delta=ritualLight.xyz-world;
        float d2=dot(delta,delta);
        float glow=max(0.,1.-d2/(ritualLight.w*ritualLight.w));
        light+=vec3(1.,.15,.035)*glow*glow*(.35+max(0.,dot(n,delta)*inversesqrt(1.+d2)));
    }
    vec3 c=albedo.rgb*light;
    if(mode==7) {
        float fresnel=pow(1.-clamp(dot(n,normalize(view)),0.,1.),5.);
        c+=light*(.05+.55*fresnel);
    }
    if(emissive==1)c+=vec3(2.3,1.4,.58)*(.65+.35*albedo.r);
    if(emissive==4)c+=albedo.rgb*vec3(.76,1.22,1.55);
    else if(emissive>=2){
        vec3 glow=texture(emissionMap,st).rgb;
        c+=emissive==2?glow*tint*3.:glow*glow*tint*vec3(1.8,1.38,.96);
    }
    c=c/(1.+.33*c)*1.15;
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
uniform vec3 pickupLights[4];
uniform int pickupCount;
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
    // Light nearby surfaces and integrate the glow along the visible
    // part of the camera ray. Foreground geometry cuts off the glow.
    if(pickupCount>0) {
        vec3 ray=normalize(p);
        for(int i=0;i<pickupCount;++i) {
            vec3 source=pickupLights[i];
            vec3 offset=source-p;
            float d2=dot(offset,offset);
            float lambert=max(0.,dot(n,offset)*inversesqrt(max(d2,.01)));
            c+=vec3(.045,.57,.15)*lambert*(1.-smoothstep(64.,6000.,d2));
            float along=dot(source,ray);
            vec3 falloff=source-ray*along;
            float glow=exp(-dot(falloff,falloff)/390.)*smoothstep(-25.,18.,length(p)-along);
            c+=vec3(.08,.65,.24)*glow;
        }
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
    if(!linked) {
        char log[2048]{};
        glGetProgramInfoLog(id,sizeof(log),nullptr,log);
        glDeleteProgram(id);
        throw runtime_error(string("Scene program link failed: ")+log);
    }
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
    Vec tint;
    bool cutout;
    Vec secondary;
    int layer;
    GLuint emission=0,occlusion=0,detail=0;
    bool neon=false,keyCrate=false,reviveSign=false;
};
}

unsigned sceneProgram(const char* vertex,const char* fragment){return program(vertex,fragment);}
struct Scene::Impl {
    GLuint shader=0,vao=0,buffers[2]{};
    map<pair<int,bool>,GLuint> images;
    vector<Draw> draws;
    bool broken=false;
    vector<Transform> transforms;
    unsigned canalTransform=0;
    vector<const Draw*> vicinity;
    Vec visibleCenter{1e6f,1e6f,1e6f};
    void collect(Vec eye) {
        auto delta=eye;
        for(int j=0;j<3;j++)delta[j]-=visibleCenter[j];
        if(dot(delta,delta)<128*128)return;
        visibleCenter=eye;
        vicinity.clear();
        for(auto& d:draws) {
            Vec gap;
            for(int j=0;j<3;j++)gap[j]=max(0.f,abs(d.center[j]-eye[j])-d.extent[j]);
            float radius=d.transform?clamp(520.f+8.f*sqrt(dot(d.extent,d.extent)),650.f,1340.f):3450.f;
            if(dot(gap,gap)<radius*radius)vicinity.push_back(&d);
        }
    }
    vector<Light> lights,fixtures;
    Light reviveLamp{};
    bool reviveOn=false;
    float positions[12][3]{},power[12][4]{};
    void relight(Vec eye) {
        center=eye;
        auto previous=lights;
        lights=fixtures;
        if(reviveOn)lights.push_back(reviveLamp);
        auto dist=[&](Vec p){for(int j=0;j<3;j++)p[j]-=eye[j];return dot(p,p);};
        if(lights.size()>12) {
            partial_sort(lights.begin(),lights.begin()+12,lights.end(),[&](const Light& a,const Light& b){
                return dist(a.pos)-a.radius*a.radius<dist(b.pos)-b.radius*b.radius;
            });
            lights.resize(12);
        }
        // Static lamps have world-space shadows. Keep an unchanged lamp
        // in its atlas row when the player moves between nearby streets.
        unsigned retained=0;
        for(unsigned i=0;i<previous.size() && i<lights.size();i++) {
            for(unsigned j=0;j<lights.size();j++) {
                if((retained&(1u<<j)) || previous[i].pos!=lights[j].pos ||
                   previous[i].radius!=lights[j].radius)continue;
                swap(lights[i],lights[j]);retained|=1u<<i;break;
            }
        }
        for(unsigned i=0;i<lights.size();++i) {
            copy_n(lights[i].pos.data(),3,positions[i]);
            copy_n(lights[i].color.data(),3,power[i]);
            power[i][3]=lights[i].radius;
        }
        shadows(retained);
    }
    // Depth atlas with six 192px views per street light and a directional
    // projection below them. Refresh the atlas as the player changes districts.
    GLuint atlas=0,shadowProgram=0,shadowTarget=0;
    Vec center{},start{};
    void shadows(unsigned retained) {
        constexpr int side=192,extent=side*6;
        if(!shadowTarget) {
            shadowProgram=program(shadowVS,shadowFS);
            glGenFramebuffers(1,&shadowTarget);
            glBindFramebuffer(GL_FRAMEBUFFER,shadowTarget);
            glGenTextures(1,&atlas);
            glBindTexture(GL_TEXTURE_2D,atlas);
            glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,extent,extent*3,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,atlas,0);
            GLenum off=GL_NONE;
            glDrawBuffers(1,&off);
            glReadBuffer(GL_NONE);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                throw runtime_error("Shadow atlas incomplete");
        } else glBindFramebuffer(GL_FRAMEBUFFER,shadowTarget);
        GLuint pass=shadowProgram;
        glEnable(GL_SCISSOR_TEST);
        glUseProgram(pass);
        glBindVertexArray(vao);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.5f,2);
        GLint basis=glGetUniformLocation(pass,"basis"),origin=glGetUniformLocation(pass,"origin");
        GLint lamp=glGetUniformLocation(pass,"lamp"),axis=glGetUniformLocation(pass,"face");
        for(int row=-1;row<int(lights.size());++row) {
            if(row>=0 && (retained&(1u<<row)))continue;
            if(row<0)glScissor(0,extent*2,extent,extent);
            else glScissor(0,row*side,extent,side);
            glClear(GL_DEPTH_BUFFER_BIT);
            auto pos=row<0?center:lights[row].pos;
            vector<const Draw*> casters;
            for(auto& d:draws) {
                if(d.overlay || d.lamp || d.cutout || (d.keyCrate && broken) ||
                   (canalTransform && d.transform==canalTransform))continue;
                float r=row<0?1500:lights[row].radius+4;
                if(abs(d.center[0]-pos[0])>r+d.extent[0] || abs(d.center[1]-pos[1])>r+d.extent[1] ||
                   abs(d.center[2]-pos[2])>r+d.extent[2])continue;
                if(d.transform && dot(d.extent,d.extent)<(row<0?360:68))continue;
                casters.push_back(&d);
            }
            glUniform3fv(lamp,1,pos.data());
            for(int face=0;face<(row<0?1:6);face++) {
                if(row<0) glViewport(0,extent*2,extent,extent);
                else glViewport(face*side,row*side,side,side);
                glUniform1i(axis,row<0?-1:face);
                unsigned transform=~0u;
                for(auto draw:casters) {
                    const auto& d=*draw;
                    Vec v;
                    for(int i=0;i<3;i++) v[i]=d.center[i]-pos[i];
                    if(row<0 && (abs(v[0])>1700+d.extent[0] || abs(v[1])>1700+d.extent[1]))continue;
                    if(row>=0) {
                        int k=face/2;
                        float far=(face%2?-v[k]:v[k])+d.extent[k];
                        int a=(k+1)%3,b=(k+2)%3;
                        if(far<10 || far-2*d.extent[k]>384 ||
                           abs(v[a])>far+d.extent[a] || abs(v[b])>far+d.extent[b]) continue;
                    }
                    if(d.transform!=transform) {
                        auto& t=transforms.at(d.transform);
                        Vec axes[]={t.x,t.y,t.z};
                        glUniformMatrix3fv(basis,1,GL_FALSE,axes[0].data());
                        glUniform3fv(origin,1,t.origin.data());
                        transform=d.transform;
                    }
                    glDrawElements(GL_TRIANGLES,d.count,GL_UNSIGNED_INT,
                                   reinterpret_cast<void*>(size_t(d.first)*4));
                }
            }
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glUseProgram(0);
        if(glGetError()) throw runtime_error("Shadow pass failed");
    }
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
        glDeleteTextures(1,&atlas);
        glDeleteFramebuffers(1,&shadowTarget);
        glDeleteProgram(shadowProgram);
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
    r.canalTransform=w.canalTransform;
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
    glVertexAttribPointer(2,4,GL_UNSIGNED_INT_2_10_10_10_REV,GL_TRUE,sizeof(WorldVertex),
                          reinterpret_cast<void*>(offsetof(WorldVertex,normal)));
    glEnableVertexAttribArray(2);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,r.buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,w.indices.size()*sizeof(uint32_t),w.indices.data(),GL_STATIC_DRAW);
    glActiveTexture(GL_TEXTURE0);
    r.fixtures=w.lights;
    r.reviveLamp={w.revive,{.37f,1.27f,1.85f},115};
    r.reviveLamp.pos[2]+=72;
    auto upload=[&](int image,bool scalar=false)->GLuint {
        if(image<0)return 0;
        auto [it,fresh]=r.images.try_emplace(make_pair(image,scalar),0);
        if(fresh) {
            auto t=catalog.image(image);
            glGenTextures(1,&it->second);
            glBindTexture(GL_TEXTURE_2D,it->second);
            // The mask and occlusion passes sample only red. Keep these
            // textures single-channel, including their mip chains.
            if(scalar) {
                for(size_t i=0;i<t.rgba.size()/4;++i)t.rgba[i]=t.rgba[4*i];
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);
                glTexImage2D(GL_TEXTURE_2D,0,GL_R8,t.width,t.height,0,GL_RED,GL_UNSIGNED_BYTE,t.rgba.data());
                glPixelStorei(GL_UNPACK_ALIGNMENT,4);
            } else glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,t.width,t.height,0,GL_RGBA,GL_UNSIGNED_BYTE,t.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        }
        return it->second;
    };
    unsigned lastLight=0;
    for(auto& s:w.surfaces) {
        auto& m=w.materials.at(s.material);
        if(m.hidden || (m.overlay && m.image<0)) continue;
        int layer=m.image>=0?1:m.mask>=0?4:m.occlusion>=0?5:0;
        int image=layer==4?m.mask:layer==5?m.occlusion:m.image;
        GLuint tex=upload(image,layer==4 || layer==5);
        const auto& model=s.object==~0u?m.name:w.materials[s.object].name;
        bool on=!m.name.ends_with("_off") && model.find("broken")==string::npos;
        bool glass=m.name.find("_glass")!=string::npos &&
                   (model.find("lamppost")!=string::npos || model.find("light_hanging")!=string::npos ||
                    model.find("light_sconce")!=string::npos || model.find("light_lamp_vintage")!=string::npos);
        bool bulb=on && (glass || model.find("light_bulb")!=string::npos || m.name.ends_with("_bulb"));
        bool cutout=model.find("foliage")!=string::npos || model.find("grass_")!=string::npos ||
                    m.name=="t7_metal_grating_01";
        Draw d{{},{},s.first,s.count,tex,m.overlay,s.transform,bulb,m.tint,cutout,m.secondary,layer};
        d.keyCrate=w.keyCrate.contains(s.transform);
        d.reviveSign=m.name=="mtl_p7_zm_vending_revive_sign";
        if(m.detail>=0) {
            d.detail=upload(m.detail);
            d.layer=layer==4?6:7;
        }
        if(layer!=5)d.occlusion=upload(m.occlusion,true);
        if(on)d.emission=upload(m.emission);
        d.neon=m.name.find("signage_neon")!=string::npos;
        for(unsigned i=0;i<3;i++) {
            d.center[i]=.5f*(s.lo[i]+s.hi[i]);
            d.extent[i]=.5f*(s.hi[i]-s.lo[i]);
        }
        r.draws.push_back(d);
        // Plaza and vintage sconces have a single mesh without a separate
        // glass material. Keep their emitters on the fixture itself.
        bool sconce=model.find("light_sconce_plaza")!=string::npos ||
                    model.find("light_sconce_vintage")!=string::npos;
        if(s.transform!=lastLight && on && (bulb || sconce || model.find("light_fixture_led")!=string::npos)) {
            auto pos=d.center;
            if(glass)pos[2]=s.lo[2]-9;
            r.fixtures.push_back({pos,{4.2f,2.32f,1.04f},380.f});
            lastLight=s.transform;
        }
    }
    glBindVertexArray(0);
    if(glGetError()) throw runtime_error("World upload failed");
    stable_sort(r.draws.begin(),r.draws.end(),[](const Draw& a,const Draw& b) {
        return tie(a.overlay,a.texture)<tie(b.overlay,b.texture);
    });
    r.start=w.spawns.at(0);
    r.relight(r.start);
}
Scene::~Scene()=default;
size_t Scene::textures() const {return impl->images.size();}

unsigned Scene::draw(const Camera& c,int width,int height,bool textured,
                     const function<void(float,float)>& actors,span<const Vec> pickupLights,bool crateBroken,bool restart,
                     bool reviveOn,const Vec* ritual,float grateOffset) {
    auto& r=*impl;
    if(restart)r.visibleCenter={1e6f,1e6f,1e6f};
    if(r.broken!=crateBroken || r.reviveOn!=reviveOn || (restart && r.center!=r.start)) {
        r.reviveOn=reviveOn;
        r.broken=crateBroken;
        r.lights.clear();
        r.relight(r.broken?c.eye:r.start);
    }
    if(hypot(c.eye[0]-r.center[0],c.eye[1]-r.center[1])>520 || abs(c.eye[2]-r.center[2])>300)
        r.relight(c.eye);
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
    glUniform3fv(loc("center"),1,r.center.data());
    glUniform1i(loc("shadowMap"),2);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D,r.atlas);
    glActiveTexture(GL_TEXTURE0);
    if(ritual)glUniform4f(loc("ritualLight"),(*ritual)[0],(*ritual)[1],(*ritual)[2]+32,235);
    else glUniform4f(loc("ritualLight"),0,0,0,0);
    int n=min<size_t>(12,r.lights.size());
    glUniform1i(loc("lampCount"),n);
    if(n) {
        glUniform3fv(loc("lamps[0]"),n,r.positions[0]);
        glUniform4fv(loc("energy[0]"),n,r.power[0]);
    }
    GLint emissive=loc("emissive");
    glUniform1i(loc("emissionMap"),3);
    glUniform1i(loc("detailMap"),4);
    glUniform1i(loc("occlusionMap"),1);
    GLint hasOcclusion=loc("hasOcclusion");
    glUniform1i(hasOcclusion,0);
    GLuint lastOcclusion=0;
    GLint tint=loc("tint"),secondary=loc("secondary");
    int previousLamp=-1;
    const float cx=cos(c.yaw),sx=sin(c.yaw),cy=cos(c.pitch),sy=sin(c.pitch);
    Vec f{cx*cy,sx*cy,sy},right{sx,-cx,0},up{-cx*sy,-sx*sy,cy};
    glUniform3fv(loc("eye"),1,c.eye.data());
    glUniform3fv(loc("forwardAxis"),1,f.data());
    glUniform3fv(loc("rightAxis"),1,right.data());
    glUniform3fv(loc("upAxis"),1,up.data());
    float zy=1.67f*c.zoom,zx=zy*float(height)/width;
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
    r.collect(c.eye);
    for(auto draw:r.vicinity) {
        const auto& d=*draw;
        if((!textured && d.overlay) || (r.broken && d.keyCrate))continue;
        Vec v;
        for(int i=0;i<3;i++) v[i]=d.center[i]-c.eye[i];
        if(r.canalTransform && d.transform==r.canalTransform)v[2]+=grateOffset;
        bool visible=true;
        for(auto& p:planes) {
            if(dot(v,p)+dot(d.extent,{abs(p[0]),abs(p[1]),abs(p[2])})<0) {visible=false;break;}
        }
        if(!visible) continue;
        glUniform3fv(tint,1,d.tint.data());
        GLuint occlusion=textured?d.occlusion:0;
        if(occlusion!=lastOcclusion) {
            glUniform1i(hasOcclusion,occlusion!=0);
            if(occlusion) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D,occlusion);
                glActiveTexture(GL_TEXTURE0);
            }
            lastOcclusion=occlusion;
        }
        if(d.detail && textured) {
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D,d.detail);
            glActiveTexture(GL_TEXTURE0);
        }
        if(d.layer==4 || d.layer==6)glUniform3fv(secondary,1,d.secondary.data());
        int source=d.emission && textured?(d.neon?2:3):int(d.lamp);
        if(d.reviveSign && reviveOn)source=4;
        if(source==2 || source==3) {
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D,d.emission);
            glActiveTexture(GL_TEXTURE0);
        }
        if(previousLamp!=source) {
            glUniform1i(emissive,source);
            previousLamp=source;
        }
        if(transform!=d.transform) {
            transform=d.transform;
            const auto& t=r.transforms.at(transform);
            Vec axes[]={t.x,t.y,t.z};
            glUniformMatrix3fv(basis,1,GL_FALSE,axes[0].data());
            Vec pos=t.origin;
            if(r.canalTransform && transform==r.canalTransform)pos[2]+=grateOffset;
            glUniform3fv(origin,1,pos.data());
        }
        int current=textured && d.texture?(d.overlay?2:(d.cutout?3:d.layer)):0;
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
    if(actors) actors(zx,zy);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glUseProgram(r.post);
    glUniform2f(glGetUniformLocation(r.post,"zoom"),zx,zy);
    glUniform1i(glGetUniformLocation(r.post,"depthMap"),1);
    Vec lights[4];
    int count=0;
    for(auto p:pickupLights) {
        for(int i=0;i<3;i++)p[i]-=c.eye[i];
        if(dot(f,p)<=0 || dot(p,p)>1400*1400)continue;
        lights[count++]={dot(right,p),dot(up,p),dot(f,p)};
        if(count==4)break;
    }
    glUniform1i(glGetUniformLocation(r.post,"pickupCount"),count);
    if(count)glUniform3fv(glGetUniformLocation(r.post,"pickupLights[0]"),count,lights[0].data());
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
