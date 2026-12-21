#pragma once
#include "solo.h"
#include <SDL2/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>

// Local procedural sounds. No sound bank, music or voice data is bundled.
class Sound {
    struct Voice {t7::Cue cue{};int sample=0;bool active=false;};
    SDL_AudioDeviceID device=0;
    std::array<Voice,16> channels{};
    unsigned next=0;
    uint32_t seed=501;
    float tone(Voice& v) {
        using namespace std;
        using enum t7::Cue;
        float t=v.sample++/48000.f;
        seed=1664525u*seed+1013904223u;
        float n=(seed>>8)/8388608.f-1;
        auto ring=[&](float freq){return sin(6.2831853f*t*freq);};
        auto click=[&](float delay){return t>=delay?exp(-55.f*(t-delay))*n:0.f;};
        if(t>1.3f)v.active=false;
        switch(v.cue) {
            case shot:return .56f*exp(-13*t)*n+.4f*ring(128-45*t)*exp(-15*t)+.16f*click(.135f);
            case empty:return .24f*click(0);
            case load:return .2f*(click(0)+click(.31f)+click(.83f)+click(.94f)+click(1.24f));
            case hit:return .23f*click(0)+.11f*ring(1250)*exp(-32*t);
            case kill:return (.16f*ring(1550)+.22f*ring(730)+.17f*n)*exp(-20*t);
            case hurt:return (.33f*ring(72)+.21f*n)*exp(-10*t);
            case swing:return n*.12f*exp(-130*(t-.18f)*(t-.18f));
            case round:return (.10f*ring(110)+.055f*ring(164)+.03f*ring(221))*exp(-3*t);
            case death:return .2f*(ring(95-20*t)+ring(72-13*t))*exp(-2*t);
            case growl:return .042f*(ring(71+3*ring(1))+ring(145+1.8f*ring(2))+n*.26f)*sin(2.41f*t);
            case buy:return .13f*(ring(784)+ring(1047))*exp(-9*t);
        }
        return 0;
    }
    static void mix(void* userdata,Uint8* bytes,int size) {
        auto& audio=*static_cast<Sound*>(userdata);
        auto out=reinterpret_cast<float*>(bytes);
        for(int i=0;i<size/4;++i) {
            float sample=0;
            for(auto& c:audio.channels)if(c.active)sample+=audio.tone(c);
            out[i]=std::clamp(sample,-.85f,.85f);
        }
    }
public:
    explicit Sound(bool enable) {
        if(!enable)return;
        SDL_AudioSpec spec{};
        spec.freq=48000;spec.format=AUDIO_F32SYS;spec.channels=1;spec.samples=512;
        spec.callback=mix;spec.userdata=this;
        if(!SDL_InitSubSystem(SDL_INIT_AUDIO))device=SDL_OpenAudioDevice(nullptr,0,&spec,nullptr,0);
        if(device) SDL_PauseAudioDevice(device,0);
        else std::fprintf(stderr,"No audio output: %s\n",SDL_GetError());
    }
    ~Sound(){if(device)SDL_CloseAudioDevice(device);}
    void play(t7::Solo& game) {
        if(device && !game.sounds.empty()) {
            SDL_LockAudioDevice(device);
            for(auto cue:game.sounds)channels[next++%channels.size()]={cue,0,true};
            SDL_UnlockAudioDevice(device);
        }
        game.sounds.clear();
    }
};
