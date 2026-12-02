#include "passport_pad.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void session_contract(void) {
    const uint32_t start=UINT32_MAX-1000;
    p_pad_session_t s={0};
    uint8_t claim[]={PAD_CLAIM,PAD_VERSION,0};
    assert(!p_pad_write(&s,claim,3,start));
    claim[2]=1;assert(p_pad_write(&s,claim,3,start));
    p_pad_packet_t p=p_pad_status(&s,start,true,false);
    assert(p.length==4&&!memcmp(p.bytes,(uint8_t[]){1,1,1,1|PAD_CAP_RACE|PAD_CAP_AXES},4));
    assert(!p_pad_status(&s,start+1,true,false).length);
    assert(p_pad_status(&s,start+2,true,true).bytes[3]==(3|PAD_CAP_RACE|PAD_CAP_AXES));
    uint8_t field[]={PAD_TITLE,255,'A'};
    assert(!p_pad_write(&s,field,3,start+3));
    field[0]=PAD_HINT;assert(!p_pad_write(&s,field,3,start+4));
    field[0]=PAD_VALUE;field[1]=0;assert(!p_pad_write(&s,field,3,start+5));
    field[1]=255;field[2]='B';assert(!p_pad_write(&s,field,3,start+6));
    field[0]=PAD_HINT;field[2]='C';assert(p_pad_write(&s,field,3,start+7)&&s.has_screen);
    assert(!strcmp(s.screen.line[0],"A")&&!strcmp(s.screen.line[1],"B")&&!strcmp(s.screen.line[2],"C"));
    assert(p_pad_write(&s,claim,3,start+8000)&&s.has_screen);
    assert(p_pad_status(&s,start+7999,true,true).length==4 && s.slot==1 && s.claimed_at==start);
    claim[2]=2;assert(p_pad_write(&s,claim,3,start+8100)&&!s.has_screen);
    assert(p_pad_status(&s,start+8100,true,true).bytes[2]==2);
    assert(!p_pad_status(&s,start+23101,true,true).length&&!s.slot);
}

/* Line transport for tools/check_tideline_playtest.cjs. It drives the exact C
 * parser and motion adapter linked into the app with the official web client. */
static int bridge(void) {
    char line[200];p_pad_session_t s={0};p_pad_motion_t motion={0};
    uint32_t now=0;
    while(fgets(line,sizeof line,stdin)){
        p_pad_packet_t p={0};
        if(line[0]=='W'){
            uint8_t data[20];unsigned value;size_t n=0;
            const char *pos=line+1;
            while(n<sizeof data && sscanf(pos,"%2x",&value)==1){
                data[n++]=(uint8_t)value;pos+=2;
            }
            p_pad_write(&s,data,n,now);
            p=p_pad_status(&s,now,true,motion.badminton.calibrated);
        }else if(line[0]=='F'){
            int a[3],g[3],flags;
            if(sscanf(line+1,"%u %d %d %d %d %d %d %d",&now,&a[0],&a[1],&a[2],&g[0],&g[1],&g[2],&flags)!=8)return 2;
            if(flags&1){
                float accel[3],gyro[3];
                for(int i=0;i<3;i++){accel[i]=a[i]/8192.f;gyro[i]=g[i]/64.f;}
                p_pad_motion_sample(&motion,now,accel,gyro,&p);
            }
        }else if(line[0]=='D'){
            float a[3],g[3];unsigned held,valid;
            if(sscanf(line+1,"%u %f %f %f %f %f %f %u %u",&now,a,a+1,a+2,g,g+1,g+2,&held,&valid)!=9)return 2;
            p_pad_drive_t d={0};p_pad_packet_t shot={0};
            if(valid)d=p_pad_motion_sample(&motion,now,a,g,&shot);
            p=p_pad_drive_packet(&d,s.mode,(uint8_t)held,now);
        }else if(line[0]=='S'){
            printf("%s|%s|%s\n",s.screen.line[0],s.screen.line[1],s.screen.line[2]);fflush(stdout);continue;
        }else if(line[0]=='Q'){return 0;}
        else return 2;
        for(unsigned i=0;i<p.length;i++)printf("%02x",p.bytes[i]);
        puts("");fflush(stdout);
    }
    return 0;
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--bridge"))return bridge();
    session_contract();puts("P1/P2, flags, atomic score frames, rollover and lease expiry passed.");
    return 0;
}
