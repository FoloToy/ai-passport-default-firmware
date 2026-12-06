#include "passport_battery.h"
#include <string.h>

void p_battery_init(p_battery_t *b, uint64_t now) {
    memset(b, 0, sizeof *b);
    b->soc = -1; b->low_soc = b->high_soc = -1; b->next_at = now;
}
p_battery_action_t p_battery_next(const p_battery_t *b, uint64_t now) {
    if (now < b->next_at) return P_BATTERY_WAIT;
    return b->ready ? P_BATTERY_READ : P_BATTERY_INIT;
}
void p_battery_init_result(p_battery_t *b, uint64_t now, bool ok) {
    b->ready = ok; b->failures = 0;
    b->next_at = now + (ok ? 0u : P_BATTERY_INIT_MS);
}
static void rebase(p_battery_t *b, uint64_t now, int mv) {
    b->inferred = false; b->rises = b->drops = 0;
    b->peak_mv = mv > 0 ? mv : 0;
    b->low_soc = b->high_soc = b->soc; b->low_at = now;
}
static void infer(p_battery_t *b, uint64_t now, int mv) {
    bool settled = b->first_valid_at && now - b->first_valid_at >= P_BATTERY_SETTLE_MS;
    if (b->inferred) {
        /* Unplugging: the cell sags below its charging peak, or the SOC falls back. */
        if (mv > b->peak_mv) b->peak_mv = mv;
        if (b->soc > b->high_soc) b->high_soc = b->soc;
        b->drops = mv > 0 && mv <= b->peak_mv - P_BATTERY_STEP_MV ? (uint8_t)(b->drops + 1) : 0;
        if (b->drops >= 2 || (b->soc >= 0 && b->soc <= b->high_soc - P_BATTERY_SOC_DROP)) rebase(b, now, mv);
        return;
    }
    if (b->soc >= 0 && (b->low_soc < 0 || b->soc < b->low_soc)) { b->low_soc = b->soc; b->low_at = now; }
    /* Charging is a climb that keeps going: well above a minimum that has itself
     * stood for minutes, on two readings in a row. A gauge that re-estimates
     * upward once after a heavy load stops does not meet all three. */
    bool rising = settled && b->soc >= 0 && b->low_soc >= 0 &&
                  b->soc >= b->low_soc + P_BATTERY_SOC_RISE && now - b->low_at >= P_BATTERY_LOW_HOLD_MS;
    b->rises = rising ? (uint8_t)(b->rises + 1) : 0;
    if (b->rises >= 2) {
        b->inferred = true; b->rises = b->drops = 0;
        b->peak_mv = mv > 0 ? mv : 0; b->high_soc = b->soc;
    }
}
bool p_battery_sample(p_battery_t *b, uint64_t now, int soc, int mv, bool usb) {
    int old_level = p_battery_level(b);
    bool old_charging = p_battery_charging(b);
    bool valid = soc >= 0 && soc <= 100;
    if (valid) {
        b->failures = 0;
        if (!b->first_valid_at) b->first_valid_at = now ? now : 1;
        b->soc = soc;
    } else if (++b->failures >= 3) {
        /* A gauge that stopped answering (e.g. after its own reset) is re-attached. */
        b->ready = false; b->failures = 0;
    }
    if (b->usb && !usb) rebase(b, now, mv);
    b->usb = usb;
    if (valid || mv > 0) infer(b, now, mv);
    b->next_at = now + (!b->ready ? P_BATTERY_INIT_MS : b->soc < 0 ? P_BATTERY_PROBE_MS : P_BATTERY_READ_MS);
    return old_level != p_battery_level(b) || old_charging != p_battery_charging(b);
}
int p_battery_level(const p_battery_t *b) { return b->soc; }
bool p_battery_charging(const p_battery_t *b) { return b->usb || b->inferred; }
