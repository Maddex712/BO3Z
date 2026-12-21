#pragma once
#include "solo.h"
#include <GLES3/gl3.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cmath>
#include <stdexcept>

enum class Screen { ready,playing,paused,dead };
class Hud {
    struct Glyph { float x,y,w,h,left,top,advance; };
    struct Point { float x,y,u,v,r,g,b,a; };
    Glyph glyph[128]{};
    std::vector<Point> data;
    GLuint vao{},vbo{},atlas{},program{};
    float width=1280,height=720;
    static constexpr unsigned cream=0xffebc6,red=0xfa533e,gold=0xf9b956;
    void quad(float x,float y,float w,float h,unsigned rgb,float alpha,
              float u=0,float v=0,float du=0,float dv=0,float shear=0,float end=-1) {
        auto add=[&](int i,int j) {
            float a=end<0?alpha:(j?end:alpha);
            data.push_back({2*(x+w*i+shear*j)/width-1,1-2*(y+h*j)/height,(u+i*du+.5f)/1024,(v+j*dv+.5f)/1024,
                ((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,a});
        };
        add(0,0);add(0,1);add(1,1);add(0,0);add(1,1);add(1,0);
    }
    void text(std::string s,float x,float y,float size,unsigned color=cream,float align=0,float alpha=1) {
        float scale=size/64;
        for(unsigned char c:s)x-=align*(glyph[c].advance*scale+size*.045f);
        for(unsigned char c:s) {
            auto g=glyph[c];
            if(g.w)for(int i=1;i>=0;--i)
                quad(x+g.left*scale+i,y-g.top*scale+2*i,g.w*scale,g.h*scale,
                     i?0:color,i?.8f*alpha:alpha,g.x,g.y,g.w,g.h);
            x+=g.advance*scale+size*.045f;
        }
    }
public:
    t7::Actors& actors;
    Hud(const t7::Retail& assets,t7::Actors& model):actors(model) {
        FT_Library lib;
        if(FT_Init_FreeType(&lib)) throw std::runtime_error("FreeType unavailable");
        FT_Face face=nullptr;
        if(FT_New_Memory_Face(lib,assets.font.data(),assets.font.size(),0,&face)) {
            FT_Done_FreeType(lib);throw std::runtime_error("Cannot open Steam typeface");
        }
        FT_Set_Pixel_Sizes(face,0,64);
        std::vector<unsigned char> pixels(1024*1024);
        for(int j=0;j<4;++j)for(int i=0;i<4;++i)pixels[j*1024+i]=255;
        int x=6,y=1,line=0;
        for(int i=32;i<127;++i) {
            if(FT_Load_Char(face,i,FT_LOAD_RENDER))continue;
            auto g=face->glyph;
            int w=g->bitmap.width,h=g->bitmap.rows;
            if(x+w>=1024){x=1;y+=line+4;line=0;}
            if(y+h>=1024) throw std::runtime_error("Font atlas full");
            line=std::max(h,line);
            for(int k=0;k<h;++k)std::copy_n(g->bitmap.buffer+k*g->bitmap.pitch,w,pixels.begin()+(y+k)*1024+x);
            glyph[i]={float(x),float(y),float(w),float(h),float(g->bitmap_left),float(g->bitmap_top),g->advance.x/64.f};
            x+=w+4;
        }
        FT_Done_Face(face);FT_Done_FreeType(lib);
        program=t7::sceneProgram(R"(#version 300 es
layout(location=0) in vec4 pt;
layout(location=1) in vec4 rgba;
out vec2 uv;
out vec4 tint;
void main(){gl_Position=vec4(pt.xy,0.,1.);uv=pt.zw;tint=rgba;})",
R"(#version 300 es
precision highp float;
in vec2 uv;
in vec4 tint;
uniform sampler2D atlas;
out vec4 col;
void main(){col=vec4(tint.rgb,tint.a*texture(atlas,uv).r);})");
        glGenTextures(1,&atlas);glBindTexture(GL_TEXTURE_2D,atlas);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,1024,1024,0,GL_RED,GL_UNSIGNED_BYTE,pixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);
        glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(Point),nullptr);
        glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(Point),(void*)offsetof(Point,r));
        glBindVertexArray(0);
    }
    ~Hud(){glDeleteTextures(1,&atlas);glDeleteProgram(program);glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);}
    void draw(const t7::Solo& s,Screen mode,int w,int h) {
        using namespace std;
        data.clear();
        float unit=min(w/1100.f,h/720.f);
        width=w/unit;height=h/unit;
        float x=width/2,y=height/2;
        if(mode!=Screen::playing) {
            bool lost=mode==Screen::dead,ready=mode==Screen::ready;
            quad(0,0,width,height,0x070b12,.53f);
            quad(0,y-178,width,356,0x101217,.74f);
            text("Z O M B I E S     /     S O L O",x,y-113,20,gold,.5f);
            text(ready?"SHADOWS OF EVIL":lost?"GAME OVER":"PAUSED",x,y-30,78,cream,.5f);
            quad(x-32,y-8,64,3,red,1);
            if(!lost) {
                text("WASD   Move       SHIFT   Sprint       SPACE   Jump       V   Melee",x,y+37,22,cream,.5f);
                text("LMB   Fire       RMB   Aim       R   Reload       B   Ammo       E   Buy / open       Q   Switch",x,y+70,22,cream,.5f);
            } else text("ROUND  "+to_string(s.round)+"      /      "+to_string(s.kills)+" KILLS      /      "+to_string(s.points)+" POINTS",
                        x,y+53,28,cream,.5f);
            text(ready?"CLICK TO START":lost?"ENTER TO PLAY AGAIN":"CLICK TO RESUME",x,y+135,32,gold,.5f);
            if(ready || lost)text(string("LEFT / RIGHT    ")+s.districts[s.district]+
                (s.district?"    PRACTICE":""),x,height-70,22,gold,.5f);
            text("TAB   Explore map        ESC   Exit",x,height-36,20,cream,.5f);
        } else {
            float damage=max(s.hurt, max(0,60-s.health)*.008f);
            quad(0,0,width,165,0x940c07,damage,0,0,0,0,0,0);
            quad(0,height,width,-165,0x940c07,damage,0,0,0,0,0,0);
            quad(0,height,width,-146,0x06050a,.63f,0,0,0,0,0,0);
            actors.panels(s,w,h);
            text(to_string(s.points),142,height-58,35,gold);
            quad(122,height-43,130,7,0x201a1b,.8f);
            quad(122,height-43,1.3f*s.health,7,s.health<40?red:cream,1);
            if(s.beast) {
                text("BEAST   "+to_string(int(ceil(s.scripts.mana*s.beastTime))),width-40,height-76,29,0xe2b7ff,1);
                quad(width-240,height-60,200,7,0x211628,1);
                quad(width-240,height-60,200*s.scripts.mana,7,0xc286ff,1);
                text("E   RETURN",width-40,height-25,19,cream,1);
            } else {
                text(s.burst?"RK5":"BLOODHOUND",width-40,height-91,19,gold,1);
                text(to_string(s.mag),width-107,height-33,61,s.mag<=2?red:cream,1);
                text("/  "+to_string(s.reserve),width-40,height-35,27,cream,1);
            }
            if(s.hasKey)text("SUMMONING KEY",122,height-153,18,gold,0);
            if(s.hasPen)text("FOUNTAIN PEN",122,height-178,18,gold,0);
            int worms=int(s.hasWorm)+int(s.hasDetectiveWorm);
            if(worms)text(worms==2?"GATEWORM  x2":"GATEWORM",122,height-178-(s.hasPen?25:0),18,gold,0);
            if(s.hasBadge)text("DETECTIVE BADGE",122,height-203,18,gold,0);
            auto& ritual=s.scripts.currentRitual();
            if(ritual.active || ritual.outcomePC)
                text(!ritual.active?(ritual.complete?"RITUAL COMPLETE":"RITUAL FAILED"):
                     !s.inRitualRoom()?"RETURN TO THE RITUAL    "+to_string(max(1,int(ceil(ritual.grace)))):
                     "DEFEND THE RITUAL    "+to_string(int(ritual.progress))+"%",x,110,23,gold,.5f);

            if(s.announcement>0 || s.nextRound>0)
                text(s.nextRound>0?"ROUND CLEAR":"ROUND  "+to_string(s.round),x,85,35,cream,.5f,
                     min(1.f,max(s.announcement,s.nextRound)*2));
            if(s.pickupMessage>0)text(s.pickupNames[s.pickupId],x,136,32,gold,.5f,min(1.f,s.pickupMessage*2));
            if(s.doublePoints>0)text("DOUBLE POINTS    "+to_string(int(ceil(s.doublePoints))),x,height-67,22,gold,.5f);
            if(s.instaKill>0)text("INSTA-KILL    "+to_string(int(ceil(s.instaKill))),x,height-38,22,gold,.5f);
            if(s.quickRevive)text("QUICK REVIVE",122,height-128,18,0x83dcff,0);
            if(s.recovery>0)text("REVIVING   "+to_string(int(ceil(s.recovery))),x,y+116,24,cream,.5f);
            else if(s.nearBadge())text(s.beast?"V   SMASH CRATE":"E   TAKE DETECTIVE BADGE",x,y+116,24,gold,.5f);
            else if(s.nearPen())text("E   TAKE FOUNTAIN PEN",x,y+116,24,gold,.5f);
            else if(int action=s.tableAction())text(action==11?"E   PLACE DETECTIVE BADGE":
                    action==6?"E   PLACE FOUNTAIN PEN":action==7?"E   BEGIN RITUAL":
                    action==8?"E   TAKE GATEWORM":"SUMMONING KEY REQUIRED",x,y+116,24,gold,.5f);
            else if(s.shockTarget()>=0)text("LEFT CLICK   SHOCK",x,y+116,24,0xe2b7ff,.5f);
            else if(s.hookTarget()>=0)text("RIGHT CLICK   GRAPPLE",x,y+116,24,0xe2b7ff,.5f);
            else if(s.nearKey())text(s.beast?"V   SMASH CRATE":"E   TAKE SUMMONING KEY",x,y+116,24,gold,.5f);
            else if(s.basin()>=0)text("E   BECOME THE BEAST   /   "+to_string(s.scripts.beastCharges),x,y+116,24,0xe2b7ff,.5f);
            else if(!s.beast) {
            if(auto door=s.atGate())text("E   OPEN GATE  /  "+to_string(door->cost),x,y+116,24,gold,.5f);
            else if(s.atRevive())text(s.revivePowered()?"E   QUICK REVIVE  /  "+to_string(s.scripts.revivePrice):
                                       "QUICK REVIVE NEEDS POWER",x,y+116,24,gold,.5f);
            else if(s.atWall())text(s.ownsBurst?"E   RK5 AMMO  /  250":"E   BUY RK5  /  500",x,y+116,24,gold,.5f);
            }
            if(s.reload>0) {
                quad(x-48,y+72,96,4,0,.64f);
                quad(x-48,y+72,96*(1-s.reload/1.65f),4,gold,1);
            } else if(!s.beast && !s.mag && !s.reserve)
                text(s.points>=500?"B   BUY AMMO  /  500":"V   MELEE",x,y+83,22,gold,.5f);
            float spread=7+6*s.pace+s.kick*80;
            if(!s.recovery && s.aim<.9f)for(float sign:{-1.f,1.f}){
                quad(x-1,y+spread*sign,2,7*sign,cream,.92f);
                quad(x+spread*sign,y-1,7*sign,2,cream,.92f);
            }
            if(!s.recovery)quad(x-1.5f,y-1.5f,3,3,cream,1);
            if(s.hit>0)for(int j:{-1,1})for(int i:{-1,1})
                quad(x+5*i-1,y+j*5,2.5f,j*8,s.lethal?red:cream,1,0,0,0,0,i*8);
            if(s.lethal && s.hit>0 && s.headshot)text("HEADSHOT",x,y-40,18,gold,.5f);
        }
        glUseProgram(program);glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,data.size()*sizeof(Point),data.data(),GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,atlas);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES,0,data.size());
        glDisable(GL_BLEND);glBindVertexArray(0);glBindTexture(GL_TEXTURE_2D,0);glUseProgram(0);
        if(glGetError())throw runtime_error("HUD draw failed");
    }
};
