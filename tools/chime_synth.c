#include "passport_chime.h"
#include <math.h>
void p_chime_samples(uint32_t offset,int16_t *pcm,size_t count) {
    static const float start[]={0.0f,0.20f,0.40f,0.72f};
    static const float frequency[]={523.251f,659.255f,783.991f,1046.502f};
    for(size_t i=0;i<count;i++){
        if((uint64_t)offset+i>=P_CHIME_SAMPLES){pcm[i]=0;continue;}
        float t=(float)(offset+(uint32_t)i)/(float)P_CHIME_HZ;
        float value=0;
        for(unsigned n=0;n<4;n++){
            float age=t-start[n];
            if(age<0||age>=0.68f)continue;
            float attack=age<0.009f?age/0.009f:1.0f;
            float tail=age>0.64f?(0.68f-age)/0.04f:1.0f;
            float phase=6.28318530718f*frequency[n]*age;
            value+=4500.0f*attack*tail*expf(-5.5f*age)*
                   (sinf(phase)+0.20f*sinf(2.01f*phase)+0.08f*sinf(3.0f*phase));
        }
        pcm[i]=(int16_t)value;
    }
}
