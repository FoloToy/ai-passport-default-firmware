#include "passport_card_store.h"
#include <string.h>
static uint16_t u16(const uint8_t *p) {
  return (uint16_t)(p[0] | (unsigned)p[1] << 8);
}
static uint32_t u32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}
static void put16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}
static card_bank_t read_bank(const uint8_t *p) {
  card_bank_t b = {0};
  if (memcmp(p, "PCR4", 4) || p[4] != 1 || !p[5] || (p[5] & ~3u) ||
      u32(p + 60) != card_crc32(p, 60))
    return b;
  b.flags = p[5];
  b.seq = u32(p + 8);
  b.jpeg_len = u32(p + 12);
  b.width = u16(p + 16);
  b.height = u16(p + 18);
  b.jpeg_crc = u32(p + 20);
  b.frame_crc = u32(p + 24);
  b.avatar_crc = u32(p + 28);
  if (!b.seq)
    return (card_bank_t){0};
  if (b.flags & 1) {
    if (!b.jpeg_len || b.jpeg_len > P_CARD_JPEG_MAX || !b.width || !b.height ||
        b.width > 240 || b.height > 320 || b.width % 8 || b.height % 8)
      return (card_bank_t){0};
    if (b.jpeg_crc != card_crc32(p + CARD_JPEG_OFFSET, b.jpeg_len) ||
        b.frame_crc !=
            card_crc32(p + CARD_FRAME_OFFSET, (size_t)b.width * b.height * 2))
      return (card_bank_t){0};
  }
  if ((b.flags & 2) &&
      b.avatar_crc != card_crc32(p + CARD_AVATAR_OFFSET, CARD_AVATAR_BYTES))
    return (card_bank_t){0};
  b.valid = true;
  return b;
}
bool card_store_init(card_store_t *s, card_flash_t f) {
  if (!s || !f.mapped || f.size < P_CARD_STORE_BYTES || !f.erase || !f.write)
    return false;
  memset(s, 0, sizeof *s);
  s->flash = f;
  s->active = s->staging = -1;
  for (unsigned i = 0; i < 2; i++) {
    s->banks[i] = read_bank(f.mapped + i * P_CARD_BANK_BYTES);
    if (s->banks[i].valid &&
        (s->active < 0 ||
         (int32_t)(s->banks[i].seq - s->banks[s->active].seq) > 0))
      s->active = (int)i;
  }
  return true;
}
static bool copy(card_store_t *s, uint32_t dst, const uint8_t *src, size_t n) {
  uint8_t chunk[512];
  while (n) {
    size_t k = n > sizeof chunk ? sizeof chunk : n;
    memcpy(chunk, src, k);
    if (!s->flash.write(s->flash.user, dst, chunk, k))
      return false;
    dst += (uint32_t)k;
    src += k;
    n -= k;
  }
  return true;
}
int card_store_begin(card_store_t *s, uint32_t total, bool avatar) {
  if (!s || !s->flash.mapped || !s->flash.erase || !s->flash.write)
    return CARD_STORAGE;
  if (s->staging >= 0)
    return CARD_BUSY;
  if (!total || total > P_CARD_JPEG_MAX)
    return CARD_TOO_LONG;
  int slot = s->active < 0 ? 0 : 1 - s->active;
  if (__atomic_load_n(&s->refs[slot], __ATOMIC_ACQUIRE))
    return CARD_BUSY;
  s->banks[slot].valid = false;
  uint32_t base = (uint32_t)slot * P_CARD_BANK_BYTES;
  if (!s->flash.erase(s->flash.user, base, P_CARD_BANK_BYTES))
    return CARD_STORAGE;
  s->next = s->active < 0 ? (card_bank_t){0} : s->banks[s->active];
  s->next.seq++;
  if (!s->next.seq)
    s->next.seq = 1;
  s->staging = slot;
  s->total = total;
  s->written = s->frame_written = s->frame_crc = s->input_crc = 0;
  s->avatar = avatar;
  s->prepared = false;
  return CARD_ACK;
}
int card_store_append(card_store_t *s, const uint8_t *d, size_t n) {
  if (!s || s->staging < 0 || !d || n > s->total - s->written)
    return CARD_SEQUENCE;
  uint32_t at =
      (uint32_t)s->staging * P_CARD_BANK_BYTES + CARD_JPEG_OFFSET + s->written;
  if (!s->flash.write(s->flash.user, at, d, n))
    return CARD_STORAGE;
  s->input_crc = card_crc32_seed(s->input_crc, d, n);
  s->written += (uint32_t)n;
  return CARD_ACK;
}
int card_store_pixels(card_store_t *s, const uint8_t *d, size_t n) {
  if (!s || s->staging < 0 || !d || !n)
    return CARD_SEQUENCE;
  if (!s->prepared) {
    const uint8_t *old =
        s->active < 0 ? NULL
                      : s->flash.mapped + (size_t)s->active * P_CARD_BANK_BYTES;
    uint32_t base = (uint32_t)s->staging * P_CARD_BANK_BYTES;
    if (s->avatar && (s->next.flags & 1) &&
        !copy(s, base + CARD_FRAME_OFFSET, old + CARD_FRAME_OFFSET,
              (size_t)s->next.width * s->next.height * 2))
      return CARD_STORAGE;
    if (!s->avatar && (s->next.flags & 2) &&
        !copy(s, base + CARD_AVATAR_OFFSET, old + CARD_AVATAR_OFFSET,
              CARD_AVATAR_BYTES))
      return CARD_STORAGE;
    s->prepared = true;
  }
  uint32_t max = s->avatar ? CARD_AVATAR_BYTES : 240u * 320u * 2u;
  if (n > max - s->frame_written)
    return CARD_TOO_LONG;
  uint32_t at = (uint32_t)s->staging * P_CARD_BANK_BYTES +
                (s->avatar ? CARD_AVATAR_OFFSET : CARD_FRAME_OFFSET) +
                s->frame_written;
  if (!s->flash.write(s->flash.user, at, d, n))
    return CARD_STORAGE;
  s->frame_crc = card_crc32_seed(s->frame_crc, d, n);
  s->frame_written += (uint32_t)n;
  return CARD_ACK;
}
const uint8_t *card_store_input(const card_store_t *s) {
  return s && s->staging >= 0
             ? s->flash.mapped + (size_t)s->staging * P_CARD_BANK_BYTES +
                   CARD_JPEG_OFFSET
             : NULL;
}
int card_store_commit(card_store_t *s, uint16_t w, uint16_t h) {
  if (!s || s->staging < 0 || s->written != s->total ||
      s->frame_written != (uint32_t)w * h * 2)
    return CARD_SEQUENCE;
  if (s->avatar) {
    if (w != 96 || h != 156)
      return CARD_DECODE;
    s->next.flags |= 2;
    s->next.avatar_crc = s->frame_crc;
    if ((s->next.flags & 1) &&
        !s->flash.erase(s->flash.user,
                        (uint32_t)s->staging * P_CARD_BANK_BYTES +
                            CARD_JPEG_OFFSET,
                        0x1f000u))
      return CARD_STORAGE;
    if ((s->next.flags & 1) &&
        !copy(s, (uint32_t)s->staging * P_CARD_BANK_BYTES + CARD_JPEG_OFFSET,
              s->flash.mapped + (size_t)s->active * P_CARD_BANK_BYTES +
                  CARD_JPEG_OFFSET,
              s->next.jpeg_len))
      return CARD_STORAGE;
  } else {
    if (!w || !h || w > 240 || h > 320 || w % 8 || h % 8)
      return CARD_DECODE;
    s->next.flags |= 1;
    s->next.width = w;
    s->next.height = h;
    s->next.jpeg_len = s->total;
    s->next.jpeg_crc = s->input_crc;
    s->next.frame_crc = s->frame_crc;
  }
  uint8_t header[64] = {0};
  memcpy(header, "PCR4", 4);
  header[4] = 1;
  header[5] = s->next.flags;
  put32(header + 8, s->next.seq);
  put32(header + 12, s->next.jpeg_len);
  put16(header + 16, s->next.width);
  put16(header + 18, s->next.height);
  put32(header + 20, s->next.jpeg_crc);
  put32(header + 24, s->next.frame_crc);
  put32(header + 28, s->next.avatar_crc);
  put32(header + 60, card_crc32(header, 60));
  if (!s->flash.write(s->flash.user, (uint32_t)s->staging * P_CARD_BANK_BYTES,
                      header, sizeof header))
    return CARD_STORAGE;
  s->next.valid = true;
  s->banks[s->staging] = s->next;
  s->active = s->staging;
  s->staging = -1;
  return CARD_DONE;
}
void card_store_abort(card_store_t *s) {
  if (s) {
    s->staging = -1;
    s->total = s->written = 0;
  }
}
bool card_store_acquire(card_store_t *s, bool avatar, p_card_image_t *out) {
  if (!s || !out || s->active < 0)
    return false;
  card_bank_t *b = &s->banks[s->active];
  if (!(b->flags & (avatar ? 2 : 1)))
    return false;
  memset(out, 0, sizeof *out);
  out->pixels = s->flash.mapped + (size_t)s->active * P_CARD_BANK_BYTES +
                (avatar ? CARD_AVATAR_OFFSET : CARD_FRAME_OFFSET);
  out->width = avatar ? 96 : b->width;
  out->height = avatar ? 156 : b->height;
  out->stride = out->width * 2;
  out->bytes = (size_t)out->stride * out->height;
  out->format = P_CARD_RGB565;
  out->generation = b->seq;
  __atomic_fetch_add(&s->refs[s->active], 1, __ATOMIC_ACQ_REL);
  return true;
}
void card_store_release(card_store_t *s, uint32_t gen) {
  if (s && gen)
    for (unsigned i = 0; i < 2; i++)
      if (s->banks[i].seq == gen && s->refs[i]) {
        __atomic_fetch_sub(&s->refs[i], 1, __ATOMIC_ACQ_REL);
        break;
      }
}
