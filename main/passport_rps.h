#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define P_RPS_WIRE_BYTES 84u
#define P_RPS_NONCE_BYTES 16u
#define P_RPS_RETRY_MS 150u
#define P_RPS_TIMEOUT_MS 30000u

typedef enum { P_RPS_IDLE, P_RPS_INVITED, P_RPS_SELECT, P_RPS_WAIT,
 P_RPS_RESULT, P_RPS_EXPIRED } p_rps_phase_t;
typedef enum { P_RPS_NONE, P_RPS_ROCK, P_RPS_PAPER, P_RPS_SCISSORS } p_rps_move_t;
typedef enum { P_RPS_UNDECIDED, P_RPS_TIE, P_RPS_WIN, P_RPS_LOSE } p_rps_result_t;
typedef struct {
 bool valid;
 uint8_t mac[6];
 uint32_t boot, retired_boot, round;
} p_rps_replay_t;
typedef struct {
 p_rps_phase_t phase;
 p_rps_move_t local_move, peer_move;
 p_rps_result_t result;
 uint8_t own_mac[6], peer_mac[6];
 uint32_t own_boot, peer_boot, round_id, next_round;
 bool initiator, accepted, local_locked, peer_committed, peer_revealed;
 uint8_t local_commit[32], peer_commit[32], local_nonce[P_RPS_NONCE_BYTES];
 uint32_t deadline_ms, next_emit_ms, terminal_ms, revision;
 bool cancel_pending;
 p_rps_replay_t replay[6];
} p_rps_t;

/* Pure protocol: the caller supplies fresh boot/round entropy and 128 random
   nonce bits per lock. Transport must first validate fresh room membership.
   Commit/reveal hides unlocked choices, not room audio or peer identity.
   Initialize once per actual boot; preserve this object across room exits so
   cancelled rounds remain tombstoned. Six historical inviter MACs are retained;
   a seventh is refused until next boot rather than evicting replay protection.
   Current and one retired peer boot are remembered; the outer room core must
   continue rejecting stale MAC/boot/session traffic before this protocol. */
void p_rps_init(p_rps_t *s,const uint8_t own_mac[6],uint32_t own_boot,
                uint32_t round_seed,uint32_t now);
bool p_rps_invite(p_rps_t *s,const uint8_t peer_mac[6],uint32_t peer_boot,uint32_t now);
bool p_rps_accept(p_rps_t *s,uint32_t now);
bool p_rps_lock(p_rps_t *s,p_rps_move_t move,const uint8_t nonce[P_RPS_NONCE_BYTES],uint32_t now);
bool p_rps_receive(p_rps_t *s,const uint8_t source_mac[6],uint32_t source_boot,
                   const uint8_t *wire,size_t length,uint32_t now);
/* Fixed APR1 snapshot, <= HR_AUDIO. Send as addressed HR_RPS, then retry until
   0. RESULT snapshots retry for 5s; CANCEL retries for 1s. No dynamic memory. */
size_t p_rps_emit(p_rps_t *s,uint32_t now,uint8_t *out,size_t cap);
/* Call continuously with fresh membership/boot for s->peer_mac. False/mismatch
   expires an active round. uint32 monotonic millisecond wrap is supported. */
void p_rps_tick(p_rps_t *s,uint32_t now,bool peer_online,uint32_t current_peer_boot);
/* Clears both moves/result and commitment secrets, retaining binding for the
   1s cancellation retry and retaining replay history for later invitations. */
void p_rps_cancel(p_rps_t *s,uint32_t now);
