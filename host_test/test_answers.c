#include "passport_answers.h"
#include <assert.h>
#include <stdio.h>
#include <math.h>
int main(void) {
    p_motion_filter_t motion={0};p_fortune_t fortune={.count=384};
    p_fortune_reset(&fortune,true);
    const float rest[]={0,0,1},still[]={0,0,0},swing[]={220,0,0},lift[]={0,0,1.6f};
    uint32_t t=0;
    for(;t<1000;t+=20){p_motion_event_t e=p_motion_sample(&motion,t,rest,still);assert(!e.shake_ms&&!e.lifted);}
    unsigned lifted=0;
    for(unsigned i=0;i<51;i++,t+=20){
        p_motion_event_t e=p_motion_sample(&motion,t,lift,swing);
        lifted+=e.lifted;assert(!p_fortune_advance(&fortune,e.shake_ms,0));
    }
    assert(fortune.progress_ms==1000&&lifted==1);
    for(unsigned i=0;i<200;i++,t+=20){p_motion_event_t e=p_motion_sample(&motion,t,rest,still);p_fortune_advance(&fortune,e.shake_ms,0);}
    assert(fortune.progress_ms==1000);
    t+=700;assert(!p_motion_sample(&motion,t,lift,swing).shake_ms);
    for(unsigned i=0;i<50;i++){t+=20;p_motion_event_t e=p_motion_sample(&motion,t,lift,swing);p_fortune_advance(&fortune,e.shake_ms,0);}
    assert(!fortune.drawn&&!fortune.revealed&&fortune.progress_ms==1980);
    assert(!p_fortune_advance(&fortune,P_FORTUNE_TARGET_MS-2000,UINT32_MAX)&&!fortune.drawn);
    /* Completing the shake draws a slip once; opening it is a separate, later step. */
    assert(p_fortune_advance(&fortune,20,UINT32_MAX)&&fortune.index==114&&fortune.drawn&&!fortune.revealed);
    assert(!p_fortune_advance(&fortune,20,0)&&fortune.index==114);
    p_fortune_reveal(&fortune);assert(fortune.revealed);
    p_fortune_reset(&fortune,false);assert(!fortune.drawn&&!fortune.revealed);p_fortune_reveal(&fortune);assert(!fortune.revealed);
    for(unsigned i=0;i<1150;i++) {
        p_fortune_reset(&fortune,true);assert(p_fortune_advance(&fortune,P_FORTUNE_TARGET_MS,i*2654435761u));assert(fortune.index<115);
    }
    for(unsigned i=0;i<384;i++){
        p_fortune_t fresh={.count=384};
        assert(p_fortune_advance(&fresh,P_FORTUNE_TARGET_MS,(uint32_t)((((uint64_t)i<<32)+383)/384)));
        assert(fresh.index==i);
    }
    puts("stationary, pause, disconnect gap, lift, curated and full catalog passed");
}
