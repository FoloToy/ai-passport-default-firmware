#include "passport_card_receiver.h"
#include "passport_pad_zh.h"
#include "passport_rtttl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char saved_score[P_RTTTL_MAX + 1];
static size_t saved_len;
static unsigned save_calls;
static uint8_t last_type, last_status;
static unsigned notify_count;

static bool on_save_profile(void *u, const card_profile_t *p) { (void)u; (void)p; return true; }
static bool on_save_score(void *u, const char *s, size_t n) {
  (void)u;
  save_calls++;
  if (n > P_RTTTL_MAX) return false;
  if (n) memcpy(saved_score, s, n);
  saved_score[n] = '\0';
  saved_len = n;
  return true;
}
static void on_notify(void *u, uint8_t type, uint8_t status) {
  (void)u;
  last_type = type;
  last_status = status;
  notify_count++;
}

static void send_frame(card_rx_t *rx, uint8_t type, const uint8_t *pl, uint16_t len, uint32_t now) {
  uint8_t buf[260];
  buf[0] = 1;
  buf[1] = type;
  buf[2] = (uint8_t)(len & 0xff);
  buf[3] = (uint8_t)(len >> 8);
  if (len) memcpy(buf + 4, pl, len);
  card_rx_feed(rx, buf, (size_t)len + 4, now);
}

static void send_score(card_rx_t *rx, const char *score, uint32_t now) {
  size_t total = strlen(score);
  uint8_t begin[3] = {0, (uint8_t)(total & 0xff), (uint8_t)(total >> 8)};
  send_frame(rx, CARD_TYPE_SCORE, begin, sizeof begin, now);
  size_t off = 0;
  while (off < total) {
    size_t chunk = total - off > 40 ? 40 : total - off;
    uint8_t data[41];
    data[0] = 1;
    memcpy(data + 1, score + off, chunk);
    send_frame(rx, CARD_TYPE_SCORE, data, (uint16_t)(chunk + 1), now + 10);
    off += chunk;
  }
  uint8_t end[1] = {2};
  send_frame(rx, CARD_TYPE_SCORE, end, 1, now + 20);
}

static void test_rtttl_parse_and_synth(void) {
  bool has_notes = false;
  const char *mario = "Mario:d=4,o=5,b=125:16e6,16e6,32p,8e6,16c6,8e6,8g6,8p,8g";
  assert(p_rtttl_valid(mario, strlen(mario), &has_notes) && has_notes);
  assert(p_rtttl_valid("a:", 2, &has_notes) && !has_notes);
  assert(!p_rtttl_valid("no_colon", 8, &has_notes));
  assert(!p_rtttl_valid("x:d=4:z6", 8, &has_notes));

  p_rtttl_player_t pl;
  p_rtttl_player_init(&pl, mario, strlen(mario));
  int16_t pcm[320];
  size_t total = 0;
  int peak = 0;
  for (unsigned i = 0; i < 400; i++) {
    size_t n = p_rtttl_player_next(&pl, pcm, 320);
    if (!n) break;
    total += n;
    for (size_t j = 0; j < n; j++) {
      int v = pcm[j] < 0 ? -pcm[j] : pcm[j];
      if (v > peak) peak = v;
    }
  }
  assert(pl.finished && total > 8000 && peak > 2000 && peak <= 7000);
}

static void test_receiver_score_stream(void) {
  card_store_t store = {0};
  card_rx_t rx;
  card_rx_ops_t ops = {.save_profile = on_save_profile, .notify = on_notify, .save_score = on_save_score};
  card_rx_init(&rx, &store, NULL, ops);
  card_rx_connect(&rx);

  const char *tune = "Boot:d=4,o=5,b=140:8c6,8e6,8g6,4c7";
  send_score(&rx, tune, 100);
  assert(last_type == CARD_TYPE_SCORE && last_status == CARD_DONE);
  assert(save_calls == 1 && saved_len == strlen(tune) && !strcmp(saved_score, tune));

  /* Clearing via "a:" persists empty score and returns DONE. */
  send_score(&rx, "a:", 200);
  assert(last_type == CARD_TYPE_SCORE && last_status == CARD_DONE);
  assert(save_calls == 2 && saved_len == 0 && !saved_score[0]);

  /* Invalid score returns CARD_FORMAT without saving. */
  send_score(&rx, "badscore", 300);
  assert(last_type == CARD_TYPE_SCORE && last_status == CARD_FORMAT);
  assert(save_calls == 2);
}

static void test_pad_zh_fallback(void) {
  char out[64];
  assert(!strcmp(p_pad_zh_text("P1 READY", out, sizeof out), "P1 已就绪"));
  assert(!strcmp(p_pad_zh_text("SWING DRILL", out, sizeof out), "挥拍练习"));
  assert(!strcmp(p_pad_zh_text("L/R PICK  MID OK", out, sizeof out), "左右选 确认"));
  assert(!strcmp(p_pad_zh_text("BAY RUN / GARAGE", out, sizeof out), "海湾车库"));
  assert(!strcmp(p_pad_zh_text("P1 LAP 2/3 POS 2/6", out, sizeof out), "P1 2/3圈 第2名"));
  assert(!strcmp(p_pad_zh_text("88 KM/H", out, sizeof out), "88 公里/时"));
  assert(!strcmp(p_pad_zh_text("ITEM: BOOST", out, sizeof out), "道具：加速"));
  assert(!strcmp(p_pad_zh_text("STEER", out, sizeof out), "转向"));
  assert(!strcmp(p_pad_zh_text("GAS", out, sizeof out), "油门"));
  assert(!strcmp(p_pad_zh_text("KM/H", out, sizeof out), "时速"));
  assert(!strcmp(p_pad_zh_text("ITEM|R >|< L", out, sizeof out), "道具|右|左"));
  assert(!strcmp(p_pad_zh_text("KEYS DOWN!", out, sizeof out), "三键朝下"));
  assert(!strcmp(p_pad_zh_text("P2 潮汐羽球", out, sizeof out), "P2 潮汐羽球"));
  assert(!strcmp(p_pad_zh_text("4 : 2", out, sizeof out), "4 : 2"));
}

int main(void) {
  test_rtttl_parse_and_synth();
  test_receiver_score_stream();
  test_pad_zh_fallback();
  puts("rtttl + BLE score + pad zh fallback PASS");
  return 0;
}
