#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/wait.h>
#include "passport_audio.h"
#include "passport_duel.h"
#include "passport_chime.h"
#include "passport_boot_audio.h"
#include "hr_core.h"
#include "bsp_audio.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
struct audio_test_queue { pthread_mutex_t lock; unsigned cap,size,head,count; unsigned char *data; };
static atomic_int queue_count, task_count, queue_attempt, fail_queue, fail_task;
QueueHandle_t xQueueCreate(UBaseType_t cap,UBaseType_t size) {
    if(atomic_fetch_add(&queue_attempt,1)+1==atomic_load(&fail_queue))return NULL;
    QueueHandle_t q=calloc(1,sizeof *q); assert(q);q->data=calloc(cap,size);assert(q->data);
    pthread_mutex_init(&q->lock,NULL);q->cap=cap;q->size=size;atomic_fetch_add(&queue_count,1);return q;
}
void vQueueDelete(QueueHandle_t q) { assert(q);pthread_mutex_destroy(&q->lock);free(q->data);free(q);atomic_fetch_sub(&queue_count,1); }
BaseType_t xQueueSend(QueueHandle_t q,const void *data,TickType_t wait) {
    (void)wait;assert(q);pthread_mutex_lock(&q->lock);bool ok=q->count<q->cap;
    if(ok){memcpy(q->data+((q->head+q->count)%q->cap)*q->size,data,q->size);q->count++;}
    pthread_mutex_unlock(&q->lock);return ok;
}
BaseType_t xQueueReceive(QueueHandle_t q,void *data,TickType_t wait) {
    assert(q);pthread_mutex_lock(&q->lock);bool ok=q->count>0;
    if(ok){memcpy(data,q->data+q->head*q->size,q->size);q->head=(q->head+1)%q->cap;q->count--;}
    pthread_mutex_unlock(&q->lock);if(!ok&&wait&&wait!=portMAX_DELAY)vTaskDelay(wait);else if(!ok&&wait)vTaskDelay(1);return ok;
}
BaseType_t xQueueOverwrite(QueueHandle_t q,const void *data) {
    assert(q&&q->cap==1);pthread_mutex_lock(&q->lock);memcpy(q->data,data,q->size);q->head=0;q->count=1;pthread_mutex_unlock(&q->lock);return pdTRUE;
}
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q) { assert(q);pthread_mutex_lock(&q->lock);unsigned count=q->count;pthread_mutex_unlock(&q->lock);return count; }
/* Only the mic recovery test enables this deterministic I/O clock. The real
 * WAIT deadline still uses host monotonic time. Main polling cannot advance
 * codec time; only the sole owner advances it at explicit hardware waits. */
static atomic_bool mic_io_clock;
static atomic_llong mic_io_clock_us;
static _Thread_local bool audio_worker_thread;
struct launch { void (*fn)(void *); void *arg; };
static void *thread_run(void *p) {struct launch c=*(struct launch *)p;free(p);audio_worker_thread=true;c.fn(c.arg);return NULL;}
BaseType_t xTaskCreate(void (*fn)(void *),const char *name,unsigned stack,void *arg,UBaseType_t priority,TaskHandle_t *out) {
    (void)name;(void)stack;(void)priority;if(atomic_load(&fail_task))return pdFALSE;
    struct launch *l=malloc(sizeof *l);assert(l);*l=(struct launch){fn,arg};pthread_t thread;
    assert(!pthread_create(&thread,NULL,thread_run,l));pthread_detach(thread);if(out)*out=(void *)1;atomic_fetch_add(&task_count,1);return pdPASS;
}
void vTaskDelay(TickType_t ms) {struct timespec s={ms/1000,(long)(ms%1000)*1000000};nanosleep(&s,NULL);if(audio_worker_thread&&atomic_load(&mic_io_clock))atomic_fetch_add(&mic_io_clock_us,(int64_t)ms*1000);}
static atomic_llong clock_shift_ms,sample_clock_us;
static atomic_bool sample_clock;
/* Successful whole-asset checks model a paced I2S device, not host scheduling.
 * Deadline/stale/fault scenarios retain the wall monotonic clock and explicit
 * clock_shift injection. Never hide production deadline handling with this. */
static int64_t host_us(void) {struct timespec s;clock_gettime(CLOCK_MONOTONIC,&s);return (int64_t)s.tv_sec*1000000+s.tv_nsec/1000;}
static uint32_t wait_clock_ms(void) {return (uint32_t)(host_us()/1000);}
int64_t esp_timer_get_time(void) {
    return (atomic_load(&mic_io_clock)?atomic_load(&mic_io_clock_us):atomic_load(&sample_clock)?atomic_load(&sample_clock_us):host_us())+atomic_load(&clock_shift_ms)*1000;
}
static void use_sample_clock(void) {
    atomic_store(&sample_clock_us,host_us());atomic_store(&sample_clock,true);
}
/* Deliberately different epochs: FreeRTOS tick time is not radio packet time. */
TickType_t xTaskGetTickCount(void) {return (uint32_t)(esp_timer_get_time()/1000)+9000;}
static uint32_t frame_ms(void) {return (uint32_t)(esp_timer_get_time()/1000);}
static atomic_flag io_lock=ATOMIC_FLAG_INIT;
static atomic_bool opened;
static atomic_int reads,writes,opens,closes,inits,fail_init,fail_open,fail_write,fail_close,last_volume;
static atomic_int read_delay=20,read_wall_stall;
static atomic_int read_sample=0x1212,read_ac,fail_read;
static atomic_bool hold_init_failure,hold_open_failure,hold_volume_failure;
static atomic_uint format_clock_advance;
static atomic_bool reading,writing,write_hold,verify_chime;
static uint32_t expected_chime;
static int64_t write_deadline_us;
static atomic_bool verify_boot, verify_alarm_volume;
static atomic_int verify_cue;
static uint32_t expected_cue;
static uint32_t boot_samples,boot_hash=2166136261u;
static void enter_io(void) {assert(!atomic_flag_test_and_set(&io_lock));}
static void leave_io(void) {atomic_flag_clear(&io_lock);}
esp_err_t bsp_audio_init(void) {enter_io();atomic_fetch_add(&inits,1);bool fail=atomic_exchange(&fail_init,0)||atomic_load(&hold_init_failure);leave_io();return fail?ESP_FAIL:ESP_OK;}
esp_err_t bsp_audio_set_format(uint32_t hz,uint8_t bits,uint8_t ch) {enter_io();assert(hz==16000&&bits==16&&ch==1);int fail=atomic_exchange(&fail_open,0);if(atomic_load(&hold_open_failure))fail=1;if(fail==2)atomic_store(&opened,true);if(!fail&&!atomic_exchange(&opened,true))atomic_fetch_add(&opens,1);atomic_fetch_add(&clock_shift_ms,atomic_exchange(&format_clock_advance,0));leave_io();return fail?ESP_FAIL:ESP_OK;}
esp_err_t bsp_audio_set_volume(uint8_t v) {enter_io();assert(v<=100&&atomic_load(&opened));if(atomic_load(&hold_volume_failure)){leave_io();return ESP_FAIL;}atomic_store(&last_volume,v);if(v==70&&atomic_load(&verify_alarm_volume))atomic_store(&verify_chime,true);leave_io();return ESP_OK;}
esp_err_t bsp_audio_close(void) {enter_io();if(atomic_load(&fail_close)>0){atomic_fetch_sub(&fail_close,1);leave_io();return ESP_FAIL;}if(atomic_exchange(&opened,false))atomic_fetch_add(&closes,1);write_deadline_us=0;leave_io();return ESP_OK;}
esp_err_t bsp_audio_read(void *p,size_t n) {enter_io();assert(atomic_load(&opened)&&n==640);atomic_store(&reading,true);vTaskDelay((unsigned)atomic_load(&read_delay));if(atomic_load(&read_wall_stall)){int ms=atomic_load(&read_wall_stall);struct timespec stall={ms/1000,(long)(ms%1000)*1000000};nanosleep(&stall,NULL);}for(size_t i=0;i<n/2;i++)((int16_t *)p)[i]=(int16_t)(atomic_load(&read_sample)+((i&1)?1:-1)*atomic_load(&read_ac));atomic_fetch_add(&reads,1);atomic_store(&reading,false);bool fail=atomic_exchange(&fail_read,0);leave_io();return fail?ESP_FAIL:ESP_OK;}
esp_err_t bsp_audio_write(const void *p,size_t n) {
    enter_io();assert(atomic_load(&opened)&&p&&n<=640);atomic_store(&writing,true);
    if(atomic_load(&verify_boot)) {
        const int16_t *pcm=p;
        for(size_t i=0;i<n/2;i++) {
            boot_hash=(boot_hash^(uint8_t)pcm[i])*16777619u;
            boot_hash=(boot_hash^(uint8_t)((uint16_t)pcm[i]>>8))*16777619u;
        }
        boot_samples+=(uint32_t)(n/2);
    }
    if(atomic_load(&verify_chime)) {
        int16_t expected[320];p_chime_samples(expected_chime,expected,n/2);
        for(size_t i=0;i<n/2;i++)expected[i]=(int16_t)(expected[i]*7/2);
        assert(!memcmp(expected,p,n));expected_chime+=(uint32_t)(n/2);
    }
    if(atomic_load(&verify_cue)) {
        int16_t expected[320];
        assert(p_cue_render((p_cue_t)atomic_load(&verify_cue),expected_cue,expected,(unsigned)(n/2))==n/2);
        assert(!memcmp(expected,p,n));expected_cue+=(uint32_t)(n/2);
    }
    while(atomic_load(&write_hold))vTaskDelay(1);
    if(atomic_load(&sample_clock)) {
        // One chunk advances exactly the amount of hardware sample time it
        // owns; host CPU pauses cannot fabricate a stalled/expired request.
        atomic_fetch_add(&sample_clock_us,(int64_t)(n/2)*1000000/16000);
        vTaskDelay(1); // allow request/revoke thread progress, no assumed deadline
    } else {
        // Real wall time is intentional for stale/deadline injection cases.
        int64_t now=host_us();if(!write_deadline_us||now-write_deadline_us>100000)write_deadline_us=now;
        write_deadline_us+=(int64_t)(n/2)*1000000/16000;
        int64_t left=write_deadline_us-host_us();
        if(left>0){struct timespec delay={left/1000000,(long)(left%1000000)*1000};nanosleep(&delay,NULL);}
    }
    atomic_fetch_add(&writes,1);bool fail=atomic_exchange(&fail_write,0);
    atomic_store(&writing,false);leave_io();return fail?ESP_FAIL:ESP_OK;
}
static void test_init(void) {
    for(int at=1;at<=3;at++) {atomic_store(&fail_queue,at);atomic_store(&queue_attempt,0);assert(!p_audio_init());assert(atomic_load(&queue_count)==0);}
    atomic_store(&fail_queue,0);atomic_store(&fail_task,1);assert(!p_audio_init());assert(!atomic_load(&queue_count));
    atomic_store(&fail_task,0);assert(p_audio_init());int qs=atomic_load(&queue_count),ts=atomic_load(&task_count);
    assert(p_audio_init());assert(atomic_load(&queue_count)==qs&&atomic_load(&task_count)==ts);
}
#define WAIT_LIMIT(condition,limit) do { uint32_t start=wait_clock_ms(); bool done=false; \
    do { done=(condition); if(!done)vTaskDelay(2); } \
    while(!done && (uint32_t)(wait_clock_ms()-start)<(limit)); assert(done); } while(0)
#define WAIT(condition) WAIT_LIMIT(condition,2000)
static void begin(void) { assert(p_audio_init());p_audio_set_room(true,50);WAIT(atomic_load(&opens)>0); }
static void finish(void) { assert(p_audio_pause());assert(!atomic_load(&opened));assert(!p_audio_busy()); }
static void voice(uint8_t out[164]) {int16_t pcm[320];for(unsigned i=0;i<320;i++)pcm[i]=(int16_t)(i*20);hr_adpcm_encode(pcm,out);}
static void test_idle(void) {
    assert(p_audio_init());vTaskDelay(40);assert(!atomic_load(&inits));assert(!p_audio_busy());
    begin();vTaskDelay(100);assert(!atomic_load(&reads)&&!atomic_load(&writes)&&atomic_load(&opens)==1);assert(!p_audio_busy());
    p_audio_set_room(false,50);WAIT(!atomic_load(&opened));assert(!p_audio_busy());finish();
}
static void test_halves(void) {
    begin();p_audio_set_gates(77,88);WAIT(atomic_load(&reads)>=3);
    assert(atomic_load(&last_volume)==0); // Half-duplex capture must mute retained speaker DMA.
    uint8_t data[164];uint32_t gen,at;assert(p_audio_pop_tx(data,&gen,&at)&&gen==77);
    int16_t pcm[320];assert(hr_adpcm_decode(data,pcm));voice(data);
    assert(!p_audio_push_rx(data,88,frame_ms()));
    p_audio_stop();int before=atomic_load(&reads);WAIT(atomic_load(&reads)>before);
    p_audio_set_gates(0,91);WAIT(!atomic_load(&reading));vTaskDelay(30);before=atomic_load(&reads);
    assert(!p_audio_push_rx(data,90,frame_ms()));assert(!p_audio_push_rx(data,91,frame_ms()-160));
    int prior=atomic_load(&writes);assert(p_audio_push_rx(data,91,frame_ms()));WAIT(atomic_load(&writes)>prior);
    p_audio_stop();prior=atomic_load(&writes);assert(p_audio_push_rx(data,91,frame_ms()));WAIT(atomic_load(&writes)>prior);
    assert(atomic_load(&reads)==before);assert(!p_audio_pop_tx(data,&gen,&at));finish();
}
static void test_chime_preempt(void) {
    begin();p_audio_set_gates(42,0);WAIT(atomic_load(&reads)>=2);p_audio_play(60);WAIT(atomic_load(&writes)>=2);
    int before=atomic_load(&reads);vTaskDelay(60);assert(atomic_load(&reads)==before);assert(p_audio_busy());
    p_audio_stop();WAIT(atomic_load(&reads)>before);
    uint8_t data[164];uint32_t gen,at;WAIT(p_audio_pop_tx(data,&gen,&at));assert(gen==42);finish();
}
static void test_original_chime(void) {
    use_sample_clock();
    assert(p_audio_init());atomic_store(&verify_chime,true);p_audio_play(95);WAIT(atomic_load(&writes)>=70);assert(atomic_load(&last_volume)==95);
    bool failed=true;WAIT(p_audio_take_status(&failed));assert(!failed);assert(expected_chime==22400);
    WAIT(!p_audio_busy());assert(!atomic_load(&reads));finish();
}
static void test_slow_capture(void) {
    atomic_store(&read_delay,120);begin();p_audio_set_gates(8,0);WAIT(atomic_load(&reads)>=2);
    uint8_t data[164];uint32_t gen,at;assert(!p_audio_pop_tx(data,&gen,&at));
    atomic_store(&read_delay,20);WAIT(p_audio_pop_tx(data,&gen,&at));assert(gen==8);finish();
}
static void test_revoke_during_capture(void) {
    atomic_store(&read_delay,80);begin();p_audio_set_gates(8,0);WAIT(atomic_load(&reading));p_audio_set_gates(9,0);
    atomic_store(&read_delay,20);uint8_t data[164];uint32_t gen,at;WAIT(p_audio_pop_tx(data,&gen,&at));assert(gen==9);finish();
}
static void test_pause_resume(void) {
    begin();p_audio_set_gates(22,0);WAIT(atomic_load(&reading));uint32_t at=frame_ms();assert(p_audio_pause());
    assert((uint32_t)(frame_ms()-at)<1500&&!atomic_load(&opened)&&!p_audio_busy());
    int before=atomic_load(&reads);vTaskDelay(60);assert(atomic_load(&reads)==before);
    p_audio_resume();WAIT(atomic_load(&reads)>before);uint8_t data[164];uint32_t gen;WAIT(p_audio_pop_tx(data,&gen,&at));assert(gen==22);finish();
}
static void test_codec_retry(void) {
    atomic_store(&fail_init,1);assert(p_audio_init());p_audio_set_room(true,50);p_audio_set_gates(6,0);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);WAIT(atomic_load(&reads)>0);assert(atomic_load(&inits)==2);finish();
}
static void test_open_retry(void) {
    atomic_store(&fail_open,1);assert(p_audio_init());p_audio_set_room(true,50);p_audio_set_gates(6,0);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);WAIT(atomic_load(&reads)>0);assert(atomic_load(&inits)==1);finish();
}
static void test_rx_queue(void) {
    begin();p_audio_set_gates(0,5);uint8_t data[164];voice(data);atomic_store(&write_hold,true);
    assert(p_audio_push_rx(data,5,frame_ms()));WAIT(atomic_load(&writing));
    unsigned accepted=0;for(unsigned i=0;i<20;i++)accepted+=p_audio_push_rx(data,5,frame_ms());assert(accepted==8);
    p_audio_set_gates(0,6);atomic_store(&write_hold,false);WAIT(!atomic_load(&writing));vTaskDelay(100);assert(atomic_load(&writes)==1);
    // The stale queue cannot play after a new speaker is granted.
    assert(!p_audio_busy());assert(p_audio_push_rx(data,6,frame_ms()));WAIT(atomic_load(&writes)==2);finish();
}
static void test_shared_clock(void) {
    assert((uint32_t)(xTaskGetTickCount()-frame_ms())>=8999);begin();
    uint8_t data[164];voice(data);p_audio_set_gates(0,70);assert(p_audio_push_rx(data,70,frame_ms()));WAIT(atomic_load(&writes)>0);
    p_audio_set_gates(71,0);uint32_t gen,at;WAIT(p_audio_pop_tx(data,&gen,&at));
    assert(gen==71&&(uint32_t)(frame_ms()-at)<80);finish();
}
static void test_room_recovered_status(void) {
    atomic_store(&fail_open,1);assert(p_audio_init());p_audio_set_room(true,50);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);
    // Main disables talking while audio_error is set: recovery must be reported
    // after valid room initialization, without requiring another chime/PTT.
    WAIT(p_audio_take_status(&failed));assert(!failed);assert(atomic_load(&opened));finish();
}
static void test_partial_open_pause(void) {
    atomic_store(&fail_open,2);atomic_store(&fail_close,500);assert(p_audio_init());p_audio_set_room(true,50);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);assert(!p_audio_pause());assert(atomic_load(&opened));
    atomic_store(&fail_close,0);WAIT(!atomic_load(&opened));finish();
}
static void test_failed_close(void) {
    begin();atomic_store(&fail_close,500);uint32_t at=frame_ms();assert(!p_audio_pause());
    assert((uint32_t)(frame_ms()-at)>=1500&&atomic_load(&opened));
    atomic_store(&fail_close,0);WAIT(!atomic_load(&opened));finish();
}
static void test_chime_failure(void) {
    begin();bool failed=true;WAIT(p_audio_take_status(&failed));assert(!failed);
    atomic_store(&fail_write,1);p_audio_play(50);WAIT(p_audio_take_status(&failed));assert(failed);
    p_audio_set_gates(7,0);WAIT(atomic_load(&reads)>0);finish();
}
static void test_boot_original(void) {
    use_sample_clock();
    assert(p_audio_init());atomic_store(&verify_boot,true);p_audio_boot(95);assert(p_audio_busy());
    bool failed=true;WAIT_LIMIT(p_audio_take_status(&failed),5000);assert(!failed);
    assert(atomic_load(&last_volume)==95);
    assert(boot_samples==50502&&boot_hash==0x12c00019u&&atomic_load(&writes)==158);
    WAIT(!p_audio_busy());WAIT(!atomic_load(&opened));assert(!atomic_load(&reads));
    assert(atomic_load(&task_count)==1&&atomic_load(&queue_count)==3);finish();
}
static void test_boot_silent(void) {
    assert(p_audio_init());p_audio_boot(0);vTaskDelay(50);
    assert(!p_audio_busy()&&!atomic_load(&inits)&&!atomic_load(&writes));finish();
}
static void test_boot_stop(void) {
    assert(p_audio_init());p_audio_boot(50);WAIT(atomic_load(&writes)>=2);p_audio_stop();
    WAIT(!p_audio_busy());WAIT(!atomic_load(&opened));int before=atomic_load(&writes);vTaskDelay(60);assert(atomic_load(&writes)==before);finish();
}
static void test_boot_pause(void) {
    assert(p_audio_init());p_audio_boot(50);WAIT(atomic_load(&writing));assert(p_audio_pause());
    int before=atomic_load(&writes);p_audio_resume();vTaskDelay(60);assert(atomic_load(&writes)==before&&!p_audio_busy());finish();
}
static void test_alarm_preempts_boot(void) {
    use_sample_clock();atomic_store(&write_hold,true);
    assert(p_audio_init());p_audio_boot(50);WAIT(atomic_load(&writing));
    atomic_store(&verify_alarm_volume,true);p_audio_play(70);
    atomic_store(&write_hold,false);
    bool failed=true;WAIT_LIMIT(p_audio_take_status(&failed),5000);assert(!failed&&expected_chime==22400);
    WAIT(!atomic_load(&opened));int before=atomic_load(&writes);vTaskDelay(60);assert(atomic_load(&writes)==before);finish();
}
static void test_boot_cannot_preempt_alarm(void) {
    use_sample_clock();atomic_store(&write_hold,true);
    assert(p_audio_init());atomic_store(&verify_chime,true);p_audio_play(70);WAIT(atomic_load(&writing));p_audio_boot(50);
    atomic_store(&write_hold,false);
    bool failed=true;WAIT_LIMIT(p_audio_take_status(&failed),5000);assert(!failed&&expected_chime==22400);finish();
}
static void test_boot_intercom_resume(void) {
    begin();p_audio_set_gates(44,0);WAIT(atomic_load(&reads)>=2);p_audio_boot(50);WAIT(atomic_load(&writes)>=2);
    int before=atomic_load(&reads);vTaskDelay(50);assert(atomic_load(&reads)==before);
    uint8_t data[164];voice(data);assert(!p_audio_push_rx(data,44,frame_ms()));p_audio_stop();WAIT(atomic_load(&reads)>before);
    uint32_t gen,at;WAIT(p_audio_pop_tx(data,&gen,&at));assert(gen==44);finish();
}
static void test_boot_error(void) {
    assert(p_audio_init());atomic_store(&fail_write,1);p_audio_boot(50);bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);
    p_audio_set_room(true,50);WAIT(p_audio_take_status(&failed));assert(!failed);p_audio_set_gates(9,0);WAIT(atomic_load(&reads)>0);finish();
}
static void expired_boot_fault(unsigned phase,bool wrap) {
    if(wrap)atomic_store(&clock_shift_ms,(int64_t)UINT32_MAX-2000-esp_timer_get_time()/1000);
    atomic_bool *fault=phase==0?&hold_init_failure:phase==1?&hold_open_failure:&hold_volume_failure;
    atomic_store(fault,true);assert(p_audio_init());p_audio_boot(50);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);
    atomic_fetch_add(&clock_shift_ms,3301);WAIT(!p_audio_busy()&&!atomic_load(&opened));
    assert(!atomic_load(&writes));int before=atomic_load(&inits)+atomic_load(&opens);
    atomic_store(fault,false);vTaskDelay(80);
    assert(!p_audio_busy()&&!atomic_load(&writes)&&before==atomic_load(&inits)+atomic_load(&opens));finish();
}
static void test_boot_init_deadline(void) {expired_boot_fault(0,false);}
static void test_boot_format_deadline(void) {expired_boot_fault(1,false);}
static void test_boot_volume_deadline(void) {expired_boot_fault(2,false);}
static void test_boot_deadline_wrap(void) {expired_boot_fault(0,true);}
static void test_boot_late_format(void) {
    assert(p_audio_init());atomic_store(&format_clock_advance,3301);p_audio_boot(50);
    WAIT(atomic_load(&opens)>0);WAIT(!atomic_load(&opened)&&!p_audio_busy());
    assert(!atomic_load(&writes));vTaskDelay(50);assert(!atomic_load(&writes));finish();
}
static void test_stop_only_boot(void) {
    assert(p_audio_init());p_audio_boot(50);WAIT(atomic_load(&writes)>=2);p_audio_stop_boot();
    WAIT(!p_audio_busy()&&!atomic_load(&opened));int before=atomic_load(&writes);vTaskDelay(50);assert(before==atomic_load(&writes));finish();
}
static void test_stop_boot_preserves_alarm(void) {
    use_sample_clock();atomic_store(&write_hold,true);
    assert(p_audio_init());atomic_store(&verify_chime,true);p_audio_play(70);WAIT(atomic_load(&writing));p_audio_stop_boot();
    atomic_store(&write_hold,false);
    bool failed=true;WAIT_LIMIT(p_audio_take_status(&failed),5000);assert(!failed&&expected_chime==22400);finish();
}
static void test_expired_boot_retains_close(void) {
    assert(p_audio_init());atomic_store(&fail_open,2);atomic_store(&fail_close,500);p_audio_boot(50);
    bool failed=false;WAIT(p_audio_take_status(&failed));assert(failed);atomic_fetch_add(&clock_shift_ms,3301);
    p_audio_stop_boot();vTaskDelay(40);assert(p_audio_busy()&&atomic_load(&opened));
    atomic_store(&fail_close,0);WAIT(!p_audio_busy()&&!atomic_load(&opened));assert(!atomic_load(&writes));finish();
}
static void test_duel_spoken_clock(void) {
    assert(p_audio_init());p_audio_set_room(true,95);
    uint32_t go=frame_ms()+3050,at=0;
    p_audio_duel_plan(true,go,false);
    extern const unsigned p_duel_clip_samples[4];
    int minimum=1;
    for(unsigned i=0;i<4;i++){
        uint32_t deadline=go-3000+i*1000;
        while((int32_t)(frame_ms()-deadline)<0)vTaskDelay(2);
        WAIT(atomic_load(&writes)>=minimum);
        minimum+=(int)((p_duel_clip_samples[i]+319)/320);
        if(i<3)assert(!p_audio_duel_onset(go,&at));
    }
    WAIT(p_audio_duel_onset(go,&at));assert((int32_t)(at-go)>=0&&at-go<450);
    assert(atomic_load(&last_volume)==95&&!atomic_load(&reads));
    p_audio_duel_plan(false,0,false);assert(!p_audio_duel_onset(go,&at));
    p_audio_set_room(false,0);finish();
}
/* PK: the whistle is the timed "go", and a closing whistle follows the window. */
static void test_duel_shake_whistles(void) {
    assert(p_audio_init());p_audio_set_room(true,95);
    uint32_t go=frame_ms()+3050,at=0;
    p_audio_duel_plan(true,go,true);
    atomic_fetch_add(&clock_shift_ms,2900);
    WAIT(p_audio_duel_onset(go,&at));assert((int32_t)(at-go)>=0&&at-go<450);
    int onset=atomic_load(&writes);
    WAIT(atomic_load(&writes)>=onset+(int)(p_cue_samples(P_CUE_WHISTLE)/320)-1);
    vTaskDelay(700);int quiet=atomic_load(&writes);vTaskDelay(150);assert(atomic_load(&writes)==quiet);
    atomic_fetch_add(&clock_shift_ms,(long long)P_DUEL_SHAKE_MS-1300);
    WAIT(atomic_load(&writes)>=quiet+(int)((p_cue_samples(P_CUE_FINAL)+319)/320));
    assert(atomic_load(&last_volume)==95&&!atomic_load(&reads));
    p_audio_duel_plan(false,0,false);p_audio_set_room(false,0);finish();
}
static void test_fortune_shake(void) {
    assert(p_audio_init());
    p_audio_shake(true,0);vTaskDelay(35);assert(!atomic_load(&writes));
    p_audio_shake(true,95);WAIT(atomic_load(&writes)>0);
    assert(atomic_load(&last_volume)==95);
    p_audio_shake(false,95);WAIT(!atomic_load(&opened));
    int stopped=atomic_load(&writes);vTaskDelay(35);assert(atomic_load(&writes)==stopped);
    p_audio_shake(true,95);WAIT(atomic_load(&writes)>stopped);
    WAIT(!atomic_load(&opened));assert(!p_audio_busy());finish();
}
static void test_cue_exact(void) {
    use_sample_clock();
    assert(p_audio_init());p_audio_shake(true,60);WAIT(atomic_load(&writes)>0);
    /* The drawn slip's cue replaces the rattle and plays exactly once, at its own level. */
    p_audio_shake(false,60);atomic_store(&verify_cue,P_CUE_DRAWN);p_audio_cue(P_CUE_DRAWN,80);
    bool failed=true;WAIT(p_audio_take_status(&failed));assert(!failed);
    assert(expected_cue==p_cue_samples(P_CUE_DRAWN) && atomic_load(&last_volume)==80);
    WAIT(!p_audio_busy());p_audio_cue(P_CUE_NONE,80);vTaskDelay(30);assert(!p_audio_busy());finish();
}

int main(int argc,char **argv) {
    void (*tests[])(void)={test_init,test_idle,test_halves,test_chime_preempt,test_original_chime,test_slow_capture,
        test_revoke_during_capture,test_pause_resume,test_codec_retry,test_open_retry,test_rx_queue,test_chime_failure,test_failed_close,test_shared_clock,test_room_recovered_status,test_partial_open_pause,test_boot_original,test_boot_silent,test_boot_stop,test_boot_pause,test_alarm_preempts_boot,test_boot_cannot_preempt_alarm,test_boot_intercom_resume,test_boot_error,test_boot_init_deadline,test_boot_format_deadline,test_boot_volume_deadline,test_boot_deadline_wrap,test_boot_late_format,test_stop_only_boot,test_stop_boot_preserves_alarm,test_expired_boot_retains_close,test_duel_spoken_clock,test_duel_shake_whistles,test_fortune_shake,test_cue_exact};
    const char *names[]={"init-unwind-idempotence","idle-power","half-duplex-gates-stop","chime-preemption","original-chime",
        "stale-capture","capture-revocation","pause-resume","codec-retry","open-retry","bounded-rx-revocation","chime-failure","failed-close-not-acknowledged","shared-radio-clock","room-error-clears-after-recovery","partial-open-close-cannot-ack-pause","boot-original","boot-silent","boot-stop","boot-pause","alarm-preempts-boot","boot-cannot-preempt-alarm","boot-intercom-resume","boot-error-recovery","boot-init-deadline","boot-format-deadline","boot-volume-deadline","boot-deadline-wrap","boot-late-format-no-play","stop-only-boot","stop-boot-preserves-alarm","expired-boot-retains-close","duel-spoken-clock","duel-shake-whistles","fortune-shake","cue-exact"};
    int failed=0;unsigned matched=0;
    for(unsigned i=0;i<sizeof tests/sizeof tests[0];i++) {
        if(argc>1&&strcmp(argv[1],names[i]))continue;
        matched++;
        fflush(NULL);pid_t pid=fork();assert(pid>=0);if(!pid){tests[i]();exit(0);}
        int status;assert(waitpid(pid,&status,0)==pid);if(!WIFEXITED(status)||WEXITSTATUS(status)){fprintf(stderr,"FAIL %s\n",names[i]);failed++;}
        else printf("PASS %s\n",names[i]);
    }
    return !matched?2:failed?1:0;
}
