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
    /* A load dip and its recovery stay below the step threshold. */
    for (int i = 0; i < 40; i++) t = step(&b, t, 60, 3800, false);
    for (int i = 0; i < 5; i++) t = step(&b, t, 60, 3850, false);
    assert(!p_battery_charging(&b));
    /* One sample above the step is noise; two consecutive ones are a charger. */
    t = step(&b, t, 60, 3940, false); assert(!p_battery_charging(&b));
    t = step(&b, t, 60, 3850, false);
    t = step(&b, t, 60, 3940, false); t = step(&b, t, 60, 3945, false);
    assert(p_battery_charging(&b));
    for (int i = 0; i < 30; i++) t = step(&b, t, 61, 3960 + i, false);
    assert(p_battery_charging(&b));
    /* Unplugging drops the cell voltage below the charging peak. */
    t = step(&b, t, 61, 3880, false); assert(p_battery_charging(&b));
    t = step(&b, t, 61, 3875, false); assert(!p_battery_charging(&b));
    /* A rising SOC is enough, after the gauge has settled. */
    for (int i = 0; i < 20; i++) t = step(&b, t, 61, 3875, false);
    t = step(&b, t, 62, 3880, false); assert(!p_battery_charging(&b));
    t = step(&b, t, 63, 3885, false); assert(p_battery_charging(&b));
    t = step(&b, t, 61, 3880, false); assert(!p_battery_charging(&b));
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
