#include "passport_storage.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* Namespace-aware durable and staged storage. Commit failure preserves the
   prior durable image; simulated power loss discards every staged change. */
typedef struct {
 bool present;
 nvs_handle_t namespace_handle;
 char key[16];
 size_t length;
 uint8_t bytes[P_SAVE_CAP];
} record_t;
static record_t durable[8],staged[8];
static esp_err_t init_result=ESP_OK,open_result=ESP_OK;
static bool commit_fails,set_fails,read_fails;
static const uint8_t identity[]={0x49,0x44,0x01,0x83,0x42,0xff};

static record_t *find(record_t *records,nvs_handle_t handle,const char *key,bool create) {
 record_t *empty=NULL;
 for(unsigned i=0;i<8;i++) {
  if(records[i].present && records[i].namespace_handle==handle && strcmp(records[i].key,key)==0) return &records[i];
  if(!records[i].present && !empty) empty=&records[i];
 }
 if(!create) return NULL;
 assert(empty && strlen(key)<sizeof(empty->key));
 empty->present=true; empty->namespace_handle=handle; strcpy(empty->key,key); return empty;
}
static void seed_identity(void) {
 record_t *r=find(durable,1,"identity",true); r->length=sizeof(identity); memcpy(r->bytes,identity,sizeof(identity));
}
static void identity_survives(void) {
 record_t *r=find(durable,1,"identity",false);
 assert(r && r->length==sizeof(identity) && memcmp(r->bytes,identity,sizeof(identity))==0);
 for(unsigned i=0;i<8;i++) if(durable[i].present && durable[i].namespace_handle!=1) assert(durable[i].namespace_handle==2);
}
static void power_loss(void) { memset(staged,0,sizeof(staged)); commit_fails=false; set_fails=false; read_fails=false; }
static void model(p_model_t *m,uint64_t now) { p_init(m,3,0x1234,4,now); }

esp_err_t nvs_flash_init(void) { return init_result; }
const char *esp_err_to_name(esp_err_t error) { (void)error; return "injected failure"; }
void storage_test_log(const char *tag,const char *format,...) { (void)tag;(void)format; }
esp_err_t nvs_open(const char *name,nvs_open_mode_t mode,nvs_handle_t *out) {
 (void)mode;
 if(open_result!=ESP_OK) return open_result;
 if(strcmp(name,"passport_off")==0) *out=2;
 else if(strcmp(name,"device_identity")==0) *out=1;
 else return ESP_FAIL;
 return ESP_OK;
}
void nvs_close(nvs_handle_t handle) { (void)handle; }
esp_err_t nvs_get_blob(nvs_handle_t handle,const char *key,void *out,size_t *length) {
 if(read_fails) return ESP_FAIL;
 record_t *r=find(staged,handle,key,false);
 if(!r) r=find(durable,handle,key,false);
 if(!r) return ESP_ERR_NVS_NOT_FOUND;
 if(*length<r->length) { *length=r->length;return ESP_ERR_NVS_INVALID_LENGTH; }
 *length=r->length;if(out) memcpy(out,r->bytes,r->length);return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle,const char *key,const void *data,size_t length) {
 if(set_fails) return ESP_FAIL;
 if(length>P_SAVE_CAP) return ESP_ERR_NVS_INVALID_LENGTH;
 record_t *r=find(staged,handle,key,true);r->length=length;memcpy(r->bytes,data,length);return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
 if(commit_fails) return ESP_FAIL;
 for(unsigned i=0;i<8;i++) if(staged[i].present && staged[i].namespace_handle==handle) {
  record_t *target=find(durable,handle,staged[i].key,true);*target=staged[i];staged[i].present=false;
 }
 return ESP_OK;
}

/* Failure to commit or restore actual durable progress breaks these tests. */
static void first_save_and_alternation(void) {
 p_model_t m,restored; model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=4;m.known[0]=1;m.saved[0]=4;m.learn_cursor=2;m.dirty=true;
 assert(p_storage_save(&m,10) && !m.dirty);
 power_loss();model(&restored,500);assert(p_storage_load(&restored,500));
 assert(restored.volume_index==4 && p_is_known(&restored,0) && p_is_saved(&restored,2) && restored.learn_cursor==2);
 restored.volume_index=1;restored.completed=9;restored.dirty=true;assert(p_storage_save(&restored,501));
 power_loss();model(&m,900);assert(p_storage_load(&m,900));
 assert(m.volume_index==1 && m.completed==9 && p_is_saved(&m,2));
 m.volume_index=3;m.completed=10;m.dirty=true;assert(p_storage_save(&m,901));
 power_loss();model(&restored,1200);assert(p_storage_load(&restored,1200));
 assert(restored.volume_index==3 && restored.completed==10);
 identity_survives();
}
static void failed_commit_power_loss(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=1;assert(p_storage_save(&m,1));
 m.volume_index=4;m.saved[0]=2;m.dirty=true;commit_fails=true;
 assert(!p_storage_save(&m,2) && m.dirty);
 power_loss();model(&restored,1000);assert(p_storage_load(&restored,1000));
 assert(restored.volume_index==1 && !p_is_saved(&restored,1));
 identity_survives();
}
static void newest_corruption_fallback(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=1;m.known[0]=1;assert(p_storage_save(&m,1));
 m.volume_index=4;m.known[0]=3;assert(p_storage_save(&m,2));
 record_t *newest=find(durable,2,"slot1",false);assert(newest);newest->bytes[100]^=1;
 power_loss();model(&restored,500);assert(p_storage_load(&restored,500));
 assert(restored.volume_index==1 && p_is_known(&restored,0) && !p_is_known(&restored,1));
 identity_survives();
}
static void all_corrupt_keeps_defaults_and_unrelated(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=1;assert(p_storage_save(&m,1));m.volume_index=4;assert(p_storage_save(&m,2));
 record_t *a=find(durable,2,"slot0",false),*b=find(durable,2,"slot1",false);
 assert(a&&b);a->bytes[1]^=1;b->bytes[5]^=1;
 power_loss();model(&restored,500);assert(!p_storage_load(&restored,500));
 assert(restored.page==P_HOME && restored.volume_index==5 && restored.duration_index==1 && p_known_count(&restored)==0 && restored.dirty);
 identity_survives();
 restored.volume_index=3;assert(p_storage_save(&restored,501));
 power_loss();model(&m,600);assert(p_storage_load(&m,600) && m.volume_index==3);
 identity_survives();
}
static void no_free_pages_never_erases(void) {
 p_model_t m;model(&m,0);init_result=ESP_ERR_NVS_NO_FREE_PAGES;
 assert(!p_storage_load(&m,0));m.dirty=true;assert(!p_storage_save(&m,1) && m.dirty);
 assert(m.volume_index==5 && m.page==P_HOME);identity_survives();
}
static void new_version_never_erases(void) {
 p_model_t m;model(&m,0);init_result=ESP_ERR_NVS_NEW_VERSION_FOUND;
 assert(!p_storage_load(&m,0));m.dirty=true;assert(!p_storage_save(&m,1) && m.dirty);
 assert(m.volume_index==5 && m.page==P_HOME);identity_survives();
}
static void failed_reload_invalidates_writer(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=1;assert(p_storage_save(&m,1));
 init_result=ESP_ERR_NVS_NO_FREE_PAGES;model(&restored,100);
 assert(!p_storage_load(&restored,100));restored.volume_index=4;restored.dirty=true;
 assert(!p_storage_save(&restored,101) && restored.dirty);
 init_result=ESP_OK;power_loss();model(&m,200);assert(p_storage_load(&m,200));
 assert(m.volume_index==1);identity_survives();
}
static void set_failure_keeps_previous_record(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.volume_index=1;assert(p_storage_save(&m,1));
 m.volume_index=4;m.dirty=true;set_fails=true;assert(!p_storage_save(&m,2) && m.dirty);
 power_loss();model(&restored,100);assert(p_storage_load(&restored,100));
 assert(restored.volume_index==1);identity_survives();
}
static void maze_stats_roundtrip(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.maze.unlocked_level=3;m.maze.best_ms[0]=4120;m.maze.best_ms[2]=9850;
 m.maze.total_clears=5;m.maze.trap_falls=7;m.maze.save_dirty=true;
 assert(p_storage_save_maze(&m) && !m.maze.save_dirty);
 power_loss();model(&restored,500);assert(p_storage_load(&restored,500));
 assert(restored.maze.unlocked_level==3 && restored.maze.best_ms[0]==4120 && restored.maze.best_ms[2]==9850);
 assert(restored.maze.total_clears==5 && restored.maze.trap_falls==7);
 identity_survives();
}
static void imu_cal_roundtrip(void) {
 p_model_t m,restored;model(&m,0);assert(p_storage_load(&m,0));
 m.imu_cal.valid=true;m.imu_cal.has_accel=true;
 m.imu_cal.accel_bias[0]=0.04f;m.imu_cal.accel_bias[1]=-0.02f;m.imu_cal.accel_bias[2]=0.01f;
 m.imu_cal.gyro_bias[0]=14.5f;m.imu_cal.gyro_bias[1]=-8.25f;m.imu_cal.gyro_bias[2]=3.0f;
 m.imu_cal.save_dirty=true;
 assert(p_storage_save_imu_cal(&m) && !m.imu_cal.save_dirty);
 power_loss();model(&restored,500);assert(p_storage_load(&restored,500));
 assert(restored.imu_cal.valid && restored.imu_cal.has_accel);
 assert(restored.imu_cal.gyro_bias[0]>14.4f && restored.imu_cal.gyro_bias[0]<14.6f);
 assert(restored.imu_cal.accel_bias[0]>0.039f && restored.imu_cal.accel_bias[0]<0.041f);
 identity_survives();
}
int main(void) {
 const struct { const char *name;void (*run)(void); } tests[]={
  {"first save and alternating records",first_save_and_alternation},
  {"commit failure and power loss",failed_commit_power_loss},
  {"newest corrupt slot fallback",newest_corruption_fallback},
  {"all corrupt defaults and unrelated data",all_corrupt_keeps_defaults_and_unrelated},
  {"NO_FREE_PAGES without erase",no_free_pages_never_erases},
  {"NEW_VERSION without erase",new_version_never_erases},
  {"set failure retains previous record",set_failure_keeps_previous_record},
  {"failed reload invalidates stale writer",failed_reload_invalidates_writer},
  {"maze stats persistence",maze_stats_roundtrip},
  {"imu calibration persistence",imu_cal_roundtrip}
 };
 unsigned failed=0;
 for(unsigned i=0;i<sizeof(tests)/sizeof(tests[0]);i++) {
  fflush(NULL);pid_t child=fork();assert(child>=0);
  if(child==0) { seed_identity();tests[i].run();_exit(0); }
  int status=0;assert(waitpid(child,&status,0)==child);
  bool ok=WIFEXITED(status)&&WEXITSTATUS(status)==0;
  printf("storage: %s: %s\n",tests[i].name,ok?"PASS":"FAIL");if(!ok) failed++;
 }
 return failed?EXIT_FAILURE:EXIT_SUCCESS;
}
