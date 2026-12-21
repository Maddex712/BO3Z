#include "actors.h"
#include <jni.h>
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace {
using namespace std;
using namespace t7;
void logInfo(const char* s) {__android_log_print(ANDROID_LOG_INFO,"BO3Z","%s",s);}
void error(JNIEnv* env,const exception& e) {
    __android_log_print(ANDROID_LOG_ERROR,"BO3Z","%s",e.what());
    if(!env->ExceptionCheck())env->ThrowNew(env->FindClass("java/io/IOException"),e.what());
}
struct Runtime {
    Catalog catalog;
    World world;
    unique_ptr<Retail> assets;
    unique_ptr<Walker> player;
    unique_ptr<Solo> game;
    unique_ptr<Scene> scene;
    unique_ptr<Actors> actors;
    bool playing=false;
    void load(int map,int core,int zombies,int ui,int patch,int shared) {
        auto info=catalog.select("zm_zod");
        if(info.missing)throw runtime_error(to_string(info.missing)+" missing map objects. Check the zone folder.");
        world=loadZod(map,catalog,info.images);
        world.program=bootZod(patch,shared,world.districts,world.hooks.size(),world.switches);
        logInfo(("Map startup executed "+to_string(world.program.instructions)+" instructions, "+
                 to_string(world.program.waits.size())+" district threads waiting").c_str());
        loadWallBuy(world,core,catalog,info.images);
        assets=make_unique<Retail>(world,zombies,ui);
        player=make_unique<Walker>(world);
        game=make_unique<Solo>(*player,world,*assets);
        logInfo(("Loaded Shadows of Evil animations and "+to_string(assets->hud.size())+" HUD images").c_str());
    }
    void graphics() {
        actors.reset();scene.reset();
        scene=make_unique<Scene>(world,catalog);
        actors=make_unique<Actors>(world,catalog,*assets);
        logInfo(("GLES scene and actors ready, "+to_string(scene->textures())+" scene textures").c_str());
    }
};
Runtime& session(jlong id) {
    if(!id)throw runtime_error("Missing game session");
    return *reinterpret_cast<Runtime*>(id);
}
}
extern "C" JNIEXPORT jlong JNICALL
Java_dev_local_bo3z_Play_load(JNIEnv* env,jclass,jobjectArray names,jintArray handles) {
    try {
        int count=env->GetArrayLength(handles);
        if(count<7 || count>261 || count!=env->GetArrayLength(names))throw runtime_error("Invalid archive list");
        vector<jint> files(count);
        env->GetIntArrayRegion(handles,0,count,files.data());
        auto app=make_unique<Runtime>();
        for(int i=6;i<count;i++) {
            auto str=static_cast<jstring>(env->GetObjectArrayElement(names,i));
            auto chars=env->GetStringUTFChars(str,nullptr);
            if(!chars)return 0;
            string name(chars);
            env->ReleaseStringUTFChars(str,chars);env->DeleteLocalRef(str);
            app->catalog.mount(name,files[i]);
        }
        app->load(files[0],files[1],files[2],files[3],files[4],files[5]);
        return reinterpret_cast<jlong>(app.release());
    }catch(const exception& e){error(env,e);return 0;}
}
extern "C" JNIEXPORT jbyteArray JNICALL
Java_dev_local_bo3z_Play_font(JNIEnv* env,jclass,jlong id) {
    auto& bytes=session(id).assets->font;
    auto array=env->NewByteArray(bytes.size());
    if(array)env->SetByteArrayRegion(array,0,bytes.size(),reinterpret_cast<jbyte*>(bytes.data()));
    return array;
}
extern "C" JNIEXPORT jlongArray JNICALL
Java_dev_local_bo3z_Play_clips(JNIEnv* env,jclass,jint fd,jint mapFd) {
    try {
        vector<jlong> values;
        for(auto& s:samples(fd,mapFd)) {
            values.push_back(s.offset);values.push_back(s.length);
            values.push_back(s.level);values.push_back(s.pcmBytes);
        }
        auto a=env->NewLongArray(values.size());
        if(a)env->SetLongArrayRegion(a,0,values.size(),values.data());
        return a;
    }catch(const exception& e){error(env,e);return nullptr;}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Play_initGL(JNIEnv* env,jclass,jlong id) {
    try {session(id).graphics();}catch(const exception& e){error(env,e);}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Play_frame(JNIEnv* env,jclass,jlong id,jint w,jint h,jfloat dt,
        jint keys,jfloat ahead,jfloat side,jfloat turn,jfloat tilt,jintArray state) {
    try {
        auto& a=session(id);
        auto& g=*a.game;
        if(!a.playing && (!g.health || !g.elapsed) && (keys&(32768|65536)))
            g.selectDistrict((g.district+((keys&32768)?5:1))%6);
        if(keys&512)a.playing=false;
        else if(keys&256) {
            if(!g.health || !g.elapsed)g.reset();
            a.playing=!a.playing;
            logInfo(a.playing?"Solo running":"Solo paused");
        }
        if(a.playing) {
            float sensitivity=2.75f*dt/g.camera.zoom;
            g.camera.yaw-=turn*sensitivity;
            g.camera.pitch=clamp(g.camera.pitch-tilt*sensitivity*.77f,-1.51f,1.51f);
            Input in;
            in.forward=ahead;in.right=side;in.sprint=keys&1;in.jump=keys&2;
            in.fire=keys&4;in.aim=keys&8;in.reload=keys&16;in.melee=keys&32;
            in.interact=keys&64;in.swapGun=keys&128;in.supply=keys&1024;
            g.advance(dt,in);
            if(!g.health){a.playing=false;logInfo("Game over");}
        }
        a.actors->draw(*a.scene,g,w,h);
        if(a.playing)a.actors->panels(g,w,h);
        uint32_t events[3]{};
        if(a.playing || !g.health)for(auto cue:g.sounds)events[int(cue)/32]|=1u<<(int(cue)%32);
        auto loop=a.playing?g.ritualLoopSound():Cue::count;
        if(a.playing || !g.health)g.sounds.clear();
        auto gate=g.atGate();
        int table=g.tableAction();auto& ritual=g.scripts.currentRitual();
        jint data[]={a.playing?1:(!g.health?3:g.elapsed>0?2:0),g.round,g.points,g.health,
                     g.mag,g.reserve,g.burst,g.kills,gate?gate->cost:g.atRevive()?(g.revivePowered()?-g.scripts.revivePrice:-1):
                     g.atWall()?(g.ownsBurst?2:1):0,
                     int(g.reload>0),g.recovery>0?int(ceil(g.recovery)):g.quickRevive?-1:0,
                     jint(events[0]),g.alive(),int(g.camera.eye[0]),int(g.camera.eye[1]),g.district,
                     g.pickupMessage>0?g.pickupId:0,int(ceil(g.doublePoints)),int(ceil(g.instaKill)),
                     g.beast?max(1,int(ceil(g.scripts.mana*Solo::beastTime))):0,
                     g.shockTarget()>=0?4:g.hookTarget()>=0?3:g.nearKey()?2:g.nearPen()?5:
                     g.nearBadge()?10:table?table:g.basin()>=0?1:0,g.scripts.beastCharges,
                     int(g.hasKey)|(int(g.hasPen)<<1)|(int(g.hasWorm)<<2)|(int(g.hasBadge)<<3)|(int(g.hasDetectiveWorm)<<4),
                     jint(events[1]),g.pulling,int(g.camera.eye[2]),
                     a.playing?int(g.transformerVolume()*100):0,int(t7::Cue::machineLoop),
                     ritual.active?int(ritual.progress):ritual.outcomePC?(ritual.complete?-2:-3):-1,
                     ritual.active && !g.inRitualRoom()?max(1,int(ceil(ritual.grace))):0,
                     jint(events[2]),loop==Cue::count?-1:int(loop)};
        env->SetIntArrayRegion(state,0,std::size(data),data);
    }catch(const exception& e){error(env,e);}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Play_destroy(JNIEnv*,jclass,jlong id){delete reinterpret_cast<Runtime*>(id);}
