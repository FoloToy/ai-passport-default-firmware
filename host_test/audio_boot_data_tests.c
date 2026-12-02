#include "passport_boot_audio.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint32_t hash=2166136261u;
static void sample_hash(int16_t value) {
    hash=(hash^(uint8_t)value)*16777619u;
    hash=(hash^(uint8_t)((uint16_t)value>>8))*16777619u;
}
int main(void) {
    p_boot_audio_t state={0};int16_t pcm[320];size_t total=0,count;
    const size_t chunks[]={1,7,319,320,999};
    for(unsigned i=0;(count=p_boot_audio_next(&state,pcm,chunks[i%5]))>0;i++) {
        assert(count<=320);for(size_t j=0;j<count;j++)sample_hash(pcm[j]);total+=count;
    }
    assert(total==50502 && hash==0x86fc8962u);
    assert(state.sample==50502 && !p_boot_audio_next(&state,pcm,320));
    p_boot_audio_t restart={0};int16_t first[12];const int16_t expected[12]={0,0,0,0,0,0,0,0,0,0,0,0};
    assert(p_boot_audio_next(&restart,first,12)==12 && !memcmp(first,expected,sizeof first));
    assert(!p_boot_audio_next(NULL,pcm,320));assert(!p_boot_audio_next(&restart,NULL,320));
    assert(!p_boot_audio_next(&restart,pcm,0));
    restart.index=89;assert(!p_boot_audio_next(&restart,pcm,320));
    puts("boot audio exact reference decode/chunk boundaries/restart/bounds PASS");return 0;
}
