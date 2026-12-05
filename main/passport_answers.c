#include "passport_answers.h"

void p_fortune_reset(p_fortune_t *f,bool tutorial) {
    f->progress_ms=0;
    f->revealed=false;
    f->drawn=false;
    f->tutorial=tutorial;
}
static bool recent(const p_fortune_t *f,unsigned i,unsigned pool) {
    unsigned keep=f->history_size;
    if (keep>=pool) keep=pool-1;
    for (unsigned j=0;j<keep;j++) {
        unsigned slot=(f->history_next+P_FORTUNE_RECENT-1-j)%P_FORTUNE_RECENT;
        if (f->recent[slot]==i) return true;
    }
    return false;
}
bool p_fortune_advance(p_fortune_t *f,unsigned active_ms,uint32_t random) {
    if (!active_ms || !f->count || f->revealed || f->drawn) return false;
    unsigned remaining=P_FORTUNE_TARGET_MS-f->progress_ms;
    if (active_ms<remaining) { f->progress_ms+=active_ms; return false; }
    f->progress_ms=P_FORTUNE_TARGET_MS;
    unsigned pool=f->tutorial && f->count>P_FORTUNE_POSITIVE_COUNT?P_FORTUNE_POSITIVE_COUNT:f->count;
    unsigned available=0;
    for (unsigned i=0;i<pool;i++) if (!recent(f,i,pool)) available++;
    unsigned pick=(unsigned)(((uint64_t)random*available)>>32);
    for (unsigned i=0;i<pool;i++) {
        if (recent(f,i,pool)) continue;
        if (pick) { pick--; continue; }
        f->index=(uint16_t)i; break;
    }
    f->recent[f->history_next]=f->index;
    f->history_next=(f->history_next+1)%P_FORTUNE_RECENT;
    if (f->history_size<P_FORTUNE_RECENT) f->history_size++;
    f->drawn=true;
    return true;
}
void p_fortune_reveal(p_fortune_t *f) {
    if (f->drawn) f->revealed=true;
}
