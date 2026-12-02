#include "passport_power.h"
#include <string.h>
void p_power_init(p_power_t *p,uint64_t now) {memset(p,0,sizeof(*p));p->idle_at=now;}
void p_power_defer(p_power_t *p,uint64_t now) {p->idle_at=now;}
bool p_power_update(p_power_t *p,uint64_t now,bool activity,bool busy) {
    if(activity||busy||now<p->idle_at)p->idle_at=now;
    return !busy&&now>=p->idle_at&&now-p->idle_at>=P_POWER_IDLE_MS;
}
bool p_power_input_ready(p_power_t *p,int mv,uint64_t now) {
    if(p->armed)return true;
    if(mv<1900){p->neutral=false;return false;}
    if(!p->neutral||now<p->neutral_at){p->neutral=true;p->neutral_at=now;}
    if(now-p->neutral_at>=30)p->armed=true;
    return p->armed;
}
void p_power_attempt(const p_sleep_ops_t *o,void *c) {
    if(!o||!o->wake||!o->keys||!o->display||!o->stop||!o->panel||!o->gauge||!o->idle||
       !o->hold||!o->enter||!o->unhold||!o->panel_wake||!o->gauge_wake||
       !o->resume||!o->display_resume||!o->keys_resume||!o->wake_cancel)return;
    bool display=false,stopped=false,panel=false,gauge=false;
    if(!o->wake(c))goto recover;
    if(!o->display(c))goto recover;
    display=true;stopped=true;
    if(!o->stop(c))goto recover;
    panel=true;
    if(!o->panel(c))goto recover;
    gauge=true;
    (void)o->gauge(c); /* An absent gauge must not prevent safe MCU sleep. */
    /* Keep ADC polling live through slow shutdown. Keys quiesce at the final
       boundary; queued activity, even a completed tap, cancels this attempt. */
    if(!o->keys(c)||!o->idle(c))goto recover;
    o->hold(c);o->enter(c);
recover:
    o->unhold(c);
    if(gauge)o->gauge_wake(c);
    if(panel)o->panel_wake(c);
    if(stopped)o->resume(c);
    if(display)o->display_resume(c);
    o->keys_resume(c);o->wake_cancel(c);
}
