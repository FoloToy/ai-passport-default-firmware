#include "passport_power.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {int fail,step;char log[80];unsigned used;} fixture_t;
static void log_step(fixture_t *f,char step){assert(f->used+1<sizeof(f->log));f->log[f->used++]=step;f->log[f->used]=0;}
#define STEP(name,ch) static bool name(void *c){fixture_t *f=c;log_step(f,ch);return ++f->step!=f->fail;}
#define ACTION(name,ch) static void name(void *c){log_step(c,ch);}
STEP(wake,'W') STEP(keys,'K') STEP(display,'D') STEP(stop,'S') STEP(panel,'P') STEP(gauge,'G')
STEP(idle,'I')
ACTION(hold,'H') ACTION(enter,'E') ACTION(unhold,'h') ACTION(panel_wake,'p') ACTION(gauge_wake,'g')
ACTION(resume,'s') ACTION(display_resume,'d') ACTION(keys_resume,'k') ACTION(wake_cancel,'w')
int main(void){
    p_power_t p;uint64_t now=UINT64_C(1)<<40;p_power_init(&p,now);
    assert(!p_power_update(&p,now+P_POWER_IDLE_MS-1,false,false));
    assert(p_power_update(&p,now+P_POWER_IDLE_MS,false,false));
    assert(!p_power_update(&p,now+P_POWER_IDLE_MS,true,false));
    assert(!p_power_update(&p,now+2*P_POWER_IDLE_MS,false,true));
    assert(!p_power_update(&p,now+3*P_POWER_IDLE_MS-1,false,false));
    assert(p_power_update(&p,now+3*P_POWER_IDLE_MS,false,false));
    p_power_defer(&p,now+3*P_POWER_IDLE_MS);
    assert(!p_power_update(&p,now+3*P_POWER_IDLE_MS+1,false,false));
    assert(!p_power_input_ready(&p,100,now));assert(!p_power_input_ready(&p,3300,now+10));
    assert(!p_power_input_ready(&p,3300,now+39));assert(!p_power_input_ready(&p,100,now+40));
    assert(!p_power_input_ready(&p,-1,now+45));assert(!p_power_input_ready(&p,3300,now+50));
    assert(p_power_input_ready(&p,3300,now+80));assert(p_power_input_ready(&p,100,now+81));
    p_sleep_ops_t o={wake,keys,display,stop,panel,gauge,idle,hold,enter,unhold,panel_wake,gauge_wake,resume,display_resume,keys_resume,wake_cancel};
    const char *expected[]={"WDSPGKIHEhgpsdkw","Whkw","WDhkw","WDShsdkw","WDSPhpsdkw","WDSPGKIHEhgpsdkw","WDSPGKhgpsdkw","WDSPGKIhgpsdkw"};
    for(int fail=0;fail<=7;fail++){fixture_t f={.fail=fail};p_power_attempt(&o,&f);assert(strcmp(f.log,expected[fail])==0);}
    fixture_t f={0};o.stop=NULL;p_power_attempt(&o,&f);assert(f.used==0);
    puts("power: idle/busy/wake debounce and all shutdown failure/rejection recovery stages passed");return 0;
}
