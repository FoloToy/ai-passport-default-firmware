#include "passport_boot_audio.h"
#include "hr_core.h"

extern const uint8_t p_boot_audio_data[P_BOOT_AUDIO_BYTES];

size_t p_boot_audio_next(p_boot_audio_t *state,int16_t *pcm,size_t capacity) {
    if(!state || !pcm || !capacity || state->sample>=P_BOOT_AUDIO_SAMPLES ||
       state->index<0 || state->index>88 || state->predictor<-32768 || state->predictor>32767)
        return 0;
    size_t count=P_BOOT_AUDIO_SAMPLES-state->sample;
    if(count>capacity)count=capacity;
    if(count>P_BOOT_AUDIO_CHUNK)count=P_BOOT_AUDIO_CHUNK;
    for(size_t i=0;i<count;i++) {
        uint32_t sample=state->sample++;
        unsigned code=(p_boot_audio_data[sample/2]>>((sample%2)*4))&15u;
        pcm[i]=(int16_t)hr_ima_sample(code,&state->predictor,&state->index);
    }
    return count;
}
