#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Gauge scheduling and display state. CW2017 reports no charger status and the
 * board has no charge-detect pin, so charging is inferred: a host on the USB
 * Serial/JTAG port, or an SOC that has clearly climbed back above its lowest
 * reading. A cell-voltage jump is NOT used: the voltage rebounds by far more
 * than any threshold whenever a load (backlight, speaker, radio) stops, which
 * showed a charging bolt on an unplugged device. A wall charger therefore shows
 * the bolt only after the SOC has risen, a few minutes after plugging in. */
#define P_BATTERY_READ_MS 2000u
#define P_BATTERY_PROBE_MS 1000u
#define P_BATTERY_INIT_MS 5000u
#define P_BATTERY_STEP_MV 70
#define P_BATTERY_SOC_RISE 3
#define P_BATTERY_SOC_DROP 2
#define P_BATTERY_SETTLE_MS 30000u
#define P_BATTERY_LOW_HOLD_MS 120000u
typedef enum { P_BATTERY_WAIT, P_BATTERY_INIT, P_BATTERY_READ } p_battery_action_t;
typedef struct {
    int soc, peak_mv, low_soc, high_soc;
    bool ready, usb, inferred;
    uint8_t failures, rises, drops;
    uint64_t next_at, first_valid_at, low_at;
} p_battery_t;
void p_battery_init(p_battery_t *b, uint64_t now);
/* What the owner should do now: nothing, (re)initialize the gauge, or read it. */
p_battery_action_t p_battery_next(const p_battery_t *b, uint64_t now);
void p_battery_init_result(p_battery_t *b, uint64_t now, bool ok);
/* soc/mv are -1 on a failed read. Returns true when the displayed state changed. */
bool p_battery_sample(p_battery_t *b, uint64_t now, int soc, int mv, bool usb);
/* Cached percentage, or -1 before the first valid reading. */
int p_battery_level(const p_battery_t *b);
bool p_battery_charging(const p_battery_t *b);
