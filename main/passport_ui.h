#pragma once
#include "passport_model.h"
#include <stdbool.h>
void p_ui_init(void);
/* battery is a cached 0..100 level or -1 before the first reading. */
void p_ui_render(const p_model_t *model, int battery, bool charging, uint64_t now, bool force);
bool p_ui_audit(void);
bool p_ui_content_glyphs(void);

uint32_t p_ui_photo_generation(void);
bool p_ui_profile_glyphs(const char *value);
