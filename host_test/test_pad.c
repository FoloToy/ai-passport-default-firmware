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
    const uint8_t caps=PAD_CAP_RACE|PAD_CAP_AXES|PAD_CAP_WIDGETS|PAD_CAP_MOTION;
    assert(p.length==4&&!memcmp(p.bytes,(uint8_t[]){1,1,1,1|caps},4));
    assert(!p_pad_status(&s,start+1,true,false).length);
    assert(p_pad_status(&s,start+2,true,true).bytes[3]==(3|caps));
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
    /* A zone page hands the pad back without dropping the link. */
    const uint8_t release[]={PAD_CLAIM,PAD_VERSION,0};
    assert(p_pad_write(&s,claim,3,start+24000)&&s.slot==2);
    assert(p_pad_write(&s,release,3,start+24002)&&!s.slot&&!s.has_screen&&!s.mode);
    assert(!p_pad_write(&s,release,3,start+24003)&&!p_pad_status(&s,start+24004,true,true).length);
}

/* A widget screen is only published whole and in one revision (staging a widget
 * reports no change); values are free-running int16 slots that never touch the layout. */
static void widget_contract(void) {
    p_pad_session_t s={0};const uint8_t claim[]={PAD_CLAIM,PAD_VERSION,1,PAD_MOTION};
    assert(p_pad_write(&s,claim,4,10)&&s.mode==PAD_MOTION);
    const uint8_t bar[]={PAD_WIDGET,7,0,PAD_W_BAR,PAD_SRC_ROLL,90,'S','T','E','E','R'};
    const uint8_t number[]={PAD_WIDGET,7,1,PAD_W_NUMBER,0,0,'K','M','/','H'};
    const uint8_t show[]={PAD_LAYOUT,7,2,1};
    assert(!p_pad_write(&s,bar,sizeof bar,11)&&!s.layout.count);
    assert(!p_pad_write(&s,show,4,12)&&!s.layout.count);
    assert(!p_pad_write(&s,number,sizeof number,13)&&!s.layout.count);
    assert(p_pad_write(&s,show,4,14)&&s.layout.count==2&&s.layout.rotation==1&&s.layout.revision==7);
    assert(!strcmp(s.layout.widget[0].label,"STEER")&&s.layout.widget[0].range==90&&s.layout.widget[1].type==PAD_W_NUMBER);
    const uint8_t values[]={PAD_VALUES,0x9c,0xff,0x10,0x27};
    assert(p_pad_write(&s,values,5,15)&&s.values[0]==-100&&s.values[1]==10000&&s.layout.count==2);
    assert(!p_pad_write(&s,values,4,16));
    const uint8_t unknown[]={PAD_WIDGET,8,0,PAD_W_TYPES,0,0,'X'};
    assert(!p_pad_write(&s,unknown,sizeof unknown,17));
    const uint8_t clear[]={PAD_LAYOUT,9,0,0};
    assert(p_pad_write(&s,clear,4,18)&&!s.layout.count&&s.slot==1);
}

/* Raw frames are in the screen frame: lying face up reads +1 g on z. */
static void motion_contract(void) {
    p_pad_motion_t motion={0};p_pad_packet_t stroke={0};
    const float flat[3]={0,0,-1},still[3]={0,0,0};
    p_pad_drive_t d=p_pad_motion_sample(&motion,100,flat,still,&stroke);
    assert(d.raw_valid&&!d.accel_mg[0]&&!d.accel_mg[1]&&d.accel_mg[2]==1000);
    const float tilt[3]={0.5f,-0.25f,-1},spin[3]={10,-20,30};
    d=p_pad_motion_sample(&motion,140,tilt,spin,&stroke);
    assert(d.accel_mg[0]==-250&&d.accel_mg[1]==500&&d.accel_mg[2]==1000);
    assert(d.gyro_dps[0]==-20&&d.gyro_dps[1]==10&&d.gyro_dps[2]==-30);
    p_pad_packet_t p=p_pad_motion_packet(&d,5,200);
    assert(p.length==PAD_MOTION_BYTES&&p.bytes[0]==PAD_MOTION_FRAME&&p.bytes[13]==5&&p.bytes[14]==1);
    assert((int16_t)(p.bytes[1]|p.bytes[2]<<8)==-250&&(int16_t)(p.bytes[11]|p.bytes[12]<<8)==-30);
    p=p_pad_motion_packet(&d,5,261);
    assert(!p.bytes[14]&&!p.bytes[1]&&!p.bytes[2]&&p.bytes[13]==5);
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
        }else if(line[0]=='M'){
            float a[3],g[3];unsigned held,valid;
            if(sscanf(line+1,"%u %f %f %f %f %f %f %u %u",&now,a,a+1,a+2,g,g+1,g+2,&held,&valid)!=9)return 2;
            p_pad_drive_t d={0};p_pad_packet_t shot={0};
            if(valid)d=p_pad_motion_sample(&motion,now,a,g,&shot);
            p=p_pad_motion_packet(&d,(uint8_t)held,now);
        }else if(line[0]=='L'){
            printf("%u %u",s.layout.count,s.layout.rotation);
            for(unsigned i=0;i<s.layout.count;i++){
                const pad_widget_t *w=&s.layout.widget[i];printf(";%u:%u:%u:%s",w->type,w->src,w->range,w->label);
            }
            for(unsigned i=0;i<PAD_VALUE_SLOTS;i++)printf("%c%d",i?',':'#',s.values[i]);
            puts("");fflush(stdout);continue;
        }else if(line[0]=='S'){
            printf("%s|%s|%s\n",s.screen.line[0],s.screen.line[1],s.screen.line[2]);fflush(stdout);continue;
        }else if(line[0]=='C'){
            printf("%u %u\n",s.slot,s.mode);fflush(stdout);continue;
        }else if(line[0]=='Q'){return 0;}
        else return 2;
        for(unsigned i=0;i<p.length;i++)printf("%02x",p.bytes[i]);
        puts("");fflush(stdout);
    }
    return 0;
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--bridge"))return bridge();
    session_contract();widget_contract();motion_contract();
    puts("P1/P2, flags, atomic score frames, widgets, motion frames, rollover and lease expiry passed.");
    return 0;
}
