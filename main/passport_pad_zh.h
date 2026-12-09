#pragma once
#include <stddef.h>

/* Translates legacy English Motion Gamepad HUD/widget strings into Chinese for
 * the CN edition fallback. Already-Chinese or unknown strings pass through.
 * Always NUL-terminates out (when cap > 0) and returns out. */
const char *p_pad_zh_text(const char *in, char *out, size_t cap);
