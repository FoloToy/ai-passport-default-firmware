/* Default mini-program stored-DEFLATE PNG avatars; baseline JPEG photo strips.
 * No full-frame RAM allocation, no direct display access. */
#include "passport_card_images.h"
#include "esp_jpeg_dec.h"
#include <stdlib.h>
#include <string.h>
static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}
static uint16_t rgb565(unsigned r, unsigned g, unsigned b) {
  return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}
static int png(card_store_t *s, const uint8_t *p, size_t n, uint16_t *w,
               uint16_t *h) {
  static const uint8_t sig[] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (n < 57 || memcmp(p, sig, 8))
    return CARD_INCOMPLETE;
  const uint8_t *raw = NULL;
  size_t raw_size = 0;
  unsigned channels = 0;
  bool ihdr = false, iend = false;
  for (size_t off = 8; off + 12 <= n;) {
    uint32_t len = be32(p + off);
    if (len > n - off - 12)
      return CARD_INCOMPLETE;
    const uint8_t *kind = p + off + 4, *data = p + off + 8;
    if (be32(data + len) != card_crc32(kind, (size_t)len + 4))
      return CARD_INCOMPLETE;
    if (!memcmp(kind, "IHDR", 4)) {
      if (ihdr || off != 8 || len != 13 || be32(data) != 96 ||
          be32(data + 4) != 156 || data[8] != 8 ||
          (data[9] != 2 && data[9] != 6) || data[10] || data[11] || data[12])
        return CARD_FORMAT;
      ihdr = true;
      channels = data[9] == 2 ? 3 : 4;
    } else if (!memcmp(kind, "IDAT", 4)) {
      if (!ihdr || raw)
        return CARD_FORMAT;
      raw = data;
      raw_size = len;
    } else if (!memcmp(kind, "IEND", 4)) {
      if (len || off + 12 != n)
        return CARD_INCOMPLETE;
      iend = true;
      break;
    } else if (!(kind[0] & 32))
      return CARD_FORMAT;
    off += (size_t)len + 12;
  }
  if (!ihdr || !iend || !raw || raw_size < 11)
    return CARD_INCOMPLETE;
  // Current phone exporter uses one final uncompressed DEFLATE block, filter 0.
  size_t expected = 156u * (1u + 96u * channels);
  if (raw[0] != 0x78 || raw[1] != 1 || raw[2] != 1)
    return CARD_FORMAT;
  size_t length = (size_t)raw[3] | (size_t)raw[4] << 8;
  unsigned inverse = (unsigned)raw[5] | (unsigned)raw[6] << 8;
  if (length != expected || ((unsigned)length ^ inverse) != 65535u ||
      raw_size != expected + 11)
    return CARD_INCOMPLETE;
  const uint8_t *pixels = raw + 7;
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < expected; i++) {
    a = (a + pixels[i]) % 65521;
    b = (b + a) % 65521;
  }
  if (be32(raw + raw_size - 4) != (b << 16 | a))
    return CARD_INCOMPLETE;
  uint8_t row[192];
  size_t at = 0;
  for (unsigned y = 0; y < 156; y++) {
    if (pixels[at++] != 0)
      return CARD_FORMAT;
    for (unsigned x = 0; x < 96; x++) {
      unsigned r = pixels[at], g = pixels[at + 1], blue = pixels[at + 2];
      if (channels == 4) {
        unsigned alpha = pixels[at + 3];
        r = (r * alpha + 255u * (255 - alpha) + 127) / 255;
        g = (g * alpha + 255u * (255 - alpha) + 127) / 255;
        blue = (blue * alpha + 255u * (255 - alpha) + 127) / 255;
      }
      uint16_t px = rgb565(r, g, blue);
      row[x * 2] = (uint8_t)px;
      row[x * 2 + 1] = (uint8_t)(px >> 8);
      at += channels;
    }
    int status = card_store_pixels(s, row, sizeof row);
    if (status != CARD_ACK)
      return status;
  }
  *w = 96;
  *h = 156;
  return CARD_DONE;
}
int card_decode_image(card_store_t *s, bool avatar, uint16_t *w, uint16_t *h) {
  if (!s || !w || !h || s->staging < 0 || s->written != s->total)
    return CARD_INCOMPLETE;
  const uint8_t *p = card_store_input(s);
  if (avatar)
    return png(s, p, s->total, w, h);
  int status = card_jpeg_probe(p, s->total, w, h);
  if (status != CARD_DONE)
    return status;
  jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
  cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
  cfg.block_enable = true;
  jpeg_dec_handle_t decoder = NULL;
  if (jpeg_dec_open(&cfg, &decoder) != JPEG_ERR_OK)
    return CARD_DECODE;
  jpeg_dec_io_t io = {.inbuf = (uint8_t *)p, .inbuf_len = (int)s->total};
  jpeg_dec_header_info_t info = {0};
  uint8_t *allocation = malloc(240u * 16u * 2u + 15u);
  if (!allocation) {
    jpeg_dec_close(decoder);
    return CARD_DECODE;
  }
  uint8_t *block = (uint8_t *)(((uintptr_t)allocation + 15u) & ~(uintptr_t)15u);
  int size = 0, count = 0;
  status = CARD_DECODE;
  if (jpeg_dec_parse_header(decoder, &io, &info) == JPEG_ERR_OK &&
      info.width == *w && info.height == *h &&
      jpeg_dec_get_outbuf_len(decoder, &size) == JPEG_ERR_OK && size > 0 &&
      size <= 240 * 16 * 2 &&
      jpeg_dec_get_process_count(decoder, &count) == JPEG_ERR_OK && count > 0 &&
      count <= 40) {
    io.outbuf = block;
    bool ok = true;
    for (int i = 0; i < count; i++) {
      if (jpeg_dec_process(decoder, &io) != JPEG_ERR_OK || io.out_size <= 0 ||
          io.out_size > size ||
          card_store_pixels(s, block, (size_t)io.out_size) != CARD_ACK) {
        ok = false;
        break;
      }
    }
    if (ok && s->frame_written == (uint32_t)(*w) * (*h) * 2)
      status = CARD_DONE;
  }
  jpeg_dec_close(decoder);
  free(allocation);
  return status;
}
