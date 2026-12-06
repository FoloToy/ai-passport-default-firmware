#include "passport_battery.h"
#include <assert.h>
#include <stdio.h>

static uint64_t step(p_battery_t *b, uint64_t now, int soc, int mv, bool usb) {
    assert(p_battery_next(b, now) == P_BATTERY_READ);
    (void)p_battery_sample(b, now, soc, mv, usb);
    return b->next_at;
}
static void retries_and_caches(void) {
    p_battery_t b; p_battery_init(&b, 0);
    assert(p_battery_next(&b, 0) == P_BATTERY_INIT && p_battery_level(&b) == -1);
    p_battery_init_result(&b, 0, false);
    assert(p_battery_next(&b, 4999) == P_BATTERY_WAIT && p_battery_next(&b, 5000) == P_BATTERY_INIT);
    p_battery_init_result(&b, 5000, true);
    /* An unready gauge after wake is probed every second, not every 20 s. */
    assert(!p_battery_sample(&b, 5000, -1, 3900, false) && b.next_at == 6000 && p_battery_level(&b) == -1);
    assert(p_battery_sample(&b, 6000, 72, 3900, false) && b.next_at == 8000 && p_battery_level(&b) == 72);
    /* Transient failures keep the last value; three in a row re-attach the gauge. */
    assert(!p_battery_sample(&b, 8000, -1, -1, false) && p_battery_level(&b) == 72);
    assert(!p_battery_sample(&b, 10000, -1, -1, false));
    assert(!p_battery_sample(&b, 12000, -1, -1, false) && !b.ready && p_battery_level(&b) == 72);
    assert(p_battery_next(&b, 12000) == P_BATTERY_WAIT && p_battery_next(&b, 17000) == P_BATTERY_INIT);
    assert(!p_battery_sample(&b, 17000, 101, -1, false) && p_battery_level(&b) == 72);
}
static void infers_charging(void) {
    p_battery_t b; p_battery_init(&b, 0); p_battery_init_result(&b, 0, true);
    uint64_t t = 0;
    for (int i = 0; i < 20; i++) t = step(&b, t, 60, 3850, false);
    assert(!p_battery_charging(&b));
    /* The reported false bolt: a long load (backlight, speaker) then rest. The
     * cell voltage rebounds by well over 70 mV, which is never charging. */
    for (int i = 0; i < 40; i++) t = step(&b, t, 60, 3720, false);
    for (int i = 0; i < 40; i++) t = step(&b, t, 60, 3880 + (i % 3) * 20, false);
    assert(!p_battery_charging(&b));
    /* The gauge re-estimating upward after the load does not count either:
     * +2 is under the threshold, and a jump right after a new minimum is too soon. */
    t = step(&b, t, 59, 3850, false);
    for (int i = 0; i < 10; i++) t = step(&b, t, 61, 3860, false);
    assert(!p_battery_charging(&b));
    for (int i = 0; i < 3; i++) t = step(&b, t, 62, 3870, false);
    assert(!p_battery_charging(&b));
    /* A real charger keeps climbing; once the minimum has stood for two minutes,
     * two readings 3 points above it show the bolt. */
    while (t - b.low_at < P_BATTERY_LOW_HOLD_MS) t = step(&b, t, 62, 3880, false);
    t = step(&b, t, 63, 3950, false); assert(!p_battery_charging(&b));
    t = step(&b, t, 63, 3955, false); assert(p_battery_charging(&b));
    for (int i = 0; i < 30; i++) t = step(&b, t, 64, 3960 + i, false);
    assert(p_battery_charging(&b));
    /* Unplugging drops the cell voltage below the charging peak. */
    t = step(&b, t, 64, 3910, false); assert(p_battery_charging(&b));
    t = step(&b, t, 64, 3905, false); assert(!p_battery_charging(&b));
    /* ... and so does an SOC that falls back by two points. */
    for (int i = 0; i < 70; i++) t = step(&b, t, 64, 3905, false);
    t = step(&b, t, 67, 3990, false); t = step(&b, t, 67, 3995, false);
    assert(p_battery_charging(&b));
    t = step(&b, t, 65, 3995, false); assert(!p_battery_charging(&b));
}
static void usb_host_is_charging(void) {
    p_battery_t b; p_battery_init(&b, 0); p_battery_init_result(&b, 0, true);
    assert(p_battery_sample(&b, 0, 40, 3700, true) && p_battery_charging(&b));
    assert(p_battery_sample(&b, 2000, 40, 3790, false) && !p_battery_charging(&b));
    /* The unplug rebases the reference: the voltage seen while plugged is not a step. */
    (void)p_battery_sample(&b, 4000, 40, 3790, false);
    assert(!p_battery_charging(&b));
}
int main(void) {
    retries_and_caches(); infers_charging(); usb_host_is_charging();
    puts("battery: cached level, gauge retry and charge inference passed");
}
