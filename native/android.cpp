#include "zone.h"
#include <jni.h>
#include <mutex>
#include <stdexcept>

namespace {
std::mutex guard;
t7::Texture current;
t7::Mesh geometry;
// Only the serial I/O executor accesses the catalog. The GL thread sees
// a finished texture or mesh, never a partially loaded package.
std::unique_ptr<t7::Catalog> catalog;
std::unique_ptr<t7::Scripts> scripts;
t7::MapInfo mapInfo;
std::string directorySummary;
struct Utf {
    JNIEnv* env;
    jstring value;
    const char* text;
    Utf(JNIEnv* e,jstring s):env(e),value(s),text(e->GetStringUTFChars(s,nullptr)) {}
    ~Utf(){if (text) env->ReleaseStringUTFChars(value,text);}
};
void fail(JNIEnv* env, const char* type, const char* message) {
    if (auto ex=env->FindClass(type)) env->ThrowNew(ex,message);
}
}
extern "C" JNIEXPORT jstring JNICALL
Java_dev_local_bo3z_Lab_read(JNIEnv* env,jclass,jint fd,jint index) {
    try {
        auto r=t7::load(fd,index);
        {
            std::lock_guard lock(guard);
            current=std::move(r.texture);
            geometry={};
        }
        return env->NewStringUTF(r.summary.c_str());
    } catch (const std::out_of_range& e) {
        fail(env,"java/lang/IndexOutOfBoundsException",e.what());
    } catch (const std::exception& e) {
        fail(env,"java/io/IOException",e.what());
    }
    return nullptr;
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_resetPackages(JNIEnv* env,jclass) {
    try {
        catalog=std::make_unique<t7::Catalog>();
        scripts.reset();
        mapInfo={};
        directorySummary.clear();
        std::lock_guard lock(guard);
        current={};
        geometry={};
    } catch(const std::exception& e) {fail(env,"java/io/IOException",e.what());}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_mountPackage(JNIEnv* env,jclass,jstring name,jint fd) {
    try {
        Utf key(env,name);
        if (!key.text) return;
        if (!catalog) throw std::runtime_error("Select the zone folder first.");
        catalog->mount(key.text,fd);
    } catch(const std::exception& e) {fail(env,"java/io/IOException",e.what());}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_loadShared(JNIEnv* env,jclass,jint core,jint zm) {
    try {
        auto table=std::make_unique<t7::Scripts>();
        table->addShared(core);
        table->addShared(zm);
        scripts=std::move(table);
    } catch(const std::exception& e) {fail(env,"java/io/IOException",e.what());}
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_selectMap(JNIEnv* env,jclass,jstring name,jint fd,jint patch) {
    try {
        Utf key(env,name);
        if (!key.text) return;
        if (!catalog) throw std::runtime_error("Select the zone folder first.");
        auto ff=t7::load(fd);
        if (!ff.summary.starts_with("T7 fastfile")) throw std::runtime_error("Expected a map fastfile.");
        std::string modules="Script patches missing";
        if (patch>=0 && scripts) {
            auto program=scripts->select(key.text,patch);
            modules=std::to_string(program.server.modules)+" server / "+
                    std::to_string(program.client.modules)+" client modules";
        }
        mapInfo=catalog->select(key.text);
        directorySummary=std::string(key.text)+"   /   "+std::to_string(mapInfo.references)+" references\n"+
            std::to_string(mapInfo.missing)+" missing   /   "+std::to_string(mapInfo.images)+" textures\n"+modules;
    } catch(const std::exception& e) {fail(env,"java/io/IOException",e.what());}
}
extern "C" JNIEXPORT jstring JNICALL
Java_dev_local_bo3z_Lab_preview(JNIEnv* env,jclass,jboolean mesh,jint index,jintArray state) {
    try {
        if (!catalog || index<0 || env->GetArrayLength(state)!=2) throw std::runtime_error("Invalid preview request.");
        std::string info=directorySummary+"\n";
        unsigned cursor=index;
        t7::Texture image;
        t7::Mesh model;
        if (mesh) {
            model=catalog->nextMesh(cursor);
            if (model.indices.empty()) throw std::out_of_range("No more supported rigid meshes.");
            info+=std::to_string(model.xyz.size()/3)+" vertices   /   "+
                  std::to_string(model.indices.size()/3)+" triangles";
        } else {
            image=catalog->image(cursor++);
            info+=image.format+"   /   "+std::to_string(image.width)+" x "+std::to_string(image.height);
        }
        jint values[]={static_cast<jint>(cursor-1),static_cast<jint>(mesh?mapInfo.meshes:mapInfo.images)};
        env->SetIntArrayRegion(state,0,2,values);
        {
            std::lock_guard lock(guard);
            current=std::move(image);
            geometry=std::move(model);
        }
        return env->NewStringUTF(info.c_str());
    } catch(const std::out_of_range& e){fail(env,"java/lang/IndexOutOfBoundsException",e.what());}
      catch(const std::exception& e){fail(env,"java/io/IOException",e.what());}
    return nullptr;
}
extern "C" JNIEXPORT jboolean JNICALL
Java_dev_local_bo3z_Lab_hasImage(JNIEnv*,jclass) {
    std::lock_guard lock(guard);
    return !current.rgba.empty();
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_present(JNIEnv* env,jclass,jint w,jint h,jfloat angle) {
    try {
        std::lock_guard lock(guard);
        if (geometry.indices.empty()) t7::draw(current,w,h);
        else t7::drawMesh(geometry,w,h,angle);
    } catch (const std::exception& e) {
        fail(env,"java/lang/IllegalStateException",e.what());
    }
}
extern "C" JNIEXPORT void JNICALL
Java_dev_local_bo3z_Lab_release(JNIEnv*,jclass) {
    catalog.reset();
    scripts.reset();
    std::lock_guard lock(guard);
    current={};
    geometry={};
}
