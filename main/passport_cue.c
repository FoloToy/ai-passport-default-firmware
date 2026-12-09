#include "passport_cue.h"

/* The C3 has no FPU: soft-float sinf() at these phases costs tens of
 * microseconds, so a float synth renders slower than real time and the audio
 * task (priority 4) starves the main loop that animates the slip. Everything
 * here is integer: a Q15 sine table with linear interpolation, Q32 phase. */
typedef enum { BELL, TONE, WHISTLE } shape_t;
typedef struct { uint16_t at, len; uint8_t shape; uint32_t step, overtone; } note_t;
typedef struct { const note_t *notes; uint8_t count; uint16_t length; } cue_t;
#define STEP(centihz) ((uint32_t)(((uint64_t)(centihz)<<32)/(100u*P_CUE_HZ)))
#define NOTE(at,len,hz,shape) {at,len,shape,STEP((hz)*100u),STEP((hz)*276u)}
/* Times in milliseconds. A falling two-bell "ding-dong" for a drawn slip, a
 * rising pair to confirm a start, and a trilled pea whistle for go / final. */
static const note_t drawn[]={NOTE(0,420,1976,BELL),NOTE(150,520,1319,BELL)};
static const note_t start[]={NOTE(0,160,784,TONE),NOTE(150,320,1047,BELL)};
static const note_t whistle[]={NOTE(0,450,2800,WHISTLE)};
static const note_t final[]={NOTE(0,220,2800,WHISTLE),NOTE(300,560,2800,WHISTLE)};
static const note_t maze_bump[]={NOTE(0,42,660,TONE)};
static const note_t maze_trap[]={NOTE(0,95,440,TONE),NOTE(85,120,247,TONE)};
static const note_t maze_clear[]={NOTE(0,140,784,BELL),NOTE(90,170,988,BELL),NOTE(180,320,1319,BELL)};
static const cue_t cues[P_CUE_COUNT]={
    {0},{drawn,2,670},{start,2,470},{whistle,1,450},{final,2,860},
    {maze_bump,1,42},{maze_trap,2,205},{maze_clear,3,500}
};
#define MS(x) ((unsigned)(x)*(P_CUE_HZ/1000u))
#define QUARTER 0x40000000u
/* The pea rattles pitch (±140 Hz) and loudness 32 times a second. */
#define RATTLE STEP(3200u)
#define RATTLE_DEPTH 45633u /* 140 Hz / (2π·32 Hz) cycles, Q16 */

static const int16_t sine_table[257]={
    0,804,1608,2410,3212,4011,4808,5602,6393,7179,7962,8739,9512,10278,11039,11793,
    12539,13279,14010,14732,15446,16151,16846,17530,18204,18868,19519,20159,20787,21403,22005,22594,
    23170,23731,24279,24811,25329,25832,26319,26790,27245,27683,28105,28510,28898,29268,29621,29956,
    30273,30571,30852,31113,31356,31580,31785,31971,32137,32285,32412,32521,32609,32678,32728,32757,
    32767,32757,32728,32678,32609,32521,32412,32285,32137,31971,31785,31580,31356,31113,30852,30571,
    30273,29956,29621,29268,28898,28510,28105,27683,27245,26790,26319,25832,25329,24811,24279,23731,
    23170,22594,22005,21403,20787,20159,19519,18868,18204,17530,16846,16151,15446,14732,14010,13279,
    12539,11793,11039,10278,9512,8739,7962,7179,6393,5602,4808,4011,3212,2410,1608,804,
    0,-804,-1608,-2410,-3212,-4011,-4808,-5602,-6393,-7179,-7962,-8739,-9512,-10278,-11039,-11793,
    -12539,-13279,-14010,-14732,-15446,-16151,-16846,-17530,-18204,-18868,-19519,-20159,-20787,-21403,-22005,-22594,
    -23170,-23731,-24279,-24811,-25329,-25832,-26319,-26790,-27245,-27683,-28105,-28510,-28898,-29268,-29621,-29956,
    -30273,-30571,-30852,-31113,-31356,-31580,-31785,-31971,-32137,-32285,-32412,-32521,-32609,-32678,-32728,-32757,
    -32767,-32757,-32728,-32678,-32609,-32521,-32412,-32285,-32137,-31971,-31785,-31580,-31356,-31113,-30852,-30571,
    -30273,-29956,-29621,-29268,-28898,-28510,-28105,-27683,-27245,-26790,-26319,-25832,-25329,-24811,-24279,-23731,
    -23170,-22594,-22005,-21403,-20787,-20159,-19519,-18868,-18204,-17530,-16846,-16151,-15446,-14732,-14010,-13279,
    -12539,-11793,-11039,-10278,-9512,-8739,-7962,-7179,-6393,-5602,-4808,-4011,-3212,-2410,-1608,-804,
    0
};

/* phase: Q32 fraction of a cycle. Returns Q15. */
static int32_t sine(uint32_t phase) {
    uint32_t index=phase>>24;
    int32_t from=sine_table[index],to=sine_table[index+1],fraction=(int32_t)((phase>>8)&0xFFFFu);
    return from+(((to-from)*fraction)>>16);
}

unsigned p_cue_samples(p_cue_t cue) { return (unsigned)cue<P_CUE_COUNT ? MS(cues[cue].length) : 0; }

/* i: sample within the note, length: note samples. Returns Q15. */
static int32_t voice(const note_t *n,uint32_t i,uint32_t length) {
    if(n->shape==BELL) {
        int32_t decay=(int32_t)(((length-i)<<15)/length),env=(decay*decay)>>15;
        if(i<MS(3))env=env*(int32_t)i/(int32_t)MS(3);
        int32_t mix=(26214*sine(n->step*i)+((6554*decay)>>15)*sine(n->overtone*i))>>15;
        return (env*mix)>>15;
    }
    int32_t env=32768;
    if(i<MS(10))env=env*(int32_t)i/(int32_t)MS(10);
    uint32_t rest=length-i;
    if(rest<MS(35))env=env*(int32_t)rest/(int32_t)MS(35);
    if(n->shape==TONE)return (env*sine(n->step*i))>>15;
    uint32_t rattle=RATTLE*i;
    uint32_t bend=RATTLE_DEPTH*(uint32_t)(32768-sine(rattle+QUARTER))*2u;
    int32_t loudness=24576+((8192*sine(rattle))>>15);
    return (((env*loudness)>>15)*sine(n->step*i+bend))>>15;
}

unsigned p_cue_render(p_cue_t cue,unsigned offset,int16_t *out,unsigned count) {
    unsigned total=p_cue_samples(cue);
    if(!out || offset>=total)return 0;
    if(count>total-offset)count=total-offset;
    const cue_t *c=&cues[cue];
    for(unsigned i=0;i<count;i++) {
        unsigned at=offset+i;int32_t sum=0;
        for(unsigned k=0;k<c->count;k++) {
            unsigned begin=MS(c->notes[k].at),length=MS(c->notes[k].len);
            if(at>=begin && at<begin+length)sum+=voice(&c->notes[k],at-begin,length);
        }
        /* Same 3.5 dB DAC headroom as the bell chime at 100 % volume. */
        int32_t value=(sum*14000)>>15;
        out[i]=(int16_t)(value>21500 ? 21500 : value<-21500 ? -21500 : value);
    }
    return count;
}
