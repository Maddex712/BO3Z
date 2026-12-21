#include "zone.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace t7 {
namespace {
struct Pass {
    GLuint program=glCreateProgram(), texture=0;
    ~Pass() {
        glUseProgram(0);
        glDeleteProgram(program);
        glDeleteTextures(1,&texture);
    }
    void attach(GLenum type,const char* code) {
        GLuint shader=glCreateShader(type);
        glShaderSource(shader,1,&code,nullptr);
        glCompileShader(shader);
        GLint ok=0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if (ok) glAttachShader(program,shader);
        glDeleteShader(shader);
        if (!ok) throw std::runtime_error("Texture shader failed to compile.");
    }
};
}
// One-shot presentation for the asset bring-up screen. Context belongs to the caller.
void draw(const Texture& image,int width,int height) {
    glClearColor(0.035f,0.043f,0.055f,1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (image.rgba.empty() || width<=0 || height<=0) return;
    Pass pass;
    pass.attach(GL_VERTEX_SHADER,R"(#version 300 es
        out highp vec2 uv;
        void main() {
            vec2 q=vec2(gl_VertexID & 1, gl_VertexID >> 1);
            uv=vec2(q.x,1.0-q.y);
            gl_Position=vec4(q*2.0-1.0,0,1);
        })");
    pass.attach(GL_FRAGMENT_SHADER,R"(#version 300 es
        precision highp float;
        in vec2 uv;
        uniform sampler2D source;
        out vec4 pixel;
        void main() { pixel=texture(source,uv); })");
    glLinkProgram(pass.program);
    GLint ok=0;
    glGetProgramiv(pass.program,GL_LINK_STATUS,&ok);
    if (!ok) throw std::runtime_error("Texture shader failed to link.");
    glUseProgram(pass.program);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&pass.texture);
    glBindTexture(GL_TEXTURE_2D,pass.texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image.width,image.height,0,GL_RGBA,
                 GL_UNSIGNED_BYTE,image.rgba.data());
    const double scale=std::min(double(width)/image.width,double(height)/image.height);
    int w=std::max(1,int(image.width*scale)), h=std::max(1,int(image.height*scale));
    glViewport((width-w)/2,(height-h)/2,w,h);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("OpenGL texture upload or draw failed.");
}

// The preview uses the T7 local Z-up basis. Keep the mesh at its own aspect
// ratio, center its bounding box, then rotate about the vertical axis.
void drawMesh(const Mesh& mesh,int width,int height,float angle) {
    if (width<=0 || height<=0 || mesh.indices.empty()) return;
    float lo[3]={1e6f,1e6f,1e6f},hi[3]={-1e6f,-1e6f,-1e6f};
    for (size_t i=0;i<mesh.xyz.size();i++) {
        lo[i%3]=std::min(lo[i%3],mesh.xyz[i]);
        hi[i%3]=std::max(hi[i%3],mesh.xyz[i]);
    }
    float radius=std::hypot(hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2])*0.5f;
    if (!(radius>1e-6f)) throw std::runtime_error("Empty mesh bounds.");
    Pass pass;
    pass.attach(GL_VERTEX_SHADER,R"(#version 300 es
        layout(location=0) in vec3 position;
        uniform vec3 center;
        uniform vec3 scale;
        uniform vec2 rotation;
        out highp vec3 local;
        void main() {
            vec3 p=position-center;
            float x=dot(p.xy,rotation);
            float y=dot(p.xy,vec2(-rotation.y,rotation.x));
            local=vec3(x,p.z*0.94+y*0.342,y*0.94-p.z*0.342);
            gl_Position=vec4(local*scale,1);
        })");
    pass.attach(GL_FRAGMENT_SHADER,R"(#version 300 es
        precision highp float;
        in vec3 local;
        out vec4 pixel;
        void main() {
            vec3 n=normalize(cross(dFdx(local),dFdy(local)));
            float light=0.28+0.72*max(0.0,dot(n,normalize(vec3(-0.45,0.72,0.60))));
            pixel=vec4(vec3(0.89,0.78,0.61)*light,1.0);
        })");
    glLinkProgram(pass.program);
    GLint ok=0;
    glGetProgramiv(pass.program,GL_LINK_STATUS,&ok);
    if (!ok) throw std::runtime_error("Mesh shader failed to link.");
    glUseProgram(pass.program);
    glUniform3f(glGetUniformLocation(pass.program,"center"),(hi[0]+lo[0])/2,(hi[1]+lo[1])/2,(hi[2]+lo[2])/2);
    float scale=0.94f/radius;
    float span=std::min(width,height)*scale;
    glUniform3f(glGetUniformLocation(pass.program,"scale"),span/width,span/height,scale);
    glUniform2f(glGetUniformLocation(pass.program,"rotation"),std::cos(angle),std::sin(angle));
    glViewport(0,0,width,height);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.035f,0.043f,0.055f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    GLuint vao=0, buffers[2]{};
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenBuffers(2,buffers);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,mesh.xyz.size()*sizeof(float),mesh.xyz.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,nullptr);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,mesh.indices.size()*sizeof(uint16_t),mesh.indices.data(),GL_STATIC_DRAW);
    glDrawElements(GL_TRIANGLES,mesh.indices.size(),GL_UNSIGNED_SHORT,nullptr);
    glBindVertexArray(0);
    glDeleteVertexArrays(1,&vao);
    glDeleteBuffers(2,buffers);
    glDisable(GL_DEPTH_TEST);
    if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("OpenGL mesh draw failed.");
}
}
