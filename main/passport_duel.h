#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define P_DUEL_WIRE_BYTES 84u
#define P_DUEL_PENDING UINT32_MAX
#define P_DUEL_LIMIT 5000u
#define P_DUEL_MISSED (P_DUEL_LIMIT+1u)
#define P_DUEL_TIE_MS 40u
/* Shake PK: jolts counted for this long after the whistle; most wins. */
#define P_DUEL_SHAKE_MS 5000u
#define P_DUEL_SHAKE_CAP 999u
typedef enum { P_GAME_DRAW, P_GAME_SHAKE } p_duel_game_t;
typedef enum { DUEL_IDLE, DUEL_RULES, DUEL_COUNTDOWN, DUEL_RESULT, DUEL_EXPIRED } p_duel_phase_t;
typedef enum { DUEL_NONE, DUEL_WIN, DUEL_LOSE, DUEL_TIE } p_duel_result_t;
typedef struct {uint8_t mac[6]; uint32_t boot,round;} p_duel_seen_t;
typedef struct {
    uint8_t own_mac[6],peer_mac[6];
    uint32_t own_boot,peer_boot,round,sequence,deadline,next_send,terminal_until;
    uint32_t last_peer_tx,received_at,best_trip,peer_offset,go,other_go,observed_go;
    /* local_ms/peer_ms carry the score: reaction ms (draw) or jolt count (shake). */
    uint32_t local_ms,peer_ms,show_at,tally;
    uint8_t game;
    bool host,ready,peer_ready,heard_peer,synced,planned,acked,committed,cued,show_set,cancelled;
    p_duel_phase_t phase;
    p_duel_result_t result;
    p_duel_seen_t seen[6];
    unsigned seen_next;
} p_duel_t;
void p_duel_init(p_duel_t *s,const uint8_t mac[6],uint32_t boot,uint32_t seed,uint32_t now);
bool p_duel_invite(p_duel_t *s,const uint8_t mac[6],uint32_t boot,p_duel_game_t game,uint32_t now);
bool p_duel_ready(p_duel_t *s,uint32_t now);
void p_duel_cancel(p_duel_t *s,uint32_t now);
void p_duel_tick(p_duel_t *s,uint32_t now,bool online,uint32_t peer_boot);
size_t p_duel_emit(p_duel_t *s,uint32_t now,uint8_t *out,size_t cap);
bool p_duel_receive(p_duel_t *s,const uint8_t mac[6],uint32_t boot,const uint8_t *wire,size_t n,uint32_t rx);
void p_duel_cue(p_duel_t *s,uint32_t at);
bool p_duel_lift(p_duel_t *s,uint32_t at);
/* Adds jolts seen at `at`; only inside the window that follows the heard whistle. */
bool p_duel_shake(p_duel_t *s,unsigned count,uint32_t at);
unsigned p_duel_stage(const p_duel_t *s,uint32_t now);
