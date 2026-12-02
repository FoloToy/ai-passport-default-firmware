#pragma once
#include <stdbool.h>
#include <stdint.h>
#define P_POWER_IDLE_MS UINT64_C(1200000)
typedef struct {
    uint64_t idle_at, neutral_at;
    bool armed, neutral;
} p_power_t;
void p_power_init(p_power_t *p,uint64_t now);
/* Discovery/heartbeat traffic is deliberately not activity. */
bool p_power_update(p_power_t *p,uint64_t now,bool activity,bool busy);
void p_power_defer(p_power_t *p,uint64_t now);
/* Consume the entire wake press, including queued release, until 30ms neutral. */
bool p_power_input_ready(p_power_t *p,int millivolts,uint64_t now);

typedef struct {
    bool (*wake)(void *), (*keys)(void *), (*display)(void *), (*stop)(void *);
    bool (*panel)(void *), (*gauge)(void *), (*idle)(void *);
    void (*hold)(void *), (*enter)(void *);
    void (*unhold)(void *), (*panel_wake)(void *), (*gauge_wake)(void *);
    void (*resume)(void *), (*display_resume)(void *), (*keys_resume)(void *), (*wake_cancel)(void *);
} p_sleep_ops_t;
/* On success enter never returns. Any returned/rejected step unwinds safely. */
void p_power_attempt(const p_sleep_ops_t *ops,void *context);
typedef bool (*p_power_stop_fn)(void *);
typedef void (*p_power_resume_fn)(void *);
void p_power_sleep(p_power_stop_fn stop,p_power_resume_fn resume,p_power_stop_fn idle,void *context);
