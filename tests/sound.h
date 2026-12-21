#pragma once
#include "solo.h"
#include <SDL2/SDL_mixer.h>
#include <unistd.h>
#include <stdexcept>

class Sound {
    std::vector<std::unique_ptr<Mix_Chunk,decltype(&Mix_FreeChunk)>> clips;
    bool opened=false;
    t7::Cue active=t7::Cue::count;
public:
    Sound(bool enable,int fd,int level) {
        if(!enable)return;
        if(SDL_InitSubSystem(SDL_INIT_AUDIO) || Mix_OpenAudio(48000,AUDIO_S16SYS,2,1024)) {
            SDL_Log("Audio unavailable: %s",SDL_GetError());
            return;
        }
        opened=true;
        Mix_ReserveChannels(2);
        int count=0;
        for(auto& sample:t7::samples(fd,level)){
            Mix_Chunk* clip=nullptr;
            if(sample.length){
                t7::Bytes bytes(sample.length);
                if(pread(sample.level?level:fd,bytes.data(),bytes.size(),sample.offset)!=ssize_t(bytes.size()))
                    throw std::runtime_error("Short bank read");
                clip=Mix_LoadWAV_RW(SDL_RWFromConstMem(bytes.data(),bytes.size()),1);
                if(!clip)throw std::runtime_error(Mix_GetError());
                Mix_VolumeChunk(clip,64);
                count++;
            }
            clips.emplace_back(clip,Mix_FreeChunk);
        }
        SDL_Log("Decoded %d Steam sound clips",count);
    }
    ~Sound(){if(opened){Mix_HaltChannel(-1);clips.clear();Mix_CloseAudio();}}
    void ambience(float gain,t7::Cue loop=t7::Cue::count) {
        if(!opened)return;
        if(loop!=active) {
            Mix_HaltChannel(1);
            if(loop!=t7::Cue::count) {
                Mix_Volume(1,64);
                Mix_PlayChannel(1,clips.at(size_t(loop)).get(),-1);
            }
            active=loop;
        }
        int volume=int(gain*42);
        if(!volume) {
            if(Mix_Playing(0))Mix_HaltChannel(0);
            return;
        }
        Mix_Volume(0,volume);
        if(!Mix_Playing(0)) {
            auto* clip=clips.at(size_t(t7::Cue::machineLoop)).get();
            if(clip)Mix_PlayChannel(0,clip,-1);
        }
    }
    void play(t7::Solo& game) {
        ambience(game.transformerVolume(),game.ritualLoopSound());
        if(opened)for(auto cue:game.sounds) {
            auto* clip=clips.at(size_t(cue)).get();
            if(clip)Mix_PlayChannel(-1,clip,0);
        }
        game.sounds.clear();
    }
};
