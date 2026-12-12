#include "passport_cue.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    assert(!p_cue_samples(P_CUE_NONE) && !p_cue_samples(P_CUE_COUNT));
    int16_t chunk[320];
    assert(!p_cue_render(P_CUE_NONE,0,chunk,320));
    for(p_cue_t cue=P_CUE_DRAWN;cue<P_CUE_COUNT;cue++) {
        unsigned total=p_cue_samples(cue);
        unsigned min_samples=(cue>=P_CUE_MAZE_BUMP)?(P_CUE_HZ/25):(P_CUE_HZ*4/10);
        assert(total>=min_samples && total<=P_CUE_HZ);
        int16_t *whole=malloc(total*sizeof *whole);
        assert(whole && p_cue_render(cue,0,whole,total+50)==total);
        int peak=0;
        for(unsigned i=0;i<total;i++)if(abs(whole[i])>peak)peak=abs(whole[i]);
        /* Audible, yet within the bell chime's DAC headroom. */
        assert(peak>8000 && peak<=21500);
        assert(abs(whole[0])<2000 && abs(whole[total-1])<2000);
        unsigned offset=0,got;
        while((got=p_cue_render(cue,offset,chunk,320))) {
            assert(!memcmp(chunk,whole+offset,got*sizeof *chunk));offset+=got;
        }
        assert(offset==total && !p_cue_render(cue,total,chunk,320));
        printf("cue %u: %u ms, peak %d\n",(unsigned)cue,total/16,peak);
        free(whole);
    }
    puts("synthesized cues: bounded, click-free edges, chunk-exact");
}
