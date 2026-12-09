#include "passport_audio.h"
#include "passport_chime.h"
#include "passport_boot_audio.h"
#include "passport_rtttl.h"
#include "passport_duel.h"
#include "hr_core.h"
#include "bsp_audio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <math.h>
#include <stdatomic.h>
#include <string.h>

_Static_assert(HR_AUDIO == P_AUDIO_BYTES && HR_SAMPLES == 320, "radio audio contract");
_Static_assert(P_BOOT_AUDIO_HZ == P_CHIME_HZ && P_BOOT_AUDIO_CHUNK == HR_SAMPLES,
               "local audio shares the 16 kHz / 320-sample stream");
typedef struct { uint8_t data[P_AUDIO_BYTES]; uint32_t generation, at; } audio_frame_t;
typedef struct {
    bool room, paused, chime, boot, rtttl, duel, duel_shake, ab_listen;
    uint8_t cue;
    uint32_t duel_go, duel_id;
    uint8_t volume, chime_volume, shake_volume;
    uint32_t shake_at;
    uint32_t tx, rx, chime_serial, pause_serial, boot_at;
} audio_control_t;
static uint32_t ab_voiced_ms;
static int32_t ab_peak_cdbfs = -9600;
static uint16_t ab_level;
static bool ab_err;
static char boot_score[P_RTTTL_MAX], active_score[P_RTTTL_MAX], worker_score[P_RTTTL_MAX];
static size_t boot_score_len, active_score_len;
extern const unsigned p_duel_clip_samples[4];
extern const uint8_t *const p_duel_clip[4];
static uint32_t heard_id,heard_at;
static portMUX_TYPE control_lock = portMUX_INITIALIZER_UNLOCKED;
static audio_control_t control = {.volume=50};
static QueueHandle_t tx_frames, rx_frames, errors;
static atomic_bool ready, active;
static atomic_uint finished_chime, pause_ack;
static atomic_flag init_lock = ATOMIC_FLAG_INIT;

// Radio receive timestamps and audio frame timestamps must share one epoch.
static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time()/1000); }
static audio_control_t snapshot(void) {
    portENTER_CRITICAL(&control_lock);
    audio_control_t c=control;
    portEXIT_CRITICAL(&control_lock);
    return c;
}
void p_audio_duel_plan(bool enabled,uint32_t go,bool shake) {
    portENTER_CRITICAL(&control_lock);
    if(control.duel!=enabled || (enabled && (control.duel_go!=go || control.duel_shake!=shake))) {
        control.duel=enabled;control.duel_go=go;control.duel_shake=shake;control.duel_id++;heard_id=control.duel_id-1;
    }
    portEXIT_CRITICAL(&control_lock);
}
bool p_audio_duel_onset(uint32_t go,uint32_t *at) {
    portENTER_CRITICAL(&control_lock);
    bool valid=control.duel && control.duel_go==go && heard_id==control.duel_id;
    if(valid)*at=heard_at;
    portEXIT_CRITICAL(&control_lock);
    return valid;
}
typedef struct {uint32_t id;unsigned stage,offset;int predictor,index;} cue_player_t;
/* Stages 0..2 are the spoken 3-2-1; stage 3 is "go" (spoken, or a PK whistle);
 * stage 4 is the PK's closing whistle. */
static bool duel_stream(audio_control_t c,cue_player_t *player,int16_t *pcm) {
    uint32_t now=now_ms();
    int32_t elapsed=(int32_t)(now-(c.duel_go-3000));
    const int32_t closing=3000+(int32_t)P_DUEL_SHAKE_MS;
    unsigned stage;
    if(elapsed>=0&&elapsed<4000)stage=(unsigned)elapsed/1000;
    else if(c.duel_shake&&elapsed>=closing&&elapsed<closing+1000)stage=4;
    else {vTaskDelay(pdMS_TO_TICKS(5));return true;}
    if(player->id!=c.duel_id || player->stage!=stage+1)
        *player=(cue_player_t){.id=c.duel_id,.stage=stage+1};
    p_cue_t cue=!c.duel_shake||stage<3?P_CUE_NONE:stage==3?P_CUE_WHISTLE:P_CUE_FINAL;
    unsigned total=cue?p_cue_samples(cue):p_duel_clip_samples[stage];
    unsigned n=total>player->offset?total-player->offset:0;
    if(!n){vTaskDelay(pdMS_TO_TICKS(5));return true;}
    if(n>HR_SAMPLES)n=HR_SAMPLES;
    bool onset=stage==3 && !player->offset;
    if(cue){n=p_cue_render(cue,player->offset,pcm,n);player->offset+=n;if(!n)return true;}
    else for(unsigned i=0;i<n;i++) {
        unsigned j=player->offset++;
        unsigned code=(p_duel_clip[stage][j/2]>>((j%2)*4))&15;
        pcm[i]=(int16_t)hr_ima_sample(code,&player->predictor,&player->index);
    }
    audio_control_t live=snapshot();
    if(!live.duel || live.duel_id!=c.duel_id || live.paused || live.chime_serial!=c.chime_serial)return true;
    uint32_t at=now_ms();
    if(bsp_audio_write(pcm,n*sizeof(*pcm))!=ESP_OK)return false;
    if(onset){
        portENTER_CRITICAL(&control_lock);
        if(control.duel && control.duel_id==c.duel_id){heard_at=at;heard_id=c.duel_id;}
        portEXIT_CRITICAL(&control_lock);
    }
    return true;
}
static bool boot_expired(audio_control_t c) {
    return c.boot && !c.rtttl && (uint32_t)(now_ms()-c.boot_at)>=3300u;
}
static bool local_requested(audio_control_t c) {
    return c.chime && !boot_expired(c) && c.chime_serial != atomic_load(&finished_chime);
}
static audio_control_t expire_boot(audio_control_t c) {
    if(!c.chime || !boot_expired(c))return c;
    portENTER_CRITICAL(&control_lock);
    // A new alarm/boot may have replaced this snapshot. Expire only the
    // matching boot serial, leaving the sole worker's close ownership intact.
    if(control.boot && control.chime_serial==c.chime_serial && boot_expired(control)) {
        control.boot=false;control.chime=false;control.chime_serial++;
    }
    c=control;
    portEXIT_CRITICAL(&control_lock);
    return c;
}
static bool eligible(audio_control_t c, uint32_t generation, bool tx) {
    return c.room && !c.paused && !c.duel && !local_requested(c) && generation &&
        (tx ? c.tx == generation : !c.tx && c.rx == generation);
}
static const int8_t shake_loop[] = {
#include "passport_shake_audio.inc"
};
static bool shake_requested(audio_control_t c) {
    return c.shake_volume && !c.room && !c.duel && !c.paused && !local_requested(c) &&
           (uint32_t)(now_ms()-c.shake_at)<120;
}
void p_audio_shake(bool moving, uint8_t volume) {
    uint32_t at=now_ms();
    portENTER_CRITICAL(&control_lock);
    control.shake_volume=moving && !control.paused ? (volume>100 ? 100 : volume) : 0;
    control.shake_at=at;
    portEXIT_CRITICAL(&control_lock);
}
static int32_t ab_meter_frame(const int16_t *samples, size_t n, int32_t *out_peak_cdbfs) {
    if(!samples || !n) {
        if(out_peak_cdbfs)*out_peak_cdbfs=-9600;
        return -9600;
    }
    int64_t sum=0;
    for(size_t i=0;i<n;i++) sum+=samples[i];
    double mean=(double)sum/(double)n;
    double sq_sum=0.0, peak=0.0;
    for(size_t i=0;i<n;i++) {
        double c=(double)samples[i]-mean;
        double a=fabs(c);
        sq_sum+=c*c;
        if(a>peak)peak=a;
    }
    double rms_norm=sqrt(sq_sum/(double)n)/32768.0;
    double peak_norm=peak/32768.0;
    int32_t rms=(rms_norm<=1e-6)?-9600:(int32_t)lround(2000.0*log10(rms_norm));
    int32_t pk=(peak_norm<=1e-6)?-9600:(int32_t)lround(2000.0*log10(peak_norm));
    if(rms<-9600)rms=-9600;
    if(rms>0)rms=0;
    if(pk<-9600)pk=-9600;
    if(pk>0)pk=0;
    if(out_peak_cdbfs)*out_peak_cdbfs=pk;
    return rms;
}
static void report(bool failed) {
    (void)xQueueOverwrite(errors,&failed);
    if(failed) ESP_LOGW("passport_audio","Audio unavailable");
}
static void discard(QueueHandle_t queue, unsigned count) {
    audio_frame_t ignored;
    while(count-- && xQueueReceive(queue,&ignored,0)==pdTRUE) {}
}

/* This is the sole codec owner. Public APIs only publish controls/frames; there
 * is never a simultaneous capture/playback/open/close from another task. */
static void worker(void *unused) {
    (void)unused;
    int16_t pcm[HR_SAMPLES];
    bool initialized=false, opened=false, local_chime=false, local_boot=false, local_rtttl=false, closing=false;
    p_cue_t local_cue=P_CUE_NONE;
    p_boot_audio_t boot_audio={0};
    p_rtttl_player_t rtttl_player={0};
    cue_player_t cues={0};
    uint32_t seen_chime=0, offset=0, last_tx=0, last_rx=0;
    uint32_t retry_at=0;
    unsigned shake_offset=0;
    unsigned mode=0, previous_volume=101;
    for(;;) {
        audio_control_t c=expire_boot(snapshot());
        // Retain ownership after a failed close. In particular, never tell a
        // power manager that the codec is asleep merely because close failed.
        if(closing) {
            if(bsp_audio_close()!=ESP_OK) {
                atomic_store(&active,true);vTaskDelay(pdMS_TO_TICKS(10));continue;
            }
            opened=false;closing=false;mode=0;previous_volume=101;
        }
        if(c.chime_serial!=seen_chime) {
            seen_chime=c.chime_serial; local_chime=c.chime && c.chime_volume>0;
            local_boot=c.boot;local_rtttl=c.rtttl;
            local_cue=(c.boot||c.rtttl)?P_CUE_NONE:(p_cue_t)c.cue;
            boot_audio=(p_boot_audio_t){0};offset=0;
            if(local_chime && local_rtttl) {
                size_t score_len=0;
                portENTER_CRITICAL(&control_lock);
                score_len=active_score_len;
                if(score_len>sizeof worker_score)score_len=sizeof worker_score;
                if(score_len)memcpy(worker_score,active_score,score_len);
                portEXIT_CRITICAL(&control_lock);
                p_rtttl_player_init(&rtttl_player,worker_score,score_len);
            }
        }
        if(c.paused) {
            local_chime=false;
            discard(tx_frames,4); discard(rx_frames,8);
            bool closed=!opened || bsp_audio_close()==ESP_OK;
            if(closed)opened=false;
            else {closing=true;report(true);}
            mode=0; last_tx=last_rx=0; previous_volume=101;
            atomic_store(&active,!closed);
            if(closed) atomic_store(&pause_ack,c.pause_serial);
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        bool shaking=shake_requested(c);
        unsigned wanted=local_chime ? (local_boot ? 4u : 3u) : c.duel ? 6u : c.room && c.tx ? 1u : c.room && c.rx ? 2u : shaking ? 5u : c.ab_listen ? 7u : 0u;
        bool warm=c.room || local_chime || shaking || c.ab_listen;
        if(!warm) {
            if(opened && bsp_audio_close()!=ESP_OK) {closing=true;report(true);}
            else opened=false;
            mode=0; last_tx=last_rx=0; previous_volume=101;
            discard(tx_frames,4); discard(rx_frames,8);
            atomic_store(&active,closing);
            vTaskDelay(pdMS_TO_TICKS(10)); continue;
        }
        // Reopen only at direction/generation changes, not every frame. The
        // IDF RX enable resets buffered mic DMA, so a newly granted PTT cannot
        // transmit audio captured during idle or a previous speaker's turn.
        bool boundary=opened && (wanted!=mode ||
            (wanted==1 && c.tx!=last_tx) || (wanted==2 && c.rx!=last_rx));
        if(boundary) {
            if(bsp_audio_close()!=ESP_OK) {
                closing=true;report(true);atomic_store(&active,true);continue;
            }
            opened=false; previous_volume=101;
        }
        uint32_t now=now_ms();
        bool stream_started=false;
        if(!opened) {
            if(retry_at && (int32_t)(now-retry_at)<0) {
                atomic_store(&active,false);vTaskDelay(pdMS_TO_TICKS(10));continue;
            }
            if(!initialized) initialized=bsp_audio_init()==ESP_OK;
            if(!initialized || bsp_audio_set_format(P_CHIME_HZ,16,1)!=ESP_OK) {
                closing=bsp_audio_close()!=ESP_OK;opened=closing;
                report(true);retry_at=now+500;
                atomic_store(&active,closing);vTaskDelay(pdMS_TO_TICKS(10));continue;
            }
            opened=true;stream_started=true;previous_volume=101;retry_at=0;
        }
        if(wanted==5 && (mode!=5 || stream_started))shake_offset=0;
        mode=wanted;last_tx=c.tx;last_rx=c.rx;
        unsigned volume=local_chime ? c.chime_volume : mode==5 ? c.shake_volume : (mode==2||mode==6) ? c.volume : 0;
        if(volume!=previous_volume) {
            if(bsp_audio_set_volume((uint8_t)volume)!=ESP_OK) {
                report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
                atomic_store(&active,closing);continue;
            }
            previous_volume=volume;
        }
        // Main suppresses PTT while audio_error is set. Clear a transient
        // room failure after a fully configured warm stream, without waiting
        // for PTT or a separate chime test to make recovery possible.
        if(stream_started && c.room && !local_chime)report(false);
        if(local_chime) {
            discard(tx_frames,4);discard(rx_frames,8);
            size_t count;
            if(local_rtttl) {
                count=p_rtttl_player_next(&rtttl_player,pcm,HR_SAMPLES);
                if(!count) {
                    local_chime=false;atomic_store(&finished_chime,seen_chime);report(false);
                    continue;
                }
            } else if(local_boot) count=p_boot_audio_next(&boot_audio,pcm,HR_SAMPLES);
            else if(local_cue) count=p_cue_render(local_cue,offset,pcm,HR_SAMPLES);
            else {
                count=P_CHIME_SAMPLES-offset;
                if(count>HR_SAMPLES)count=HR_SAMPLES;
                p_chime_samples(offset,pcm,count);
            }
            // Local assets have measured headroom: boot15272 peak, bell6151.
            // Reserve3.5dB DAC headroom at100%: boot×1.4, bell×3.5.
            // Gain is output-only: source bytes, room and mic stay intact.
            // Synthesized cues and RTTTL are rendered at output level already.
            for(size_t i=0;!local_cue && !local_rtttl && i<count;i++) {
                int32_t value=(int32_t)pcm[i]*7/(local_boot?5:2);
                if(value>INT16_MAX)value=INT16_MAX;
                if(value<INT16_MIN)value=INT16_MIN;
                pcm[i]=(int16_t)value;
            }
            // Configuration/volume I/O may have stalled past the boot window,
            // or an alarm/skip may have arrived. Never start a late old chunk.
            audio_control_t live=snapshot();
            if(live.chime_serial!=seen_chime || !local_requested(live))continue;
            atomic_store(&active,true);
            bool failed=!count || bsp_audio_write(pcm,count*sizeof(int16_t))!=ESP_OK;
            if(failed) {report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;}
            offset+=(uint32_t)count;
            bool done=local_rtttl ? rtttl_player.finished
                                  : offset>=(local_boot ? P_BOOT_AUDIO_SAMPLES : local_cue ? p_cue_samples(local_cue) : P_CHIME_SAMPLES);
            if(failed || done) {
                local_chime=false;atomic_store(&finished_chime,seen_chime);
                if(!failed)report(false);
            }
            continue;
        }
        if(mode==5) {
            if(!shake_requested(snapshot()))continue;
            for(unsigned i=0;i<HR_SAMPLES;i++) {
                pcm[i]=(int16_t)(shake_loop[shake_offset]*256);
                if(++shake_offset==sizeof(shake_loop))shake_offset=0;
            }
            atomic_store(&active,true);
            if(bsp_audio_write(pcm,sizeof pcm)!=ESP_OK) {
                report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
            }
            continue;
        }
        if(mode==6) {
            if(!duel_stream(c,&cues,pcm)){
                report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
            }
            continue;
        }
        if(mode==7) {
            if(!snapshot().ab_listen) {atomic_store(&active,false);continue;}
            atomic_store(&active,true);
            if(bsp_audio_read(pcm,sizeof pcm)!=ESP_OK) {
                portENTER_CRITICAL(&control_lock);
                ab_err=true;ab_level=0;
                portEXIT_CRITICAL(&control_lock);
                report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
                continue;
            }
            int32_t peak=-9600;
            int32_t rms=ab_meter_frame(pcm,HR_SAMPLES,&peak);
            uint16_t lvl=(rms<=-6000)?0u:(rms>=-1200)?1000u:(uint16_t)(((rms+6000)*1000)/4800);
            portENTER_CRITICAL(&control_lock);
            if(control.ab_listen) {
                ab_level=lvl;
                if(rms>=-4200)ab_voiced_ms+=20u;
                if(peak>ab_peak_cdbfs)ab_peak_cdbfs=peak;
            }
            portEXIT_CRITICAL(&control_lock);
            continue;
        }
        if(mode==1) {
            if(!eligible(snapshot(),c.tx,true)) {atomic_store(&active,false);continue;}
            discard(rx_frames,8);
            // Timestamp the beginning, so a slow/broken read cannot relabel old
            // data with a fresh completion time. Recheck gates after blocking.
            audio_frame_t frame={.generation=c.tx,.at=now_ms()};
            atomic_store(&active,true);
            if(bsp_audio_read(pcm,sizeof pcm)!=ESP_OK) {
                report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
                continue;
            }
            if(eligible(snapshot(),frame.generation,true) &&
               (uint32_t)(now_ms()-frame.at)<80) {
                hr_adpcm_encode(pcm,frame.data);
                if(xQueueSend(tx_frames,&frame,0)!=pdTRUE) {
                    audio_frame_t old;(void)xQueueReceive(tx_frames,&old,0);
                    (void)xQueueSend(tx_frames,&frame,0);
                }
            }
            continue;
        }
        discard(tx_frames,4);
        audio_frame_t frame;bool have=false;
        if(mode==2) {
            for(unsigned i=0;i<8 && xQueueReceive(rx_frames,&frame,0)==pdTRUE;i++) {
                if(eligible(snapshot(),frame.generation,false) &&
                   (uint32_t)(now_ms()-frame.at)<160) {have=true;break;}
            }
        } else discard(rx_frames,8);
        if(have && hr_adpcm_decode(frame.data,pcm)) {
            // Decode is bounded, but a gate may have changed during it.
            if(eligible(snapshot(),frame.generation,false) &&
               (uint32_t)(now_ms()-frame.at)<160) {
                atomic_store(&active,true);
                if(bsp_audio_write(pcm,sizeof pcm)!=ESP_OK) {
                    report(true);closing=bsp_audio_close()!=ESP_OK;opened=closing;retry_at=now_ms()+500;
                }
                continue;
            }
        } else if(have) report(true);
        atomic_store(&active,false);
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

bool p_audio_init(void) {
    if(atomic_load(&ready))return true;
    if(atomic_flag_test_and_set(&init_lock))return atomic_load(&ready);
    if(atomic_load(&ready)) {atomic_flag_clear(&init_lock);return true;}
    tx_frames=xQueueCreate(4,sizeof(audio_frame_t));
    rx_frames=xQueueCreate(8,sizeof(audio_frame_t));
    errors=xQueueCreate(1,sizeof(bool));
    bool ok=tx_frames && rx_frames && errors;
    if(ok)ok=xTaskCreate(worker,"passport_audio",4096,NULL,4,NULL)==pdPASS;
    if(!ok) {
        if(tx_frames)vQueueDelete(tx_frames);
        if(rx_frames)vQueueDelete(rx_frames);
        if(errors)vQueueDelete(errors);
        tx_frames=rx_frames=errors=NULL;
    } else atomic_store(&ready,true);
    atomic_flag_clear(&init_lock);
    return ok;
}
void p_audio_play(uint8_t volume) {
    if(!atomic_load(&ready))return;
    if(volume>100)volume=100;
    portENTER_CRITICAL(&control_lock);
    if(!control.paused) {
        control.boot=false;control.rtttl=false;control.cue=P_CUE_NONE;control.chime=volume>0;control.chime_volume=volume;control.chime_serial++;
    }
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_set_boot_score(const char *rtttl, size_t len) {
    bool has_notes=false;
    bool valid=rtttl && len && len<=sizeof boot_score && p_rtttl_valid(rtttl,len,&has_notes) && has_notes;
    portENTER_CRITICAL(&control_lock);
    if(valid) {
        memcpy(boot_score,rtttl,len);
        boot_score_len=len;
    } else {
        boot_score_len=0;
    }
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_play_score(const char *rtttl, size_t len, uint8_t volume) {
    if(!atomic_load(&ready))return;
    bool has_notes=false;
    if(!rtttl || !len || len>sizeof active_score || !p_rtttl_valid(rtttl,len,&has_notes) || !has_notes)return;
    if(volume>100)volume=100;
    portENTER_CRITICAL(&control_lock);
    if(!control.paused) {
        memcpy(active_score,rtttl,len);
        active_score_len=len;
        control.boot=false;control.rtttl=true;control.cue=P_CUE_NONE;control.chime=volume>0;control.chime_volume=volume;control.chime_serial++;
    }
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_cue(p_cue_t cue,uint8_t volume) {
    if(!atomic_load(&ready) || cue<=P_CUE_NONE || cue>=P_CUE_COUNT)return;
    if(volume>100)volume=100;
    portENTER_CRITICAL(&control_lock);
    if(!control.paused) {
        control.boot=false;control.rtttl=false;control.cue=(uint8_t)cue;control.chime=volume>0;control.chime_volume=volume;control.chime_serial++;
    }
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_stop(void) {
    portENTER_CRITICAL(&control_lock);
    control.boot=false;control.rtttl=false;control.chime=false;control.chime_serial++;
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_set_room(bool enabled,uint8_t volume) {
    portENTER_CRITICAL(&control_lock);
    control.room=enabled;control.volume=volume>100 ? 100 : volume;
    if(!enabled){control.tx=control.rx=0;control.duel=false;}
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_set_gates(uint32_t tx_generation,uint32_t rx_generation) {
    portENTER_CRITICAL(&control_lock);
    control.tx=control.room ? tx_generation : 0;
    control.rx=control.room && !tx_generation ? rx_generation : 0;
    portEXIT_CRITICAL(&control_lock);
}
bool p_audio_push_rx(const uint8_t data[P_AUDIO_BYTES],uint32_t generation,uint32_t at) {
    if(!data || !atomic_load(&ready) || !eligible(snapshot(),generation,false) ||
       (uint32_t)(now_ms()-at)>=160)return false;
    audio_frame_t frame={.generation=generation,.at=at};
    memcpy(frame.data,data,sizeof frame.data);
    return xQueueSend(rx_frames,&frame,0)==pdTRUE;
}
bool p_audio_pop_tx(uint8_t out[P_AUDIO_BYTES],uint32_t *generation,uint32_t *at) {
    if(!out || !generation || !at || !atomic_load(&ready))return false;
    audio_frame_t frame;
    for(unsigned i=0;i<4 && xQueueReceive(tx_frames,&frame,0)==pdTRUE;i++) {
        if(eligible(snapshot(),frame.generation,true) && (uint32_t)(now_ms()-frame.at)<80) {
            memcpy(out,frame.data,sizeof frame.data);*generation=frame.generation;*at=frame.at;return true;
        }
    }
    return false;
}
bool p_audio_take_status(bool *failed) {
    return failed && atomic_load(&ready) && xQueueReceive(errors,failed,0)==pdTRUE;
}
bool p_audio_busy(void) {
    if(!atomic_load(&ready))return false;
    audio_control_t c=snapshot();
    return atomic_load(&active) || shake_requested(c) || (!c.paused && (local_requested(c) || c.duel || c.ab_listen || (c.room && c.tx))) ||
        (!c.paused && c.room && !c.tx && c.rx && uxQueueMessagesWaiting(rx_frames)>0);
}
bool p_audio_pause(void) {
    if(!atomic_load(&ready))return true;
    portENTER_CRITICAL(&control_lock);
    control.paused=true;control.shake_volume=0;control.duel=false;control.ab_listen=false;ab_level=0;control.boot=false;control.rtttl=false;control.chime=false;control.chime_serial++;
    uint32_t serial=++control.pause_serial;
    portEXIT_CRITICAL(&control_lock);
    uint32_t start=now_ms();
    while((uint32_t)(now_ms()-start)<1500) {
        if(atomic_load(&pause_ack)==serial)return true;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return false;
}
void p_audio_resume(void) {
    portENTER_CRITICAL(&control_lock);control.paused=false;portEXIT_CRITICAL(&control_lock);
}

void p_audio_boot(uint8_t volume) {
    if(!atomic_load(&ready))return;
    if(volume>100)volume=100;
    portENTER_CRITICAL(&control_lock);
    // Boot is lower priority than an already pending/running alarm or test
    // chime. Alarm requests use the same serial and replace boot immediately.
    if(!control.paused && !control.duel && !(local_requested(control) && !control.boot)) {
        bool custom=boot_score_len>0;
        if(custom) {
            memcpy(active_score,boot_score,boot_score_len);
            active_score_len=boot_score_len;
        }
        control.boot=true;control.rtttl=custom;control.cue=P_CUE_NONE;control.chime=volume>0;control.boot_at=now_ms();
        control.chime_volume=volume;control.chime_serial++;
    }
    portEXIT_CRITICAL(&control_lock);
}

void p_audio_stop_boot(void) {
    portENTER_CRITICAL(&control_lock);
    if(control.boot && !control.rtttl) {
        control.boot=false;control.chime=false;control.chime_serial++;
    }
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_ab_start(void) {
    if(!atomic_load(&ready)) {
        portENTER_CRITICAL(&control_lock);
        ab_voiced_ms=0;ab_peak_cdbfs=-9600;ab_level=0;ab_err=true;control.ab_listen=false;
        portEXIT_CRITICAL(&control_lock);
        return;
    }
    portENTER_CRITICAL(&control_lock);
    ab_voiced_ms=0;ab_peak_cdbfs=-9600;ab_level=0;ab_err=false;
    if(!control.paused)control.ab_listen=true;
    portEXIT_CRITICAL(&control_lock);
}
void p_audio_ab_stop(uint32_t *voiced_ms, int32_t *peak_cdbfs, bool *mic_error) {
    portENTER_CRITICAL(&control_lock);
    control.ab_listen=false;
    if(voiced_ms)*voiced_ms=ab_voiced_ms;
    if(peak_cdbfs)*peak_cdbfs=ab_peak_cdbfs;
    if(mic_error)*mic_error=ab_err;
    ab_level=0;
    portEXIT_CRITICAL(&control_lock);
}
uint16_t p_audio_ab_level(void) {
    portENTER_CRITICAL(&control_lock);
    uint16_t lvl=control.ab_listen?ab_level:0;
    portEXIT_CRITICAL(&control_lock);
    return lvl;
}
