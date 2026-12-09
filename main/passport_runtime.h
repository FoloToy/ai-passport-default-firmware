#pragma once
#include "passport_model.h"
#include "passport_card.h"
#include <stdbool.h>
#include <stdint.h>
/* Main-task orchestration; no UI objects, direct codec calls, or Flash reads in
 * the steady-state loop. SDK/service boundaries are independently host-tested. */
typedef struct {
 p_model_t *model;
 p_card_info_t card;
 bool pad_active,pad_attempted;
 p_pad_drive_t drive;
 uint8_t pad_held;
 uint32_t drive_generation;
 uint64_t next_drive;
 uint64_t pad_retry,pad_stop_retry,pad_started_at;
 uint32_t photo_ticket,photo_ticket_generation,bound_photo_generation;
 uint32_t auto_photo_generation,acked_photo_generation;
 uint64_t now,retry_at,card_start_at,installer_request_at;
 bool card_initialized,card_attempted,card_active,card_stop_pending,wanted_card;
 bool card_failed,sleeping,installer_request_pending;
} p_runtime_t;
void p_runtime_init(p_runtime_t *r,p_model_t *model,uint64_t now);
/* Samples the matching mic generation BEFORE model release classification. */
void p_runtime_input(p_runtime_t *r,p_key_t key,p_event_t event,uint64_t now,uint32_t random_value);
/* After p_tick. Returns genuine BLE activity; may auto-open ALBUM for a newly
 * committed pending upload, never for a photo loaded from old Flash. */
bool p_runtime_update(p_runtime_t *r,uint64_t now);
void p_runtime_overflow(p_runtime_t *r,uint64_t now);
bool p_runtime_busy(const p_runtime_t *r);
/* Called under LVGL lock AFTER p_ui_render and reading p_ui_photo_generation.
 * Allocate a fresh BSP ticket only when needs_frame returns true; rendered must
 * still be called on every render (ticket0 allowed) to track the actual binding.
 * Later call presented only after that exact ticket is completed by real LVGL.
 * Leaving pages/new upload invalidates tickets; no stale/boot flag can ack. */
bool p_runtime_needs_frame(const p_runtime_t *r,uint32_t ui_photo_generation);
void p_runtime_rendered(p_runtime_t *r,uint32_t ui_photo_generation,uint32_t ticket);
void p_runtime_presented(p_runtime_t *r,uint32_t ticket,uint64_t now);
bool p_runtime_stop(void *context);
void p_runtime_resume(void *context);
/* Final sleep boundary: a genuine BLE packet during shutdown vetoes sleep.
 * Intentional quiet disconnects must not be counted by the service as input. */
bool p_runtime_idle(void *context);
