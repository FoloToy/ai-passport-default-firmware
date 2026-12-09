/* Read-only ESP-IDF NVS v1/v2 string parser. No NVS
 * initialization/repair/write. Layout/CRC: ESP-IDF5.5.3 nvs_types.cpp and
 * nvs_partition_tool/nvs_parser.py. */
#include "passport_card_protocol.h"
#include <stdio.h>
#include <string.h>
static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static bool page_ok(const uint8_t *p) {
  uint32_t state = le32(p);
  return (state == 0xfffffffeu || state == 0xfffffffcu ||
          state == 0xfffffff8u) &&
         le32(p + 28) == card_crc32_seed(UINT32_MAX, p + 4, 24);
}
static bool written(const uint8_t *p, unsigned i) {
  return ((p[32 + i / 4] >> ((i % 4) * 2)) & 3u) == 2u;
}
static bool entry_ok(const uint8_t *p, unsigned i) {
  const uint8_t *e = p + 64 + i * 32;
  if (!written(p, i) || !e[2] || e[2] > 126 - i)
    return false;
  uint32_t crc = card_crc32_seed(UINT32_MAX, e, 4);
  crc = card_crc32_seed(crc, e + 8, 24);
  return crc == le32(e + 4);
}
static bool newest(uint32_t seq, unsigned entry, uint32_t old,
                   unsigned oldentry, bool have) {
  return !have || (int32_t)(seq - old) > 0 || (seq == old && entry > oldentry);
}
static bool get_str(const uint8_t *raw, size_t n, uint8_t ns, const char *key,
                    char *out, size_t cap) {
  bool found = false;
  uint32_t seq = 0;
  unsigned ordinal = 0;
  out[0] = 0;
  for (size_t off = 0; off + 4096 <= n; off += 4096) {
    const uint8_t *p = raw + off;
    if (!page_ok(p))
      continue;
    for (unsigned i = 0; i < 126; i++) {
      const uint8_t *e = p + 64 + i * 32;
      if (!entry_ok(p, i))
        continue;
      if (e[0] == ns && e[1] == 0x21 && e[2] >= 2 &&
          !strncmp((const char *)e + 8, key, 16)) {
        size_t len = (size_t)e[24] | (size_t)e[25] << 8;
        const uint8_t *data = e + 32;
        bool good =
            len > 0 && len <= (size_t)(e[2] - 1) * 32 && data[len - 1] == 0;
        for (unsigned j = 1; j < e[2]; j++)
          if (!written(p, i + j))
            good = false;
        if (good && le32(e + 28) == card_crc32_seed(UINT32_MAX, data, len) &&
            newest(le32(p + 4), i, seq, ordinal, found)) {
          if (memchr(data, 0, len - 1))
            continue;
          // Match the demo's nvs_get_str bounded buffers: an oversized newest
          // value is missing, never a truncated/stale credential.
          out[0] = 0;
          if (len <= cap) {
            size_t take = len - 1;
            memcpy(out, data, take);
            out[take] = 0;
          }
          seq = le32(p + 4);
          ordinal = i;
          found = true;
        }
      }
      i += e[2] - 1;
    }
  }
  return found;
}
/* Same device landing route and percent-encoding as AIdol binding_url_build.
 * Build from the full validated NVS string, not the 32-byte BLE wire field. */
static void binding_link(char *out,size_t cap,const char *sn,const char *key) {
  if (!out || !cap) return;
  out[0]=0;
  if (!*key) return;
  char prefix[80];
  int count=snprintf(prefix,sizeof prefix,"https://ai-passport.folotoy.com/ai-passport/?s=%s&k=",sn);
  if (count<0 || (size_t)count>=sizeof prefix || (size_t)count>=cap) return;
  size_t n=(size_t)count;
  memcpy(out,prefix,n);
  static const char hex[]="0123456789ABCDEF";
  for (const unsigned char *p=(const unsigned char *)key;*p;p++){
    unsigned c=*p;
    bool plain=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~';
    if ((plain?1u:3u)>=cap-n){out[0]=0;return;}
    if (plain) out[n++]=(char)c;
    else {out[n++]='%';out[n++]=hex[c>>4];out[n++]=hex[c&15];}
  }
  out[n]=0;
}
bool card_identity_and_link(const uint8_t *raw, size_t size, const uint8_t mac[6],
                            uint8_t blob[72], char *link, size_t cap) {
  if (link && cap) link[0]=0;
  if (!mac || !blob)
    return false;
  memset(blob, 0, 72);
  blob[0] = 1;
  char sn[65], secret[65], product[33], hw[17];
  sn[0] = secret[0] = product[0] = hw[0] = 0;
  uint8_t ns = 0;
  bool have = false;
  uint32_t seq = 0;
  unsigned ordinal = 0;
  if (raw && size == 0x4000) {
    for (size_t off = 0; off < size; off += 4096) {
      const uint8_t *p = raw + off;
      if (!page_ok(p))
        continue;
      for (unsigned i = 0; i < 126; i++) {
        const uint8_t *e = p + 64 + i * 32;
        if (!entry_ok(p, i))
          continue;
        if (e[0] == 0 && e[1] == 1 && e[2] == 1 &&
            !strncmp((const char *)e + 8, "folotoy-key", 16) && e[24] &&
            newest(le32(p + 4), i, seq, ordinal, have)) {
          ns = e[24];
          seq = le32(p + 4);
          ordinal = i;
          have = true;
        }
        i += e[2] - 1;
      }
    }
    if (have) {
      get_str(raw, size, ns, "DeviceKey", sn, sizeof sn);
      get_str(raw, size, ns, "DeviceSecret", secret, sizeof secret);
      get_str(raw, size, ns, "ProductKey", product, sizeof product);
      get_str(raw, size, ns, "HardwareVersion", hw, sizeof hw);
    }
  }
  char normal[13] = {0};
  unsigned digits = 0;
  bool valid = true;
  for (const unsigned char *p = (const unsigned char *)sn; *p; p++) {
    if (*p == ':' || *p == '-' || *p == ' ')
      continue;
    unsigned char c = *p;
    if (c >= 'A' && c <= 'F')
      c = (unsigned char)(c + 32);
    if (digits >= 12 || !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      valid = false;
      break;
    }
    normal[digits++] = (char)c;
  }
  if (valid && digits == 12)
    binding_link(link,cap,normal,secret);
  else
    snprintf(normal, sizeof normal, "%02x%02x%02x%02x%02x%02x", mac[0], mac[1],
             mac[2], mac[3], mac[4], mac[5]);
  memcpy(blob + 2, normal, 12);
  memcpy(blob + 26, secret, strlen(secret) > 32 ? 32 : strlen(secret));
  memcpy(blob + 58, hw, strlen(hw) > 8 ? 8 : strlen(hw));
  blob[1] = secret[0] && product[0] ? 1 : 0;
  memset(secret, 0, sizeof secret);
  memset(product, 0, sizeof product);
  return blob[1] != 0;
}
bool card_identity(const uint8_t *raw,size_t size,const uint8_t mac[6],uint8_t blob[72]){
  return card_identity_and_link(raw,size,mac,blob,NULL,0);
}
