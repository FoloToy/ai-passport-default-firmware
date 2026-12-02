/* Compile the actual BSP, substituting only external driver boundaries.
 * Every scenario runs in a fresh process: there is no test-only BSP reset API. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "bsp_audio.h"
#include "bsp_i2c.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8311_codec.h"

enum phase { NONE, BUS, CTRL, CHANNELS, PARTIAL_CHANNELS, TX_INIT, RX_INIT, TX_ENABLE, RX_ENABLE,
             DATA, GPIO, CODEC, DEVICE, PHASE_COUNT };
static const char *names[] = {"success", "bus", "control", "channels", "partial-channels", "tx-init",
    "rx-init", "tx-enable", "rx-enable", "data", "gpio", "codec", "device"};
static enum phase fail_phase;
struct resource { int live, created, deleted; };
static struct resource ctrl_res, data_res, gpio_res, codec_res, dev_res, chan_res;
struct mock_i2s_channel { int state; };
static struct mock_i2s_channel tx, rx;
static audio_codec_ctrl_if_t ctrl;
static audio_codec_data_if_t data;
static audio_codec_gpio_if_t gpio_if;
static audio_codec_if_t codec;
static int device, invalid_calls, open_calls, close_calls, write_calls, read_calls;
static bool stream_open;
static int dac_volume,volume_read_error,volume_drop_write;
static int fail_partial_open, fail_close_count, close_attempts, premature_open_reuse;
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: %s [%s]\n", __FILE__, __LINE__, #cond, names[fail_phase]); \
    exit(1); } } while (0)
static void acquire(struct resource *r) { CHECK(!r->live); r->live++; r->created++; }
static void release(struct resource *r) {
    if (r->live != 1) { invalid_calls++; return; }
    r->live--; r->deleted++;
}
const char *esp_err_to_name(esp_err_t error) { (void)error; return "injected"; }
void audio_test_log(const char *tag, const char *format, ...) { (void)tag; (void)format; }
esp_err_t bsp_i2c_init(void) { return fail_phase == BUS ? ESP_FAIL : ESP_OK; }
i2c_master_bus_handle_t bsp_i2c_bus(void) { return &device; }
const audio_codec_ctrl_if_t *audio_codec_new_i2c_ctrl(audio_codec_i2c_cfg_t *cfg) {
    CHECK(cfg->bus_handle == &device);
    if (fail_phase == CTRL) return NULL;
    acquire(&ctrl_res); return &ctrl;
}
int audio_codec_delete_ctrl_if(const audio_codec_ctrl_if_t *p) {
    CHECK(p == &ctrl); CHECK(!codec_res.live); release(&ctrl_res); return 0;
}
esp_err_t i2s_new_channel(const i2s_chan_config_t *cfg, i2s_chan_handle_t *out_tx,
                         i2s_chan_handle_t *out_rx) {
    (void)cfg;
    if (fail_phase == CHANNELS) return ESP_FAIL;
    /* A leaked channel prevents the next initialization, just like the sole port. */
    if (tx.state || rx.state) return ESP_ERR_INVALID_STATE;
    tx.state = 1; chan_res.live++; chan_res.created++; *out_tx = &tx;
    // IDF 5.5.3 publishes TX before allocating RX and retains it if RX fails.
    if (fail_phase == PARTIAL_CHANNELS) return ESP_FAIL;
    rx.state = 1; chan_res.live++; chan_res.created++;
    *out_rx = &rx; return ESP_OK;
}
esp_err_t i2s_channel_init_std_mode(i2s_chan_handle_t ch, const i2s_std_config_t *cfg) {
    (void)cfg; CHECK(ch == &tx || ch == &rx); CHECK(ch->state == 1);
    if (fail_phase == (ch == &tx ? TX_INIT : RX_INIT)) return ESP_FAIL;
    ch->state = 2; return ESP_OK;
}
esp_err_t i2s_channel_enable(i2s_chan_handle_t ch) {
    CHECK(ch == &tx || ch == &rx);
    if (ch->state != 2) { invalid_calls++; return ESP_ERR_INVALID_STATE; }
    if (fail_phase == (ch == &tx ? TX_ENABLE : RX_ENABLE)) return ESP_FAIL;
    ch->state = 3; return ESP_OK;
}
esp_err_t i2s_channel_disable(i2s_chan_handle_t ch) {
    CHECK(ch == &tx || ch == &rx);
    if (ch->state != 3) { invalid_calls++; return ESP_ERR_INVALID_STATE; }
    ch->state = 2; return ESP_OK;
}
esp_err_t i2s_del_channel(i2s_chan_handle_t ch) {
    CHECK(ch == &tx || ch == &rx); CHECK(!data_res.live);
    if (ch->state != 1 && ch->state != 2) { invalid_calls++; return ESP_ERR_INVALID_STATE; }
    ch->state = 0; chan_res.live--; chan_res.deleted++; return ESP_OK;
}
const audio_codec_data_if_t *audio_codec_new_i2s_data(audio_codec_i2s_cfg_t *cfg) {
    CHECK(cfg->tx_handle == &tx && cfg->rx_handle == &rx);
    if (fail_phase == DATA) return NULL;
    acquire(&data_res); return &data;
}
int audio_codec_delete_data_if(const audio_codec_data_if_t *p) {
    CHECK(p == &data); CHECK(!dev_res.live); release(&data_res); return 0;
}
const audio_codec_gpio_if_t *audio_codec_new_gpio(void) {
    if (fail_phase == GPIO) return NULL;
    acquire(&gpio_res); return &gpio_if;
}
int audio_codec_delete_gpio_if(const audio_codec_gpio_if_t *p) {
    CHECK(p == &gpio_if); CHECK(!codec_res.live); release(&gpio_res); return 0;
}
const audio_codec_if_t *es8311_codec_new(es8311_codec_cfg_t *cfg) {
    CHECK(cfg->ctrl_if == &ctrl); CHECK(ctrl_res.live);
    if (fail_phase == CODEC || !cfg->gpio_if) return NULL;
    CHECK(cfg->gpio_if == &gpio_if); CHECK(gpio_res.live);
    acquire(&codec_res); return &codec;
}
int audio_codec_delete_codec_if(const audio_codec_if_t *p) {
    CHECK(p == &codec); CHECK(!dev_res.live); CHECK(ctrl_res.live && gpio_res.live);
    release(&codec_res); return 0;
}
esp_codec_dev_handle_t esp_codec_dev_new(esp_codec_dev_cfg_t *cfg) {
    CHECK(cfg->codec_if == &codec && cfg->data_if == &data);
    if (fail_phase == DEVICE) return NULL;
    acquire(&dev_res); return &device;
}
int esp_codec_dev_open(esp_codec_dev_handle_t dev, esp_codec_dev_sample_info_t *cfg) {
    CHECK(dev == &device && dev_res.live); CHECK(cfg->sample_rate > 0);
    if(stream_open) {open_calls++;premature_open_reuse++;return 0;}
    CHECK(tx.state == 3 && rx.state == 3);
    /* The real codec's initial reconfiguration disables the running channels. */
    CHECK(i2s_channel_disable(&tx) == ESP_OK && i2s_channel_disable(&rx) == ESP_OK);
    CHECK(i2s_channel_enable(&tx) == ESP_OK && i2s_channel_enable(&rx) == ESP_OK);
    stream_open = true; open_calls++;
    // Real esp_codec_dev_open sets flags and enables data before codec format/
    // enable can fail; a subsequent open would then return success too early.
    if(fail_partial_open>0) {fail_partial_open--;return ESP_FAIL;}
    return 0;
}
int esp_codec_dev_close(esp_codec_dev_handle_t dev) {
    CHECK(dev == &device && dev_res.live); CHECK(stream_open);close_attempts++;
    if(fail_close_count>0) {fail_close_count--;return ESP_FAIL;}
    CHECK(i2s_channel_disable(&tx) == ESP_OK && i2s_channel_disable(&rx) == ESP_OK);
    stream_open = false; close_calls++; return 0;
}
int esp_codec_dev_set_in_gain(esp_codec_dev_handle_t dev, float gain) {
    CHECK(dev == &device && stream_open); CHECK(gain == 30.0f); return 0;
}
int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t dev, int vol) {
    CHECK(dev == &device && stream_open); CHECK(vol >= 0 && vol <= 100);
    // Match actual set_out_vol's bug: reportOK even if its codec write failed.
    if(!volume_drop_write)dac_volume=vol?98+vol:6;
    return 0;
}
int esp_codec_dev_read_reg(esp_codec_dev_handle_t dev,int reg,int *val) {
    CHECK(dev==&device&&stream_open&&reg==0x32&&val);
    if(volume_read_error)return -1;
    *val=dac_volume;return 0;
}
int esp_codec_dev_write(esp_codec_dev_handle_t dev, void *pcm, int bytes) {
    CHECK(dev == &device && stream_open && pcm && bytes == 8); write_calls++; return 0;
}
int esp_codec_dev_read(esp_codec_dev_handle_t dev, void *pcm, int bytes) {
    CHECK(dev == &device && stream_open && pcm && bytes == 8); read_calls++; return 0;
}
static void check_released(struct resource *r) { CHECK(r->live == 0); CHECK(r->created == r->deleted); }
static void exercise_stream(void) {
    unsigned char pcm[8] = {0};
    CHECK(bsp_audio_set_format(16000, 16, 1) == ESP_OK);
    CHECK(bsp_audio_set_format(16000, 16, 1) == ESP_OK);
    CHECK(open_calls == 1 && close_calls == 0);
    CHECK(bsp_audio_write(pcm, sizeof(pcm)) == ESP_OK);
    CHECK(bsp_audio_read(pcm, sizeof(pcm)) == ESP_OK);
    CHECK(write_calls == 1 && read_calls == 1);
    CHECK(bsp_audio_set_volume(50) == ESP_OK);
    CHECK(bsp_audio_set_volume(101) == ESP_ERR_INVALID_ARG);
    CHECK(bsp_audio_set_format(8000, 16, 1) == ESP_OK);
    CHECK(open_calls == 2 && close_calls == 1);
    CHECK(bsp_audio_close() == ESP_OK);
    CHECK(bsp_audio_close() == ESP_OK);
    CHECK(close_calls == 2);
    CHECK(bsp_audio_set_volume(50) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_audio_set_format(16000, 16, 1) == ESP_OK);
    CHECK(open_calls == 3);
    CHECK(bsp_audio_close() == ESP_OK);
}
static void scenario(enum phase phase) {
    fail_phase = phase;
    if (phase != NONE) {
        CHECK(bsp_audio_init() != ESP_OK);
        check_released(&ctrl_res); check_released(&data_res); check_released(&gpio_res);
        check_released(&codec_res); check_released(&dev_res); check_released(&chan_res);
        CHECK(!tx.state && !rx.state && invalid_calls == 0);
        CHECK(bsp_audio_set_format(16000, 16, 1) == ESP_ERR_INVALID_STATE);
        fail_phase = NONE;
    }
    CHECK(bsp_audio_init() == ESP_OK);
    CHECK(ctrl_res.live == 1 && data_res.live == 1 && gpio_res.live == 1);
    CHECK(codec_res.live == 1 && dev_res.live == 1 && chan_res.live == 2);
    int created = ctrl_res.created + chan_res.created + data_res.created + gpio_res.created
        + codec_res.created + dev_res.created;
    CHECK(bsp_audio_init() == ESP_OK);
    CHECK(created == ctrl_res.created + chan_res.created + data_res.created + gpio_res.created
        + codec_res.created + dev_res.created);
    exercise_stream(); CHECK(invalid_calls == 0);
}
static void close_retry(void) {
    CHECK(bsp_audio_init()==ESP_OK);CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);
    fail_close_count=1;CHECK(bsp_audio_close()!=ESP_OK);CHECK(stream_open);
    CHECK(bsp_audio_close()==ESP_OK);CHECK(!stream_open&&close_attempts==2);
    CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);CHECK(!premature_open_reuse);CHECK(bsp_audio_close()==ESP_OK);
}
static void format_close_retry(void) {
    CHECK(bsp_audio_init()==ESP_OK);CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);
    fail_close_count=2;CHECK(bsp_audio_set_format(8000,16,1)!=ESP_OK);CHECK(open_calls==1);
    CHECK(bsp_audio_set_format(8000,16,1)!=ESP_OK);CHECK(open_calls==1);
    CHECK(bsp_audio_set_format(8000,16,1)==ESP_OK);CHECK(open_calls==2&&!premature_open_reuse);
    CHECK(bsp_audio_close()==ESP_OK);
}
static void partial_open_rollback(void) {
    CHECK(bsp_audio_init()==ESP_OK);fail_partial_open=1;
    CHECK(bsp_audio_set_format(16000,16,1)!=ESP_OK);
    CHECK(!stream_open&&close_calls==1);
    CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);CHECK(open_calls==2&&!premature_open_reuse);
    CHECK(bsp_audio_close()==ESP_OK);
}
static void partial_open_failed_rollback(void) {
    CHECK(bsp_audio_init()==ESP_OK);fail_partial_open=1;fail_close_count=3;
    CHECK(bsp_audio_set_format(16000,16,1)!=ESP_OK);CHECK(stream_open);
    CHECK(bsp_audio_close()!=ESP_OK);CHECK(bsp_audio_set_format(16000,16,1)!=ESP_OK);
    CHECK(open_calls==1&&stream_open);
    CHECK(bsp_audio_close()==ESP_OK);CHECK(!stream_open&&close_attempts==4);
    CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);CHECK(open_calls==2&&!premature_open_reuse);
    CHECK(bsp_audio_close()==ESP_OK);
}
static void verified_volume(void) {
    CHECK(bsp_audio_init()==ESP_OK);CHECK(bsp_audio_set_format(16000,16,1)==ESP_OK);
    for(unsigned v=0;v<=100;v++)CHECK(bsp_audio_set_volume(v)==ESP_OK);
    CHECK(bsp_audio_set_volume(95)==ESP_OK&&dac_volume==0xc1);
    volume_drop_write=1;CHECK(bsp_audio_set_volume(50)!=ESP_OK);CHECK(dac_volume==0xc1);
    volume_drop_write=0;volume_read_error=1;CHECK(bsp_audio_set_volume(95)!=ESP_OK);
    volume_read_error=0;CHECK(bsp_audio_set_volume(50)==ESP_OK&&dac_volume==0x94);
    CHECK(bsp_audio_close()==ESP_OK);
}
int main(void) {
    int failures = 0;
    for (enum phase phase = NONE; phase < PHASE_COUNT; phase++) {
        fflush(NULL);
        pid_t child = fork(); CHECK(child >= 0);
        if (!child) { scenario(phase); exit(0); }
        int status = 0; CHECK(waitpid(child, &status, 0) == child);
        if (!WIFEXITED(status) || WEXITSTATUS(status)) { failures++; fprintf(stderr, "FAIL %s\n", names[phase]); }
        else printf("PASS %s\n", names[phase]);
    }
    void (*stream_tests[])(void)={close_retry,format_close_retry,partial_open_rollback,partial_open_failed_rollback,verified_volume};
    const char *stream_names[]={"failed-close-retried","format-close-retried","partial-open-rollback","partial-open-rollback-close-retry","codec-volume-write-readback-retry"};
    for(unsigned i=0;i<sizeof stream_tests/sizeof stream_tests[0];i++) {
        fflush(NULL);pid_t child=fork();CHECK(child>=0);
        if(!child){stream_tests[i]();CHECK(!invalid_calls);exit(0);}
        int status=0;CHECK(waitpid(child,&status,0)==child);
        if(!WIFEXITED(status)||WEXITSTATUS(status)){failures++;fprintf(stderr,"FAIL %s\n",stream_names[i]);}
        else printf("PASS %s\n",stream_names[i]);
    }
    return failures ? 1 : 0;
}
