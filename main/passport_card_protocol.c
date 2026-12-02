#include "passport_card_protocol.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
uint32_t card_crc32_seed(uint32_t seed, const void *bytes, size_t n) {
  uint32_t crc = ~seed;
  const uint8_t *p = bytes;
  while (n--) {
    crc ^= *p++;
    for (unsigned j = 0; j < 8; j++)
      crc = (crc >> 1) ^ ((0u - (crc & 1u)) & 0xedb88320u);
  }
  return ~crc;
}
uint32_t card_crc32(const void *bytes, size_t n) {
  return card_crc32_seed(0, bytes, n);
}

int card_frame_push(card_frame_t *f, const uint8_t *d, size_t n, uint32_t now,
                    uint8_t *type, const uint8_t **pl, uint16_t *len) {
  if (!f || !d || !n || !type || !pl || !len)
    return -CARD_FRAME;
  if (f->have && (uint32_t)(now - f->at) > 2000) {
    f->have = f->need = 0;
    return -CARD_TIMEOUT;
  }
  f->at = now;
  if (n > sizeof f->bytes - f->have) {
    f->have = f->need = 0;
    return -CARD_TOO_LONG;
  }
  memcpy(f->bytes + f->have, d, n);
  f->have += (uint16_t)n;
  if (f->have >= 4 && !f->need) {
    if (f->bytes[0] != 1) {
      f->have = 0;
      return -CARD_FRAME;
    }
    unsigned length = (unsigned)f->bytes[2] | (unsigned)f->bytes[3] << 8;
    if (length > 256) {
      f->have = 0;
      return -CARD_TOO_LONG;
    }
    f->need = (uint16_t)(4 + length);
  }
  if (f->need && f->have >= f->need) {
    if (f->have != f->need) {
      f->have = f->need = 0;
      return -CARD_FRAME;
    }
    *type = f->bytes[1];
    *len = f->need - 4;
    *pl = f->bytes + 4;
    f->have = f->need = 0;
    return 1;
  }
  return 0;
}
static void text(char *out, size_t cap, const char *in) {
  size_t n = strlen(in);
  if (n >= cap) {
    n = cap - 1;
    while (n && ((unsigned char)in[n] & 192) == 128)
      n--;
  }
  memset(out, 0, cap);
  memcpy(out, in, n);
}
static cJSON *field(cJSON *o, const char *a, const char *b) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(o, a);
  if (!cJSON_IsString(v) && b)
    v = cJSON_GetObjectItemCaseSensitive(o, b);
  return cJSON_IsString(v) ? v : NULL;
}
int card_config(card_profile_t *profile, const uint8_t *json, size_t n) {
  if (!profile || !json || !n || n > 256)
    return CARD_PARSE;
  const char *end = NULL;
  cJSON *o = cJSON_ParseWithLengthOpts((const char *)json, n, &end, false);
  if (!o || !cJSON_IsObject(o)) {
    cJSON_Delete(o);
    return CARD_PARSE;
  }
  while (end < (const char *)json + n &&
         (*end == ' ' || *end == '\n' || *end == '\r' || *end == '\t'))
    end++;
  if (end != (const char *)json + n) {
    cJSON_Delete(o);
    return CARD_PARSE;
  }
  card_profile_t p = *profile;
  cJSON *v;
  unsigned changes = 0;
  if ((v = field(o, "nickname", "name"))) {
    text(p.name, sizeof p.name, v->valuestring);
    changes++;
  }
  if ((v = field(o, "title", "role"))) {
    text(p.title, sizeof p.title, v->valuestring);
    changes++;
  }
  if ((v = field(o, "intro", "subtitle"))) {
    text(p.intro, sizeof p.intro, v->valuestring);
    changes++;
  }
  if ((v = field(o, "avatar_name", NULL))) {
    const char *name = v->valuestring;
    if (strlen(name) != 9 || memcmp(name, "avatar-0", 8) || name[8] < '1' ||
        name[8] > '8') {
      cJSON_Delete(o);
      return CARD_AVATAR;
    }
    text(p.avatar, sizeof p.avatar, name);
    changes++;
  }
  if ((v = field(o, "img_mode", NULL))) {
    if (!strcmp(v->valuestring, "avatar")) {
      p.img_mode = 0;
      changes++;
    } else if (!strcmp(v->valuestring, "fullscreen")) {
      p.img_mode = 1;
      changes++;
    }
  }
  cJSON_Delete(o);
  if (!changes)
    return CARD_NO_FIELDS;
  *profile = p;
  return CARD_DONE;
}
static uint16_t be16(const uint8_t *p) {
  return (uint16_t)((unsigned)p[0] << 8 | p[1]);
}
int card_jpeg_probe(const uint8_t *p, size_t n, uint16_t *w, uint16_t *h) {
  if (!p || !w || !h || n < 4 || p[0] != 255 || p[1] != 216)
    return CARD_INCOMPLETE;
  bool sof = false, sos = false, eoi = false;
  size_t i = 2;
  while (i + 1 < n) {
    if (p[i++] != 255)
      return CARD_FORMAT;
    while (i < n && p[i] == 255)
      i++;
    if (i >= n)
      return CARD_INCOMPLETE;
    uint8_t m = p[i++];
    if (m == 0xda) {
      sos = true;
      break;
    }
    if (m == 0xd9)
      break;
    if (m == 0xc2 || m == 0xc1 || m == 0xc3 || m == 0xcc ||
        (m >= 0xc5 && m <= 0xcf && m != 0xc8))
      return CARD_FORMAT;
    if (m == 0x01 || m == 0xd8 || (m >= 0xd0 && m <= 0xd7))
      continue;
    if (i + 2 > n)
      return CARD_INCOMPLETE;
    size_t len = be16(p + i);
    if (len < 2 || len > n - i)
      return CARD_INCOMPLETE;
    if (m == 0xc0) {
      if (len < 8 || p[i + 2] != 8)
        return CARD_FORMAT;
      *h = be16(p + i + 3);
      *w = be16(p + i + 5);
      sof = true;
    }
    i += len;
  }
  for (size_t j = n > 64 ? n - 64 : 2; j + 1 < n; j++)
    if (p[j] == 255 && p[j + 1] == 217)
      eoi = true;
  if (!sof || !sos || !eoi)
    return CARD_INCOMPLETE;
  if (!*w || !*h || *w > 240 || *h > 320 || (*w % 8) || (*h % 8))
    return CARD_DECODE;
  return CARD_DONE;
}
