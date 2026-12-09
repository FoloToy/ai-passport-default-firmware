#include "passport_card.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "passport_card_ble.h"
#include "passport_card_images.h"
#include "passport_card_receiver.h"
#include <stdatomic.h>
#include <string.h>

#define RESERVED_BASE 0x360000u
#define STORE_RELATIVE (CARD_FLASH_OFFSET - RESERVED_BASE)
static SemaphoreHandle_t engine;
static portMUX_TYPE published_lock = portMUX_INITIALIZER_UNLOCKED;
static atomic_bool loaded, activity, halting, installer_requested;
static atomic_uint presented;
static card_store_t store;
static card_rx_t receiver;
static p_card_info_t published;
static p_card_image_t photo, avatar;
static uint32_t slot_generation[2], profile_sequence;
static int published_bank = -1;
static bool failed, legacy_photo;
static uint8_t identity[72];
static char binding_url[P_CARD_LINK_CAP];
static char pending_score[P_RTTTL_MAX];
static size_t pending_score_len;
static bool score_update_pending, score_preview_pending;
bool p_card_binding_url(char *out,size_t cap) {
  if (!out || !cap) return false;
  out[0]=0;
  if (!atomic_load(&loaded)) return false;
  size_t n=strlen(binding_url);
  if (!n || n>=cap) return false;
  memcpy(out,binding_url,n+1);
  return true;
}
static const esp_partition_t *partition;
static esp_partition_mmap_handle_t mapping;
static esp_timer_handle_t timer;
static bool job_avatar;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}
static void copy_text(char *out, size_t cap, const char *in) {
  size_t n = strnlen(in, cap - 1);
  if (n == cap - 1) {
    while (n && ((unsigned char)in[n] & 0xc0u) == 0x80u)
      n--;
  }
  memset(out, 0, cap);
  memcpy(out, in, n);
}
static void publish(void *unused) {
  (void)unused;
  p_card_info_t next = {0};
  next.ready = true;
  next.connected = receiver.connected;
  next.receiving = receiver.receiving || receiver.score_receiving;
  next.decoding = receiver.decoding;
  next.error = failed;
  next.legacy_photo = legacy_photo;
  copy_text(next.name, sizeof next.name, receiver.profile.name);
  copy_text(next.title, sizeof next.title, receiver.profile.title);
  copy_text(next.intro, sizeof next.intro, receiver.profile.intro);
  copy_text(next.role, sizeof next.role, receiver.profile.title);
  copy_text(next.subtitle, sizeof next.subtitle, receiver.profile.intro);
  copy_text(next.avatar_name, sizeof next.avatar_name, receiver.profile.avatar);
  memcpy(next.sn, identity + 2, 24);
  p_card_image_t current_photo = {0}, current_avatar = {0};
  int bank = store.active;
  if (bank >= 0) {
    card_bank_t *b = &store.banks[bank];
    const uint8_t *base = store.flash.mapped + (size_t)bank * P_CARD_BANK_BYTES;
    if (b->flags & 1) {
      next.has_photo = true;
      next.photo_generation = b->seq;
      current_photo =
          (p_card_image_t){.pixels = base + CARD_FRAME_OFFSET,
                           .bytes = (size_t)b->width * b->height * 2,
                           .width = b->width,
                           .height = b->height,
                           .stride = b->width * 2,
                           .format = P_CARD_RGB565,
                           .generation = b->seq};
    }
    if (b->flags & 2)
      current_avatar = (p_card_image_t){.pixels = base + CARD_AVATAR_OFFSET,
                                        .bytes = CARD_AVATAR_BYTES,
                                        .width = 96,
                                        .height = 156,
                                        .stride = 192,
                                        .format = P_CARD_RGB565,
                                        .generation = b->seq};
  }
  next.pending_photo_generation = receiver.pending_photo;
  portENTER_CRITICAL(&published_lock);
  next.revision = published.revision + 1;
  published = next;
  photo = current_photo;
  avatar = current_avatar;
  published_bank = bank;
  for (unsigned i = 0; i < 2; i++)
    slot_generation[i] = store.banks[i].seq;
  portEXIT_CRITICAL(&published_lock);
}
static bool flash_erase(void *unused, uint32_t off, size_t n) {
  (void)unused;
  return !atomic_load(&halting) && partition &&
         partition->address == RESERVED_BASE && off <= P_CARD_STORE_BYTES &&
         n <= P_CARD_STORE_BYTES - off && off % 4096 == 0 && n % 4096 == 0 &&
         esp_partition_erase_range(partition, STORE_RELATIVE + off, n) ==
             ESP_OK;
}
static bool flash_write(void *unused, uint32_t off, const void *p, size_t n) {
  (void)unused;
  return !atomic_load(&halting) && partition &&
         partition->address == RESERVED_BASE && off <= P_CARD_STORE_BYTES &&
         n <= P_CARD_STORE_BYTES - off &&
         esp_partition_write(partition, STORE_RELATIVE + off, p, n) == ESP_OK;
}
static bool record(const uint8_t *p, size_t n, card_profile_t *out,
                   uint32_t *seq) {
  if (n != 224 || memcmp(p, "PCP4", 4) || le32(p + 220) != card_crc32(p, 220) ||
      !le32(p + 4))
    return false;
  memcpy(out, p + 8, sizeof *out);
  if (!memchr(out->name, 0, sizeof out->name) ||
      !memchr(out->title, 0, sizeof out->title) ||
      !memchr(out->intro, 0, sizeof out->intro) ||
      !memchr(out->avatar, 0, sizeof out->avatar) || out->img_mode > 1)
    return false;
  *seq = le32(p + 4);
  return true;
}
static void load_profile(card_profile_t *p) {
  memset(p, 0, sizeof *p);
  memcpy(p->name, "FoloToy", 7);
  memcpy(p->avatar, "avatar-01", 9);
  p->img_mode = 1;
  nvs_handle_t nvs;
  uint8_t bytes[1024];
  bool have = false;
  if (nvs_open_from_partition("nvs", "passport_card", NVS_READONLY, &nvs) ==
      ESP_OK) {
    for (unsigned i = 0; i < 2; i++) {
      size_t n = sizeof bytes;
      card_profile_t candidate;
      uint32_t seq = 0;
      const char *key = i ? "profile1" : "profile0";
      if (nvs_get_blob(nvs, key, bytes, &n) == ESP_OK &&
          record(bytes, n, &candidate, &seq) &&
          (!have || (int32_t)(seq - profile_sequence) > 0)) {
        *p = candidate;
        profile_sequence = seq;
        have = true;
      }
    }
    nvs_close(nvs);
  }
  // Default-demo profile v15 migration is read-only. Keep old namespace intact.
  if (!have && nvs_open_from_partition("nvs", "trae_cfg", NVS_READONLY, &nvs) ==
                   ESP_OK) {
    size_t n = sizeof bytes;
    if (nvs_get_blob(nvs, "profile", bytes, &n) == ESP_OK && n == 213 &&
        bytes[0] == 15) {
      if (memchr(bytes + 1, 0, 48))
        copy_text(p->name, sizeof p->name, (const char *)bytes + 1);
      if (memchr(bytes + 49, 0, 40))
        copy_text(p->title, sizeof p->title, (const char *)bytes + 49);
      if (memchr(bytes + 89, 0, 56))
        copy_text(p->intro, sizeof p->intro, (const char *)bytes + 89);
      if (memchr(bytes + 195, 0, 16)) {
        p_card_image_t image;
        if (p_card_builtin_avatar((const char *)bytes + 195, &image))
          copy_text(p->avatar, sizeof p->avatar, (const char *)bytes + 195);
      }
    }
    nvs_close(nvs);
  }
}
static bool save_profile(void *unused, const card_profile_t *p) {
  (void)unused;
  if (atomic_load(&halting))
    return false;
  uint8_t bytes[224] = {0};
  _Static_assert(sizeof(card_profile_t) <= 212, "profile record bounds");
  memcpy(bytes, "PCP4", 4);
  uint32_t seq = profile_sequence + 1;
  if (!seq)
    seq = 1;
  put32(bytes + 4, seq);
  memcpy(bytes + 8, p, sizeof *p);
  put32(bytes + 220, card_crc32(bytes, 220));
  nvs_handle_t nvs;
  if (nvs_open_from_partition("nvs", "passport_card", NVS_READWRITE, &nvs) !=
      ESP_OK)
    return false;
  esp_err_t error = nvs_set_blob(nvs, (seq & 1u) ? "profile1" : "profile0",
                                 bytes, sizeof bytes);
  if (error == ESP_OK)
    error = nvs_commit(nvs);
  nvs_close(nvs);
  if (error != ESP_OK)
    return false;
  profile_sequence = seq;
  return true;
}
static bool save_score(void *unused, const char *score, size_t len) {
  (void)unused;
  if (atomic_load(&halting) || len > P_RTTTL_MAX)
    return false;
  nvs_handle_t nvs;
  if (nvs_open_from_partition("nvs", "passport_card", NVS_READWRITE, &nvs) !=
      ESP_OK)
    return false;
  esp_err_t error;
  if (!len) {
    error = nvs_erase_key(nvs, "boot_rtttl");
    if (error == ESP_ERR_NVS_NOT_FOUND)
      error = ESP_OK;
  } else {
    error = nvs_set_blob(nvs, "boot_rtttl", score, len);
  }
  if (error == ESP_OK)
    error = nvs_commit(nvs);
  nvs_close(nvs);
  if (error != ESP_OK)
    return false;
  portENTER_CRITICAL(&published_lock);
  if (len)
    memcpy(pending_score, score, len);
  pending_score_len = len;
  score_update_pending = true;
  score_preview_pending = len > 0;
  portEXIT_CRITICAL(&published_lock);
  return true;
}
static void request_installer(void *unused) { (void)unused; atomic_store(&installer_requested, true); }
static void notify(void *unused, uint8_t type, uint8_t status) {
  (void)unused;
  bool before = failed;
  if (status >= CARD_FRAME)
    failed = true;
  else if (status == CARD_DONE)
    failed = false;
  if (before != failed)
    publish(NULL);
  card_ble_notify(type, status);
}
static void decode_task(void *unused) {
  (void)unused;
  uint16_t w = 0, h = 0;
  int status = card_decode_image(&store, job_avatar, &w, &h);
  xSemaphoreTake(engine, portMAX_DELAY);
  if (atomic_load(&halting))
    card_rx_disconnect(&receiver);
  card_rx_image_done(&receiver, status, w, h);
  xSemaphoreGive(engine);
  vTaskDelete(NULL);
}
static void start_decode(void *unused, bool is_avatar, uint32_t session) {
  (void)unused;
  (void)session;
  job_avatar = is_avatar;
  if (xTaskCreate(decode_task, "card_decode", 4096, NULL, 3, NULL) != pdPASS)
    card_rx_image_done(&receiver, CARD_DECODE, 0, 0);
}
static void input(void *unused, const uint8_t *p, size_t n) {
  (void)unused;
  atomic_store(&activity, true);
  xSemaphoreTake(engine, portMAX_DELAY);
  card_rx_feed(&receiver, p, n, now_ms());
  xSemaphoreGive(engine);
}
static void connection_changed(void *unused, bool connected) {
  (void)unused;
  atomic_store(&activity, true);
  xSemaphoreTake(engine, portMAX_DELAY);
  if (connected)
    card_rx_connect(&receiver);
  else
    card_rx_disconnect(&receiver);
  xSemaphoreGive(engine);
}
static void poll(void *unused) {
  (void)unused;
  if (!atomic_load(&loaded) || xSemaphoreTake(engine, 0) != pdTRUE)
    return;
  card_rx_tick(&receiver, now_ms());
  uint32_t generation = atomic_exchange(&presented, 0);
  if (generation)
    card_rx_presented(&receiver, generation);
  xSemaphoreGive(engine);
}
bool p_card_init(void) {
  if (atomic_load(&loaded))
    return true;
  if (!engine)
    engine = xSemaphoreCreateMutex();
  if (!engine)
    return false;
  if (!timer) {
    const esp_timer_create_args_t args = {.callback = poll,
                                          .name = "card_poll"};
    if (esp_timer_create(&args, &timer) != ESP_OK)
      return false;
  }
  // Never erase default NVS on initialization failure, and never initialize the
  // protected identity partition with NVS (which could repair/erase pages).
  (void)nvs_flash_init();
  uint8_t mac[6] = {0};
  (void)esp_read_mac(mac, ESP_MAC_WIFI_STA);
  const esp_partition_t *id = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "legacy_cardid");
  const void *raw = NULL;
  esp_partition_mmap_handle_t id_map = 0;
  if (id && id->address == 0x356000 && id->size == 0x4000 &&
      esp_partition_mmap(id, 0, 0x4000, ESP_PARTITION_MMAP_DATA, &raw,
                         &id_map) == ESP_OK) {
    card_identity_and_link(raw,0x4000,mac,identity,binding_url,sizeof binding_url);
    esp_partition_munmap(id_map);
  } else
    card_identity_and_link(NULL,0,mac,identity,binding_url,sizeof binding_url);
  memset(&store, 0, sizeof store);
  store.active = store.staging = -1;
  partition =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "reserved");
  const void *memory = NULL;
  if (partition && partition->address == RESERVED_BASE &&
      partition->size >= STORE_RELATIVE + P_CARD_STORE_BYTES &&
      esp_partition_mmap(partition, STORE_RELATIVE, P_CARD_STORE_BYTES,
                         ESP_PARTITION_MMAP_DATA, &memory,
                         &mapping) == ESP_OK) {
    card_flash_t flash = {flash_erase, flash_write, NULL, memory,
                          P_CARD_STORE_BYTES};
    (void)card_store_init(&store, flash);
  }
  uint8_t old_header[8];
  if (esp_flash_read(NULL, old_header, 0x310000, sizeof old_header) == ESP_OK &&
      !memcmp(old_header, "JPG1", 4) && le32(old_header + 4) > 0 &&
      le32(old_header + 4) <= P_CARD_JPEG_MAX)
    legacy_photo = true;
  card_profile_t profile;
  load_profile(&profile);
  if (!strcmp(profile.avatar, "custom") &&
      (store.active < 0 || !(store.banks[store.active].flags & 2)))
    memcpy(profile.avatar, "avatar-01", 10);
  card_rx_ops_t ops = {save_profile, notify, start_decode, publish, NULL,
                       request_installer, save_score};
  card_rx_init(&receiver, &store, &profile, ops);
  publish(NULL);
  atomic_store(&loaded, true);
  return true;
}
bool p_card_start(void) {
  if (!p_card_init())
    return false;
  atomic_store(&halting, false);
  atomic_store(&installer_requested, false);
  esp_err_t timer_status = esp_timer_start_periodic(timer, 100000);
  if (timer_status != ESP_OK && timer_status != ESP_ERR_INVALID_STATE)
    return false;
  char sn[25] = {0};
  memcpy(sn, identity + 2, 24);
  bool ok = card_ble_start(
      identity, sn, (card_ble_callbacks_t){input, connection_changed, NULL});
  if (!ok) {
    atomic_store(&halting, true);
  atomic_store(&installer_requested, false);
    (void)esp_timer_stop(timer);
    portENTER_CRITICAL(&published_lock);
    published.error = true;
    published.revision++;
    portEXIT_CRITICAL(&published_lock);
  }
  return ok;
}
bool p_card_stop(void) {
  if (!atomic_load(&loaded))
    return true;
  atomic_store(&halting, true);
  card_ble_quiet();
  if (xSemaphoreTake(engine, pdMS_TO_TICKS(50)) != pdTRUE)
    return false;
  card_rx_disconnect(&receiver);
  atomic_store(&presented, 0);
  bool busy = receiver.decoding;
  xSemaphoreGive(engine);
  if (busy)
    return false;
  bool stopped = card_ble_stop();
  if (stopped)
    (void)esp_timer_stop(timer);
  return stopped;
}
void p_card_snapshot(p_card_info_t *out) {
  if (!out)
    return;
  portENTER_CRITICAL(&published_lock);
  *out = published;
  portEXIT_CRITICAL(&published_lock);
  out->ble_ready = card_ble_ready();
  out->ble_error = card_ble_failed();
}
bool p_card_busy(void) {
  if (!atomic_load(&loaded))
    return false;
  portENTER_CRITICAL(&published_lock);
  bool busy = published.receiving || published.decoding ||
              published.pending_photo_generation;
  portEXIT_CRITICAL(&published_lock);
  return busy;
}
bool p_card_take_activity(void) { return atomic_exchange(&activity, false); }
bool p_card_take_installer_request(void) { return atomic_exchange(&installer_requested, false); }
size_t p_card_load_boot_score(char *out, size_t cap) {
  if (!out || !cap)
    return 0;
  (void)nvs_flash_init();
  nvs_handle_t nvs;
  size_t n = cap < P_RTTTL_MAX ? cap : P_RTTTL_MAX;
  bool found = false;
  if (nvs_open_from_partition("nvs", "passport_card", NVS_READONLY, &nvs) ==
      ESP_OK) {
    if (nvs_get_blob(nvs, "boot_rtttl", out, &n) == ESP_OK && n > 0)
      found = true;
    nvs_close(nvs);
  }
  if (!found)
    return 0;
  bool has_notes = false;
  if (!p_rtttl_valid(out, n, &has_notes) || !has_notes)
    return 0;
  return n;
}
bool p_card_take_score_update(char *out, size_t cap, size_t *out_len,
                              bool *preview) {
  if (!out || !cap || !out_len)
    return false;
  bool have = false;
  size_t len = 0;
  bool play = false;
  portENTER_CRITICAL(&published_lock);
  if (score_update_pending) {
    have = true;
    len = pending_score_len;
    play = score_preview_pending;
    if (len && len <= cap)
      memcpy(out, pending_score, len);
    else if (len > cap)
      len = 0;
    score_update_pending = false;
    score_preview_pending = false;
  }
  portEXIT_CRITICAL(&published_lock);
  if (!have)
    return false;
  *out_len = len;
  if (preview)
    *preview = play && len > 0;
  return true;
}
bool p_card_photo_acquire(p_card_image_t *out) {
  if (!out || !atomic_load(&loaded))
    return false;
  portENTER_CRITICAL(&published_lock);
  bool ok = photo.pixels && published_bank >= 0;
  if (ok) {
    *out = photo;
    __atomic_fetch_add(&store.refs[published_bank], 1, __ATOMIC_ACQ_REL);
  }
  portEXIT_CRITICAL(&published_lock);
  return ok;
}
bool p_card_avatar(const char *name, p_card_image_t *out) {
  if (!name || !out)
    return false;
  if (strcmp(name, "custom"))
    return p_card_builtin_avatar(name, out);
  if (!atomic_load(&loaded))
    return false;
  portENTER_CRITICAL(&published_lock);
  bool ok = avatar.pixels && published_bank >= 0;
  if (ok) {
    *out = avatar;
    __atomic_fetch_add(&store.refs[published_bank], 1, __ATOMIC_ACQ_REL);
  }
  portEXIT_CRITICAL(&published_lock);
  return ok;
}
void p_card_photo_release(uint32_t generation) {
  if (!generation || !atomic_load(&loaded))
    return;
  portENTER_CRITICAL(&published_lock);
  for (unsigned i = 0; i < 2; i++)
    if (slot_generation[i] == generation &&
        __atomic_load_n(&store.refs[i], __ATOMIC_ACQUIRE)) {
      __atomic_fetch_sub(&store.refs[i], 1, __ATOMIC_ACQ_REL);
      break;
    }
  portEXIT_CRITICAL(&published_lock);
}
void p_card_photo_presented(uint32_t generation) {
  if (atomic_load(&loaded) && generation)
    atomic_store(&presented, generation);
}
