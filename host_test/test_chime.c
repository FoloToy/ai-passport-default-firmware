#include "passport_chime.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char **argv) {
    int16_t *all=calloc(P_CHIME_SAMPLES+100,sizeof(int16_t));assert(all);
    p_chime_samples(0,all,P_CHIME_SAMPLES+100);
    uint32_t fnv=2166136261u;
    for(unsigned i=0;i<P_CHIME_SAMPLES;i++){uint16_t v=(uint16_t)all[i];fnv=(fnv^(v&255))*16777619u;fnv=(fnv^(v>>8))*16777619u;}
    assert(fnv==UINT32_C(0x9b8535bf)); /* Original shipped PCM, before storage optimization. */
    int peak=0;unsigned voiced=0;
    for(unsigned i=0;i<P_CHIME_SAMPLES;i++){
        int x=abs(all[i]);if(x>peak)peak=x;if(x>50)voiced++;
    }
    assert(voiced>10000);assert(peak>1000&&peak<12000);assert(all[0]==0);
    for(unsigned i=P_CHIME_SAMPLES;i<P_CHIME_SAMPLES+100;i++)assert(all[i]==0);
    for(unsigned o=0;o<P_CHIME_SAMPLES;o+=317){
        int16_t part[317];p_chime_samples(o,part,317);
        for(unsigned i=0;i<317&&o+i<P_CHIME_SAMPLES;i++)assert(part[i]==all[o+i]);
    }
    for(unsigned off=0;off<P_CHIME_SAMPLES+100;off+=63){
        int16_t part[129];p_chime_samples(off,part,129);
        for(unsigned i=0;i<129;i++)assert(part[i]==(off+i<P_CHIME_SAMPLES?all[off+i]:0));
    }
    int16_t beyond[3]={1,2,3};p_chime_samples(UINT32_MAX,beyond,3);assert(!beyond[0]&&!beyond[1]&&!beyond[2]);
    if(argc==2){FILE *f=fopen(argv[1],"wb");assert(f);assert(fwrite(all,2,P_CHIME_SAMPLES,f)==P_CHIME_SAMPLES);fclose(f);}
    printf("Chime: 1.4 seconds, peak=%d, voiced=%u, chunk continuity passed.\n",peak,voiced);
    free(all);return 0;
}
