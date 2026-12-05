#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "passport_duel.h"

#define P_ROOM_PEERS 5
typedef struct {
    uint8_t id, mac[6];
    uint16_t suffix;
    uint32_t boot;
    int8_t zone, trend;
    bool playing;
} p_peer_view_t;
typedef struct {
    bool ready, failed, talking, receiving, requesting, audio_failed;
    uint8_t count, target_id, game_peer_id;
    uint16_t own_suffix, game_peer_suffix;
    uint8_t game_peer_mac[6];
    uint32_t game_peer_boot;
    p_peer_view_t peers[P_ROOM_PEERS];
    p_duel_phase_t phase;
    p_duel_result_t result;
    bool player_ready,peer_ready;
    uint8_t stage,game; /* game: p_duel_game_t actually being played */
    uint32_t player_ms,peer_ms;
    uint32_t tally,shake_from; /* PK: live jolt count and window start (ms clock) */
} p_room_view_t;
typedef enum { P_ROOM_NONE, P_ROOM_TALK_START, P_ROOM_TALK_STOP,
 P_ROOM_CHALLENGE, P_ROOM_READY, P_ROOM_CANCEL } p_room_action_t;
