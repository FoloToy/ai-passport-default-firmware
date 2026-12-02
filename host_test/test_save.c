#include "passport_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p,uint32_t n) { for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(n>>(8*i)); }
static void re_crc(uint8_t *p,size_t n) { put32(p+n-4,p_crc32(p,n-4)); }

/* Catches incorrect CRC variant, absent fields, and countdown across power-off. */
static void roundtrip_and_pause(void) {
 p_model_t a,b; uint8_t data[P_SAVE_CAP]; uint32_t seq=0;
 assert(p_crc32("123456789",9)==0xcbf43926u);
 p_init(&a,8192,42,4,100); a.known[0]=5; a.saved[1023]=128;
 a.learn_cursor=8191; a.word_index=8191; a.volume_index=4; a.brightness_index=2;
 a.timer_state=P_TIMER_RUNNING; a.deadline_ms=(UINT64_C(1)<<40)+123456;
 a.completed=17;a.legacy_best=UINT32_MAX;
 size_t n=p_save_encode(&a,91,UINT64_C(1)<<40,data,sizeof(data));
 assert(n>2048 && n<=P_SAVE_CAP);
 p_init(&b,8192,42,4,9999);
 assert(p_save_decode(&b,data,n,UINT64_C(1)<<45,&seq));
 assert(seq==91 && b.timer_state==P_TIMER_PAUSED && b.remaining_ms==123456);
 assert(b.page==P_HOME && b.learn_cursor==8191 && b.volume_index==4 && b.brightness_index==2);
 assert(p_known_count(&b)==2 && p_saved_count(&b)==1 && b.completed==17 && !b.dirty);
 assert(p_remaining(&b,(UINT64_C(1)<<45)+999999)==123456);
 assert(b.legacy_best==UINT32_MAX);
 assert(p_save_encode(&a,1,0,data,8)==0);
}

/* Catches validation after partial mutation, ignored identity, and truncated records. */
static void rejects_corruption_without_mutation(void) {
 p_model_t a,b,before; uint8_t good[P_SAVE_CAP],bad[P_SAVE_CAP]; uint32_t seq=777;
 p_init(&a,3,42,4,0); size_t n=p_save_encode(&a,1,0,good,sizeof(good)); assert(n>0);
 p_init(&b,3,42,4,9); b.page=P_MORE; before=b;
 for(size_t i=0;i<n;i++) {
  memcpy(bad,good,n); bad[i]^=1;
  assert(!p_save_decode(&b,bad,n,20,&seq));
  assert(memcmp(&b,&before,sizeof(b))==0 && seq==777);
 }
 assert(!p_save_decode(&b,good,n-1,20,&seq));
 p_model_t migrated;p_init(&migrated,0,0,4,0);
 assert(p_save_decode(&migrated,good,n,20,NULL)); /* no catalog after study removal */
 assert(migrated.volume_index==5&&migrated.focus_minutes==25);
 /* Wire schema: version u16 at4; count u16 at16; options at20..23; cursor u16 at24;
    timer state at26, phase27, remaining u32 at28, best at40, maps at44. */
 static const struct { unsigned offset; uint8_t value; } mutations[]={
  {4,7},{18,3},{19,2},{16,255},{20,6},{21,3},{22,3},{23,2},{24,3},{26,4},{27,2},{28,255},{55,1}
 };
 b=before;
 for(unsigned i=0;i<sizeof(mutations)/sizeof(mutations[0]);i++) {
  memcpy(bad,good,n); bad[mutations[i].offset]=mutations[i].value;
  if(mutations[i].offset==16)bad[17]=255;
  if(mutations[i].offset==28) put32(bad+28,UINT32_MAX);
  re_crc(bad,n); assert(!p_save_decode(&b,bad,n,20,&seq));
  assert(memcmp(&b,&before,sizeof(b))==0);
 }
 /* unused bits of final bitmap byte are invalid even with a correct checksum */
 memcpy(bad,good,n); bad[52]=128; re_crc(bad,n);
 assert(!p_save_decode(&b,bad,n,20,&seq));
}

/* Catches slot order bias, failure to recover one valid slot, and sequence wrap. */
static void two_slots_and_wrap(void) {
 p_model_t a,b,before; uint8_t s0[P_SAVE_CAP],s1[P_SAVE_CAP]; uint32_t seq=0;
 p_init(&a,3,7,4,0); a.volume_index=1;
 size_t n0=p_save_encode(&a,UINT32_MAX,0,s0,sizeof(s0));
 a.volume_index=4; size_t n1=p_save_encode(&a,0,0,s1,sizeof(s1));
 p_init(&b,3,7,4,9);
 assert(p_save_restore(&b,s0,n0,s1,n1,10,&seq)==1 && seq==0 && b.volume_index==4);
 s1[0]^=1;
 assert(p_save_restore(&b,s0,n0,s1,n1,10,&seq)==0 && seq==UINT32_MAX && b.volume_index==1);
 s0[0]^=1; before=b;
 assert(p_save_restore(&b,s0,n0,s1,n1,10,&seq)==-1 && memcmp(&b,&before,sizeof(b))==0);
 assert(p_save_restore(&b,NULL,0,NULL,0,10,&seq)==-1);
}

static void restores_v1_without_losing_progress(void) {
 /* Frozen v1 layout, independently constructed; never produced by v2 encoder. */
 uint8_t old[2092]={0},fresh[P_SAVE_CAP];uint32_t seq=0;p_model_t m;
 memcpy(old,"PFO1",4);old[4]=1;old[6]=40;put32(old+8,sizeof old);put32(old+12,77);
 old[16]=3;old[20]=4;old[21]=2;old[22]=1;old[24]=2;
 old[26]=P_TIMER_RUNNING;old[27]=P_FOCUS;put32(old+28,123456);
 put32(old+32,9);put32(old+36,7);old[40]=5;old[40+1024]=2;re_crc(old,sizeof old);
 p_init(&m,0,0,4,0);assert(p_save_decode(&m,old,sizeof old,500,&seq));
 assert(seq==77 && m.legacy_best==0 && m.timer_state==P_TIMER_PAUSED && m.remaining_ms==123456);
 assert(m.volume_index==4 && m.brightness_index==2 && m.completed==9 && m.learn_cursor==2);
 assert(p_is_known(&m,0) && p_is_known(&m,2) && p_is_saved(&m,1));
 m.legacy_best=73;size_t n=p_save_encode(&m,78,600,fresh,sizeof fresh);assert(n==2104);
 p_init(&m,3,7,4,0);assert(p_save_restore(&m,old,sizeof old,fresh,n,700,&seq)==1);
 assert(m.legacy_best==73 && seq==78 && p_known_count(&m)==2 && p_saved_count(&m)==1);
 fresh[53]^=1;assert(p_save_restore(&m,old,sizeof old,fresh,n,700,&seq)==0);
 assert(m.legacy_best==0 && seq==77 && p_known_count(&m)==2);
}

static void custom_time_and_v2_migration(void) {
 p_model_t m,n;uint8_t record[P_SAVE_CAP];uint32_t seq=0;p_init(&m,3,7,4,0);
 m.focus_minutes=31;m.break_minutes=7;m.timer_state=P_TIMER_RUNNING;m.deadline_ms=123456;m.legacy_best=81;m.known[0]=5;
 size_t len=p_save_encode(&m,5,0,record,sizeof record);assert(len==2104&&record[4]==6);
 p_init(&n,3,7,4,0);assert(p_save_decode(&n,record,len,100000,&seq));
 assert(n.focus_minutes==31&&n.break_minutes==7&&n.timer_cycle_ms==1500000&&n.remaining_ms==123456&&n.legacy_best==81);
 const unsigned bad_offsets[]={44,46,48};
 for(unsigned i=0;i<3;i++){uint8_t bad[P_SAVE_CAP];memcpy(bad,record,len);bad[bad_offsets[i]]=0;bad[bad_offsets[i]+1]=0;if(i==2)put32(bad+48,1);re_crc(bad,len);p_model_t before=n;assert(!p_save_decode(&n,bad,len,0,&seq)&&!memcmp(&n,&before,sizeof n));}
 uint8_t v2[2096]={0};memcpy(v2,"PFO1",4);v2[4]=2;v2[6]=44;put32(v2+8,sizeof v2);put32(v2+12,9);
 v2[16]=3;v2[20]=2;v2[21]=1;v2[22]=2;v2[26]=P_TIMER_PAUSED;put32(v2+28,100000);put32(v2+36,7);put32(v2+40,99);v2[44]=3;v2[1068]=4;re_crc(v2,sizeof v2);
 p_init(&n,0,0,4,0);assert(p_save_decode(&n,v2,sizeof v2,0,&seq));
 assert(n.focus_minutes==45&&n.break_minutes==5&&n.timer_cycle_ms==2700000&&n.remaining_ms==100000&&n.legacy_best==99&&p_known_count(&n)==2&&p_saved_count(&n)==1);
}

static void themes_roundtrip_and_v4_migration(void){
 p_model_t m,n;uint8_t record[P_SAVE_CAP];p_init(&m,0,0,384,0);
 m.volume_index=3;m.volume_user_set=true;m.legacy_best=71;m.completed=9;
 for(unsigned theme=0;theme<P_THEME_COUNT;theme++){
  m.theme=(p_theme_t)theme;size_t len=p_save_encode(&m,4,0,record,sizeof record);assert(len==2104&&record[4]==6);
  p_init(&n,0,0,384,0);assert(p_save_decode(&n,record,len,1,NULL));
  assert(n.theme==theme&&!n.dirty&&n.volume_index==3&&n.legacy_best==71&&n.completed==9);
 }
 record[4]=5;record[19]=0;re_crc(record,2104);
 assert(p_save_decode(&n,record,2104,1,NULL)&&!n.tutorial_seen&&n.dirty&&n.theme==P_THEME_PINK&&n.completed==9);
 /* Independently defined v4 options: offset18 was reserved, volume choice kept. */
 record[4]=4;record[18]=0;re_crc(record,2104);
 assert(p_save_decode(&n,record,2104,1,NULL));
 assert(n.theme==P_THEME_CYBER&&n.dirty&&n.volume_user_set&&n.volume_index==3&&n.legacy_best==71);
 m.theme=P_THEME_COUNT;assert(!p_save_encode(&m,5,0,record,sizeof record));
}
int main(void) { themes_roundtrip_and_v4_migration(); custom_time_and_v2_migration(); roundtrip_and_pause(); rejects_corruption_without_mutation(); two_slots_and_wrap(); restores_v1_without_losing_progress(); puts("save: 5 behavioral groups passed"); return 0; }
