/* Real managed codec volume conversion + real source assets; no device claims. */
#include "esp_codec_dev_vol.h"
#include "passport_boot_audio.h"
#include "passport_chime.h"
#include <assert.h>
#include <stdbool.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static void measured(bool boot){
 p_boot_audio_t decoder={0};int16_t pcm[320];unsigned peak=0,source_peak=0,count=0;double power=0;
 unsigned total=boot?P_BOOT_AUDIO_SAMPLES:P_CHIME_SAMPLES;
 while(count<total){
  size_t n=total-count;if(n>320)n=320;
  if(boot)assert(p_boot_audio_next(&decoder,pcm,n)==n);else p_chime_samples(count,pcm,n);
  for(unsigned i=0;i<n;i++){
   unsigned raw=(unsigned)abs(pcm[i]);if(raw>source_peak)source_peak=raw;
   int v=pcm[i]*7/(boot?5:2);unsigned amp=(unsigned)abs(v);if(amp>peak)peak=amp;power+=(double)v*v;
  }count+=(unsigned)n;
 }
 assert(source_peak==(boot?15272u:6151u));assert(peak==(boot?21380u:21528u));
 double dbfs=20*log10(peak/32768.0),rms=10*log10(power/count/(32768.0*32768.0));
 assert(dbfs+3.5<0); /* Actual DAC maximum100%=+3.5dB; no digital saturation. */
 printf("%s:peak=%u %.3fdBFS,RMS=%.3fdBFS;95%% DAC+1dB;100%% DAC+3.5dB leaves%.3fdB headroom\n",boot?"boot":"bell",peak,dbfs,rms,-dbfs-3.5);
}
int main(void){
 esp_codec_dev_hw_gain_t hw={.pa_voltage=5,.codec_dac_voltage=3.3f};
 float hw_db=esp_codec_dev_col_calc_hw_gain(&hw);assert(hw_db< -3.60f&&hw_db> -3.62f);
 const esp_codec_dev_vol_range_t range={.min_vol={0,-95.5f},.max_vol={255,32}};
 for(unsigned v=0;v<=100;v++){
  float db=v?(float)v*0.5f-50:-96;
  int reg=esp_codec_dev_vol_calc_reg(&range,db-hw_db);assert(reg==(v?98+(int)v:6));
  if(v==50||v==95||v==100)printf("volume%u%%:curve%.1fdB,REG32=0x%02X,DAC%.1fdB\n",v,db,reg,esp_codec_dev_vol_calc_db(&range,reg));
 }
 measured(true);measured(false);puts("managed codec101 volume steps,boot/bell peaks+RMS and DAC headroom passed");
}
