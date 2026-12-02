#include "passport_chime.h"
#include <stdbool.h>
#include <string.h>
extern const uint8_t p_chime_packed[];
extern const uint16_t p_chime_offsets[P_CHIME_SAMPLES/64+1];
extern const uint32_t p_chime_packed_size;
typedef struct {const uint8_t *data;size_t size,bit;} bits_t;
static bool read_bits(bits_t *r,unsigned count,uint32_t *value){
    if(count>16||r->bit+count>r->size*8)return false;
    *value=0;
    for(unsigned i=0;i<count;i++,r->bit++)*value=(*value<<1)|((r->data[r->bit/8]>>(7-r->bit%8))&1);
    return true;
}
static int16_t signed_le16(const uint8_t *p){
    int32_t v=(int32_t)p[0]|((int32_t)p[1]<<8);return (int16_t)(v<32768?v:v-65536);
}
static bool decode_block(unsigned block,int16_t pcm[64]){
    if(block>=P_CHIME_SAMPLES/64)return false;
    size_t begin=p_chime_offsets[block],end=p_chime_offsets[block+1];
    if(end<begin||end>p_chime_packed_size||end-begin<5)return false;
    const uint8_t *p=p_chime_packed+begin;unsigned k=p[0];if(k>15)return false;
    pcm[0]=signed_le16(p+1);pcm[1]=signed_le16(p+3);
    bits_t bits={p+5,end-begin-5,0};
    for(unsigned i=2;i<64;i++){
        uint32_t q=0,bit,remainder;
        do {if(!read_bits(&bits,1,&bit))return false;if(bit&&++q>(262142u>>k))return false;}while(bit);
        if(!read_bits(&bits,k,&remainder))return false;
        uint32_t v=(q<<k)|remainder;
        int32_t residual=(v&1)?-(int32_t)(v/2)-1:(int32_t)(v/2);
        int32_t sample=2*(int32_t)pcm[i-1]-pcm[i-2]+residual;
        if(sample<-32768||sample>32767)return false;
        pcm[i]=(int16_t)sample;
    }
    return true;
}
void p_chime_samples(uint32_t offset,int16_t *pcm,size_t count) {
    if(!count)return;
    memset(pcm,0,count*sizeof(*pcm));
    size_t available=offset<P_CHIME_SAMPLES?P_CHIME_SAMPLES-offset:0;
    if(available>count)available=count;
    while(available){
        int16_t decoded[64];unsigned skip=offset%64;size_t take=64-skip;
        if(take>available)take=available;
        if(!decode_block(offset/64,decoded))return;
        memcpy(pcm,decoded+skip,take*sizeof(*pcm));
        pcm+=take;offset+=(uint32_t)take;available-=take;
    }
}
