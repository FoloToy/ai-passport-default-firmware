#include "hal.h"
#include "install_engine.h"
#include "update_contract.h"
#include "install_layout.h"
#include "install_stream.h"
#include "installer_handoff.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static uint8_t flash[0x800000],*source;
static size_t length;
static unsigned opens,erases,last_progress;
static bool fail_table,fail_second,short_file;
struct fake_stream {size_t pos;unsigned pass;};
static struct fake_stream stream;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c){
    assert(c->disable_auto_redirect && (!strcmp(c->url,"https://fixture.local/play") || !strcmp(c->url,UPDATE_DOWNLOAD_URL)));
    stream=(struct fake_stream){.pass=++opens};return &stream;
}
int esp_http_client_open(esp_http_client_handle_t c,int n){(void)c;(void)n;return ESP_OK;}
int esp_http_client_fetch_headers(esp_http_client_handle_t c){(void)c;return (int)length-(short_file?1:0);}
int esp_http_client_get_status_code(esp_http_client_handle_t c){(void)c;return 200;}
int esp_http_client_read(esp_http_client_handle_t c,char *p,int size){
    if(fail_second && c->pass==2 && c->pos>=0x9100)return -1;
    size_t n=(size_t)size;
    if(n>length-c->pos)n=length-c->pos;
    if(n>1387)n=1387;
    memcpy(p,source+c->pos,n);c->pos+=n;return (int)n;
}
int esp_http_client_cleanup(esp_http_client_handle_t c){(void)c;return ESP_OK;}
static bool allow_vault_write;
static bool safe(uint32_t at,size_t n){
    if(!n || at<0x8000 || at>=0x6ba000 || n>0x6ba000-at)return false;
    if(allow_vault_write)return true;
    return at>=PASSPORT_ID_END || at+n<=PASSPORT_ID_START;
}
int esp_flash_read(void *chip,void *p,uint32_t at,size_t n){(void)chip;assert(at+n<=sizeof flash);memcpy(p,flash+at,n);return 0;}
int esp_flash_erase_region(void *chip,uint32_t at,uint32_t n){
    (void)chip;assert(safe(at,n)&&!(at%0x1000)&&!(n%0x1000));erases++;memset(flash+at,255,n);return 0;
}
int esp_flash_write(void *chip,const void *data,uint32_t at,uint32_t n){
    (void)chip;assert(safe(at,n));if(fail_table && at==0x8000)return ESP_FAIL;
    const uint8_t *p=data;for(uint32_t i=0;i<n;i++){assert((flash[at+i]&p[i])==p[i]);flash[at+i]=p[i];}return 0;
}
int esp_image_verify(int mode,const esp_partition_pos_t *p,esp_image_metadata_t *m){
    (void)mode;install_stream_t app={0};const uint8_t *img=flash+p->offset;
    if(!install_stream_feed(&app,img,p->size,p->size)||!app.size)return ESP_FAIL;
    uint32_t cursor=24;uint8_t xor=0xef;
    for(unsigned i=0;i<img[1];i++){
        uint32_t n;memcpy(&n,img+cursor+4,4);cursor+=8;
        for(unsigned j=0;j<n;j++)xor^=img[cursor++];
    }
    uint32_t data_end=(cursor+16)&~15u;
    if(img[data_end-1]!=xor)return ESP_FAIL;
    if(img[23]){uint8_t digest[32];mbedtls_sha256_context sha;SHA_BEGIN(&sha);SHA_FEED(&sha,img,data_end);SHA_END(digest,&sha);
        if(memcmp(digest,img+data_end,32))return ESP_FAIL;}
    m->image_len=app.size;return ESP_OK;
}
static bool restarted;
void esp_restart(void){restarted=true;}
static void entry(uint8_t *at,uint8_t type,uint8_t sub,uint32_t off,uint32_t len,const char *name){
    memset(at,0,32);at[0]=0xaa;at[1]=0x50;at[2]=type;at[3]=sub;
    memcpy(at+4,&off,4);memcpy(at+8,&len,4);memcpy(at+12,name,strlen(name));
}
static void table(uint8_t *t,bool identity) {
    memset(t,255,INSTALL_TABLE_SIZE);
    entry(t,1,2,0x9000,0x6000,"nvs");entry(t+32,1,1,0xf000,0x1000,"phy_init");
    entry(t+64,0,0,0x10000,identity?0x300000:0x650000,"factory");
    unsigned n=3;
    if(identity)entry(t+32*n++,1,2,PASSPORT_ID_START,0x4000,"legacy_cardid");
    uint8_t *md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
}
static void setup(void){
    opens=erases=last_progress=0;fail_table=fail_second=short_file=restarted=false;
    memset(flash,255,sizeof flash);table(flash+0x8000,true);
    memset(flash+PASSPORT_ID_START,0x52,0x4000);memset(flash+0x6bc000,0x3a,0x4000);
    memset(flash+0x6c0000,0xa9,0x140000);
}
static install_source_t descriptor(uint32_t offset,uint8_t hash[32]){
    mbedtls_sha256_context ctx;SHA_BEGIN(&ctx);SHA_FEED(&ctx,source,length);SHA_END(hash,&ctx);
    return (install_source_t){"https://fixture.local/play",hash,(uint32_t)length,offset};
}
static void progress(unsigned p){assert(p>=last_progress&&p<=99);last_progress=p;}
static void self_update_test(uint32_t app_bytes){
    setup();memcpy(flash+0x8000,source+0x8000,INSTALL_TABLE_SIZE);
    memset(flash+0x9000,0x73,0x6000);memset(flash+0x600000,0x29,0xa0000);
    uint8_t *backup=malloc(sizeof flash);assert(backup);memcpy(backup,flash,sizeof flash);
    uint8_t hash[32];
    install_source_t job=descriptor(UPDATE_APP_OFFSET,hash);
    job.url=UPDATE_DOWNLOAD_URL;job.expected_version="9.9.9+wrong";
    assert(installer_apply(&job,progress)==ESP_ERR_INVALID_VERSION && erases==0);
    char version[32];assert(update_read_descriptor(source+UPDATE_APP_OFFSET+32,version));job.expected_version=version;
    opens=last_progress=0;hash[0]^=1;
    assert(installer_apply(&job,progress)==ESP_ERR_INVALID_CRC && !erases);hash[0]^=1;
    opens=last_progress=0;fail_second=true;
    assert(installer_apply(&job,progress)!=ESP_OK && erases && flash[INSTALL_JOURNAL]!=255);
    assert(wifi_install_repair_table()==ESP_OK);
    opens=last_progress=0;fail_second=false;fail_table=true;
    assert(installer_apply(&job,progress)==ESP_OK && opens==2 && last_progress==99);
    assert(!memcmp(flash+UPDATE_APP_OFFSET,source+UPDATE_APP_OFFSET,app_bytes));
    assert(!memcmp(flash,backup,UPDATE_APP_OFFSET));
    uint32_t end=UPDATE_APP_OFFSET+((app_bytes+4095)&~4095u);
    assert(!memcmp(flash+end,backup+end,INSTALL_JOURNAL-end));
    assert(!memcmp(flash+PASSPORT_REQUEST_ADDR,backup+PASSPORT_REQUEST_ADDR,sizeof flash-PASSPORT_REQUEST_ADDR));
    assert(flash[INSTALL_JOURNAL]==255);
    free(backup);
}
static void run(const char *path){
    if(path){
        FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);length=(size_t)ftell(f);rewind(f);
        source=malloc(length);assert(source&&fread(source,1,length,f)==length);fclose(f);
    }else{
        length=0x10000+0x3050;source=malloc(length);assert(source);memset(source,255,length);
        table(source+0x8000,false);uint8_t *e=source+0x10000;memset(e,0,32);
        e[0]=0xe9;e[1]=1;e[12]=5;uint32_t payload=0x3000;memcpy(e+28,&payload,4);
        memset(e+32,0x29,payload);e[0x302f]=0xef;
    }
    uint8_t hash[32];install_source_t job=descriptor(0x10000,hash);
    install_stream_t image={0};assert(install_stream_feed(&image,source+0x10000,length-0x10000,INSTALL_APP_LIMIT)&&image.size);
    setup();hash[3]^=1;assert(installer_apply(&job,progress)!=0 && erases==0);hash[3]^=1;
    setup();short_file=true;assert(installer_apply(&job,progress)!=0&&erases==0);
    setup();uint32_t original;memcpy(&original,source+0x10000+28,4);uint32_t too_big=INSTALL_APP_LIMIT;
    memcpy(source+0x10000+28,&too_big,4);assert(installer_apply(&job,progress)!=0&&erases==0);
    memcpy(source+0x10000+28,&original,4);
    setup();uint8_t original_table[INSTALL_TABLE_SIZE];memcpy(original_table,flash+0x8000,sizeof original_table);
    fail_second=true;assert(installer_apply(&job,progress)!=0 && flash[INSTALL_JOURNAL]!=255);
    assert(wifi_install_repair_table()==0 && !memcmp(original_table,flash+0x8000,sizeof original_table));
    fail_second=false;fail_table=true;opens=last_progress=0;assert(installer_apply(&job,progress)!=0);
    fail_table=false;assert(wifi_install_repair_table()==0 && restarted && !memcmp(original_table,flash+0x8000,sizeof original_table));
    opens=last_progress=0;assert(installer_apply(&job,progress)==0 && opens==2 && last_progress==99);
    assert(!memcmp(flash+0x10000,source+0x10000,image.size) && flash[INSTALL_JOURNAL]==255);
    for(unsigned i=PASSPORT_ID_START;i<PASSPORT_ID_END;i++)assert(flash[i]==0x52);
    for(unsigned i=0x6bc000;i<0x6c0000;i++)assert(flash[i]==0x3a);
    for(unsigned i=0x6c0000;i<sizeof flash;i++)assert(flash[i]==0xa9);
    if(!path){
        memmove(source,source+0x10000,image.size);length=image.size;opens=last_progress=0;
        job=descriptor(0,hash);assert(installer_apply(&job,progress)==0);assert(!memcmp(flash+0x10000,source,image.size));
    }
    if(path)self_update_test(image.size);
    free(source);
}
static void community_layouts_test(void){
    /* Case 1: xiaozhi-ai-chatbot layout where petart crosses 0x356000..0x35a000 and data is tightly packed. */
    uint8_t t[INSTALL_TABLE_SIZE];
    memset(t,255,sizeof t);
    unsigned n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x2ce000,"factory");
    entry(t+32*n++,1,0x40,0x2de000,0xdd000,"petart");
    entry(t+32*n++,1,0x41,0x3bb000,0x192000,"companion");
    entry(t+32*n++,1,0x82,0x54d000,0x20000,"imgava");
    entry(t+32*n++,1,0x82,0x56d000,0xe6000,"assets");
    entry(t+32*n++,1,0x42,0x653000,0x17000,"theme_cache");
    entry(t+32*n++,1,2,0x66a000,0x4000,"cardid");
    entry(t+32*n++,1,0x82,0x66e000,0x26000,"imgframe");
    entry(t+32*n++,1,0x82,0x694000,0x8000,"imgstore");
    entry(t+32*n++,1,0x82,0x69c000,0x8000,"imguser");
    entry(t+32*n++,1,0x82,0x6a4000,0x14000,"audio");
    entry(t+32*n++,1,2,0x6bc000,0x4000,"netcfg");
    entry(t+32*n++,0,0x20,0x6c0000,0x140000,"recovery");
    uint8_t *md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    install_layout_t plan;
    assert(install_layout_build_for_app(t,0x10000,0x2cd1b0,0x56c908,&plan));
    assert(plan.app_size>=0x2cd1b0 && plan.app_size<=INSTALL_APP_LIMIT);
    bool saw_id=false,saw_petart=false;
    for(unsigned i=0;i<plan.count;i++){
        if(plan.parts[i].preserve && plan.parts[i].target==PASSPORT_ID_START)saw_id=true;
        if(!strcmp(plan.parts[i].label,"petart")){saw_petart=true;assert(install_writable(plan.parts[i].target,plan.parts[i].size));}
    }
    assert(saw_id && saw_petart);

    /* Case 2: Standard 8MB Xiaozhi layout (ota_0@0x20000, ota_1@0x310000, assets@0x600000+0x200000). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x4000,"nvs");
    entry(t+32*n++,1,0,0xd000,0x2000,"otadata");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0x10,0x20000,0x2f0000,"ota_0");
    entry(t+32*n++,0,0x11,0x310000,0x2f0000,"ota_1");
    entry(t+32*n++,1,0x82,0x600000,0x200000,"assets");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app(t,0x20000,0x200000,0x7437d4,&plan));
    bool saw_app=false,saw_assets=false; saw_id=false;
    for(unsigned i=0;i<plan.count;i++){
        if(plan.parts[i].type==0 && plan.parts[i].target==0x10000 && plan.parts[i].source==0x20000)saw_app=true;
        if(!strcmp(plan.parts[i].label,"assets")){saw_assets=true;assert(install_writable(plan.parts[i].target,plan.parts[i].size));}
        if(plan.parts[i].preserve && plan.parts[i].target==PASSPORT_ID_START)saw_id=true;
    }
    assert(saw_app && saw_assets && saw_id);

    /* Case 3: 商务西语100句 (5.10 MiB single factory app crossing 0x356000 -> uses id_vault). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x7f0000,"factory");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app(t,0x10000,0x4fbfe0,0x50bfe0,&plan));
    assert(plan.vault_identity && plan.app_size>=0x4fbfe0 && plan.app_size<=INSTALL_APP_LIMIT);

    /* Case 4: 余烬酒馆 (3.64 MiB factory at 0x390000 -> relocated to 0x10000 with id_vault). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,1,2,0x356000,0x4000,"cardid");
    entry(t+32*n++,1,2,0x360000,0x20000,"nvs");
    entry(t+32*n++,1,2,0x380000,0x4000,"savemirror");
    entry(t+32*n++,0,0,0x390000,0x470000,"factory");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app(t,0x390000,0x38df00,0x71df00,&plan));
    assert(plan.vault_identity && plan.app_size>=0x38df00);

    /* Case 5: 小智天气时钟 (4.01 MiB ota_0@0x20000 + OOB empty 16MB assets@0x800000). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x4000,"nvs");
    entry(t+32*n++,1,0,0xd000,0x2000,"otadata");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0x10,0x20000,0x3f0000,"ota_0");
    entry(t+32*n++,0,0x11,0x410000,0x3f0000,"ota_1");
    entry(t+32*n++,1,0x82,0x800000,0x800000,"assets");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app(t,0x20000,0x3ea8a0,0x40a8a0,&plan));
    assert(plan.vault_identity && plan.app_size>=0x3ea8a0);

    /* Case 6: RF Link (custom type=0x40 empty qsl_cards trimmed cleanly). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x380000,"factory");
    entry(t+32*n++,0x40,0x00,0x390000,0x280000,"qsl_cards");
    entry(t+32*n++,1,0x83,0x610000,0x140000,"qso_archive");
    entry(t+32*n++,1,2,0x7d0000,0x30000,"qso_receipts");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app(t,0x10000,0x2a8aa0,0x2b8aa0,&plan));

    /* Case 7: 狼人杀9人 (7.17 MiB > 6.64 MiB) is cleanly rejected without touching recovery. */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x7f0000,"factory");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(!install_layout_build_for_app(t,0x10000,0x7010b0,0x7110b0,&plan));

    /* Case 8: 像素水管工大冒险 (nvs@0x9000+0x16000 crosses 0x10000, factory@0x20000 1.98 MiB). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x16000,"nvs");
    entry(t+32*n++,1,1,0x1f000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x20000,0x7e0000,"factory");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app_ex(t,0x20000,0x1faca0,0x21aca0,(1u<<2),true,&plan));
    assert(!plan.vault_identity && plan.app_size>=0x1faca0);
    bool saw_nvs=false,saw_phy=false; saw_id=false;
    for(unsigned i=0;i<plan.count;i++){
        if(!strcmp(plan.parts[i].label,"nvs")){saw_nvs=true;assert(plan.parts[i].target>=0x10000+plan.app_size);}
        if(!strcmp(plan.parts[i].label,"phy_init"))saw_phy=true;
        if(plan.parts[i].preserve && plan.parts[i].target==PASSPORT_ID_START)saw_id=true;
    }
    assert(saw_nvs && saw_phy && saw_id);

    /* Case 9: 特斯拉 (otadata@0xf000+0x2000 crosses 0x10000, factory@0x20000 2.42 MiB, cardid@0x356000). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,0,0xf000,0x2000,"otadata");
    entry(t+32*n++,1,1,0x11000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x20000,0x300000,"factory");
    entry(t+32*n++,1,0x99,0x356000,0x4000,"cardid");
    entry(t+32*n++,1,3,0x35a000,0x10000,"coredump");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app_ex(t,0x20000,0x26d000,0x28d000,(1u<<3),true,&plan));
    assert(!plan.vault_identity);

    /* Case 10: 小智英文版 (ESP-IDF 5.x readonly flags=2 + 6 empty partitions sharing 828 KiB proportionally). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x300000,"factory");
    entry(t+32*n++,1,0x82,0x310000,0x20000,"imgstore");
    entry(t+32*n++,1,0x82,0x330000,0x26000,"imgframe");
    entry(t+32*n++,1,2,0x356000,0x4000,"cardid");
    entry(t+32*n++,1,0x82,0x35a000,0x20000,"imguser");
    entry(t+32*n++,1,0x82,0x37a000,0x80000,"audio");
    entry(t+32*n++,1,0x82,0x3fa000,0x20000,"imgava");
    entry(t+32*n++,1,0x82,0x41a000,0xe6000,"assets");
    entry(t+32*n,1,0x40,0x500000,0xe9000,"petart"); t[32*n+28]=2; n++;
    entry(t+32*n++,1,0x42,0x5e9000,0x17000,"theme_cache");
    entry(t+32*n,1,0x41,0x600000,0x200000,"companion"); t[32*n+28]=2; n++;
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    uint32_t xiaozhi_non_ff=(1u<<2)|(1u<<8)|(1u<<10)|(1u<<12);
    assert(install_layout_build_for_app_ex(t,0x10000,0x2cb800,0x800000,xiaozhi_non_ff,true,&plan));
    bool saw_assets_xz=false,saw_petart_ro=false;
    for(unsigned i=0;i<plan.count;i++){
        if(!strcmp(plan.parts[i].label,"assets")){saw_assets_xz=true;assert(plan.parts[i].size>=0x8000 && !plan.parts[i].copy);}
        if(!strcmp(plan.parts[i].label,"petart")){saw_petart_ro=true;assert(plan.parts[i].flags==2);}
    }
    assert(saw_assets_xz && saw_petart_ro);

    /* Case 11: EVA音乐播放器 (8 MiB full flash dump with empty 5.94 MiB FAT 0x81 music partition). */
    memset(t,255,sizeof t); n=0;
    entry(t+32*n++,1,2,0x9000,0x6000,"nvs");
    entry(t+32*n++,1,1,0xf000,0x1000,"phy_init");
    entry(t+32*n++,0,0,0x10000,0x200000,"factory");
    entry(t+32*n++,1,0x81,0x210000,0x5f0000,"music");
    md=t+32*n;md[0]=md[1]=0xeb;mbedtls_md5(t,32*n,md+16);
    assert(install_layout_build_for_app_ex(t,0x10000,0x1e8400,0x800000,(1u<<2),true,&plan));
    bool saw_music=false;
    for(unsigned i=0;i<plan.count;i++){
        if(!strcmp(plan.parts[i].label,"music")){saw_music=true;assert(plan.parts[i].size>=0x300000 && !plan.parts[i].copy);}
    }
    assert(saw_music);
}
static void id_vault_roundtrip_test(void){
    setup();
    /* Seed a realistic intact NVS legacy_cardid at 0x356000. */
    uint8_t cardid[0x4000]; memset(cardid,0xff,sizeof cardid);
    cardid[0]=0xfe; cardid[1]=0xff; cardid[2]=0xff; cardid[3]=0xff; cardid[8]=0xfe;
    memcpy(cardid+64,"folotoy-key",11);
    memcpy(cardid+128,"DeviceKey",9);
    memcpy(cardid+160,"98c377f5dfa0",12);
    memcpy(flash+PASSPORT_ID_START,cardid,sizeof cardid);

    /* Build a synthetic 3.6 MiB single-app merged firmware (crosses 0x356000). */
    uint32_t big_payload=0x380000;
    length=0x10000+big_payload+0x40;
    source=malloc(length); assert(source); memset(source,0xff,length);
    table(source+0x8000,false);
    uint8_t *e=source+0x10000; memset(e,0,32);
    e[0]=0xe9; e[1]=1; e[12]=5; memcpy(e+28,&big_payload,4);
    memset(e+32,0x2a,big_payload);
    /* 0x380000 bytes of 0x2a XORs to 0 (even count) so checksum byte stays 0xef. */
    e[32+big_payload+15]=0xef;

    uint8_t hash[32];
    install_source_t job=descriptor(0x10000,hash);
    allow_vault_write=true;
    assert(installer_apply(&job,progress)==ESP_OK);
    /* Vault must hold exact byte-for-byte copy of original cardid, while 0x356000 holds the big app. */
    assert(!memcmp(flash+INSTALL_ID_VAULT_START,cardid,sizeof cardid));
    assert(flash[PASSPORT_ID_START]==0x2a);
    for(unsigned i=0x6bc000;i<0x6c0000;i++)assert(flash[i]==0x3a);
    for(unsigned i=0x6c0000;i<sizeof flash;i++)assert(flash[i]==0xa9);
    free(source);

    /* Now install a small <=3.27 MiB firmware: installer must automatically restore 0x356000 from vault! */
    uint32_t small_payload=0x3000;
    length=0x10000+small_payload+0x40;
    source=malloc(length); assert(source); memset(source,0xff,length);
    table(source+0x8000,true);
    e=source+0x10000; memset(e,0,32);
    e[0]=0xe9; e[1]=1; e[12]=5; memcpy(e+28,&small_payload,4);
    memset(e+32,0x29,small_payload);
    e[32+small_payload+15]=0xef;
    opens=last_progress=0;
    job=descriptor(0x10000,hash);
    assert(installer_apply(&job,progress)==ESP_OK);
    assert(!memcmp(flash+PASSPORT_ID_START,cardid,sizeof cardid));
    assert(!memcmp(flash+INSTALL_ID_VAULT_START,cardid,sizeof cardid));
    allow_vault_write=false;
    free(source);
}
int main(int argc,char **argv){run(argc>1?argv[1]:NULL);community_layouts_test();id_vault_roundtrip_test();puts("Recovery: verified HTTP stream, flash writes, interruption, table repair, retry, community layouts, id_vault and identity.");}
