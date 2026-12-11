/* Recovery protocol 4 transaction. Original OTA and journal by SHLcy/FoloToy. */
#include "install_engine.h"
#include "install_layout.h"
#include "install_stream.h"
#include "update_contract.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_flash.h"
#include "esp_image_format.h"
#include "esp_system.h"
#include "esp_log.h"
#include "mbedtls/md5.h"
#include "mbedtls/sha256.h"
#include <stdlib.h>
#include <string.h>
#define APP_OFFSET 0x10000u
static const char *TAG="install_engine";
static bool table_md5(uint8_t *table, bool create)
{
    for (unsigned at=0; at<INSTALL_TABLE_SIZE; at+=32) {
        if (table[at]==0xeb && table[at+1]==0xeb) {
            uint8_t digest[16];
            mbedtls_md5(table,at,digest);
            if (create) memcpy(table+at+16,digest,16);
            return create || !memcmp(table+at+16,digest,16);
        }
        if (table[at]!=0xaa || table[at+1]!=0x50) return false;
    }
    return false;
}

static bool has_ascii(const uint8_t *buf, size_t len, const char *needle)
{
    size_t n = strlen(needle);
    if (n == 0 || len < n) return false;
    for (size_t i = 0; i + n <= len; i++) {
        if (!memcmp(buf + i, needle, n)) return true;
    }
    return false;
}

static bool is_valid_cardid_nvs_page0(const uint8_t page[4096])
{
    /* Active (0xFFFFFFFE) or Full (0xFFFFFFFC) ESP-IDF NVS page header + folotoy-key / DeviceKey. */
    if ((page[0] != 0xfe && page[0] != 0xfc) || page[1] != 0xff || page[2] != 0xff || page[3] != 0xff) return false;
    if (page[8] != 0xfe && page[8] != 0xff) return false;
    return has_ascii(page, 4096, "DeviceKey") || has_ascii(page, 4096, "folotoy-key");
}

static esp_err_t sha256_flash_region(uint32_t addr, uint32_t size, uint8_t *buf, uint8_t out[32])
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    esp_err_t err = mbedtls_sha256_starts(&ctx, 0) ? ESP_FAIL : ESP_OK;
    for (uint32_t off = 0; err == ESP_OK && off < size; off += 4096) {
        err = esp_flash_read(NULL, buf, addr + off, 4096);
        if (err == ESP_OK && mbedtls_sha256_update(&ctx, buf, 4096)) err = ESP_FAIL;
    }
    if (err == ESP_OK && mbedtls_sha256_finish(&ctx, out)) err = ESP_FAIL;
    mbedtls_sha256_free(&ctx);
    return err;
}

static esp_err_t copy_and_verify_cardid(uint32_t src, uint32_t dst, uint8_t *buf)
{
    uint8_t src_sha[32], dst_sha[32];
    esp_err_t err = sha256_flash_region(src, INSTALL_ID_VAULT_SIZE, buf, src_sha);
    if (err != ESP_OK) return err;
    err = sha256_flash_region(dst, INSTALL_ID_VAULT_SIZE, buf, dst_sha);
    if (err == ESP_OK && !memcmp(src_sha, dst_sha, 32)) return ESP_OK;
    err = esp_flash_erase_region(NULL, dst, INSTALL_ID_VAULT_SIZE);
    for (uint32_t off = 0; err == ESP_OK && off < INSTALL_ID_VAULT_SIZE; off += 4096) {
        err = esp_flash_read(NULL, buf, src + off, 4096);
        if (err == ESP_OK) err = esp_flash_write(NULL, buf, dst + off, 4096);
    }
    if (err == ESP_OK) err = sha256_flash_region(dst, INSTALL_ID_VAULT_SIZE, buf, dst_sha);
    if (err == ESP_OK && memcmp(src_sha, dst_sha, 32)) err = ESP_ERR_INVALID_CRC;
    return err;
}

/* Vault intact legacy_cardid (0x356000) into 0x6b4000..0x6b7fff before writing >3.27 MiB apps. */
static esp_err_t ensure_identity_vaulted(uint8_t *buf)
{
    esp_err_t err = esp_flash_read(NULL, buf, PASSPORT_ID_START, 4096);
    if (err != ESP_OK) return err;
    if (!is_valid_cardid_nvs_page0(buf)) return ESP_OK; /* Already running a vaulted large app or blank; preserve existing vault. */
#ifdef ESP_LOGI
    ESP_LOGI(TAG, "Vaulting legacy_cardid 0x%x -> 0x%x", (unsigned)PASSPORT_ID_START, (unsigned)INSTALL_ID_VAULT_START);
#endif
    return copy_and_verify_cardid(PASSPORT_ID_START, INSTALL_ID_VAULT_START, buf);
}

/* When returning to a <=3.27 MiB app (or official default firmware), restore legacy_cardid from vault if needed. */
static esp_err_t restore_identity_from_vault_if_needed(uint8_t *buf)
{
    esp_err_t err = esp_flash_read(NULL, buf, PASSPORT_ID_START, 4096);
    if (err != ESP_OK) return err;
    if (is_valid_cardid_nvs_page0(buf)) return ESP_OK;
    err = esp_flash_read(NULL, buf, INSTALL_ID_VAULT_START, 4096);
    if (err != ESP_OK) return err;
    if (!is_valid_cardid_nvs_page0(buf)) return ESP_OK;
#ifdef ESP_LOGI
    ESP_LOGI(TAG, "Restoring legacy_cardid from vault 0x%x -> 0x%x", (unsigned)INSTALL_ID_VAULT_START, (unsigned)PASSPORT_ID_START);
#endif
    return copy_and_verify_cardid(INSTALL_ID_VAULT_START, PASSPORT_ID_START, buf);
}

static bool range_writable(const install_layout_t *plan, uint32_t at, uint32_t size)
{
    return plan->vault_identity ? install_writable_vaulted(at, size) : install_writable(at, size);
}

/* Called before any partition lookup. Interrupted writes always boot Recovery. */
esp_err_t wifi_install_repair_table(void)
{
    uint32_t marker;
    esp_err_t err=esp_flash_read(NULL,&marker,INSTALL_JOURNAL,4);
    if (err!=ESP_OK || marker!=PASSPORT_JOURNAL_MAGIC) return err;
    uint8_t *saved=malloc(INSTALL_TABLE_SIZE), *current=malloc(INSTALL_TABLE_SIZE);
    if (!saved || !current) { free(saved); free(current); return ESP_ERR_NO_MEM; }
    err=esp_flash_read(NULL,saved,INSTALL_BACKUP,INSTALL_TABLE_SIZE);
    if (err==ESP_OK && !table_md5(saved,false)) err=ESP_ERR_INVALID_CRC;
    if (err==ESP_OK) err=esp_flash_read(NULL,current,0x8000,INSTALL_TABLE_SIZE);
    if (err==ESP_OK && memcmp(saved,current,INSTALL_TABLE_SIZE)) {
        err=esp_flash_erase_region(NULL,0x8000,0x1000);
        if (err==ESP_OK) err=esp_flash_write(NULL,saved,0x8000,INSTALL_TABLE_SIZE);
        if (err==ESP_OK) esp_restart(); /* discard any SDK partition cache */
    }
    free(saved); free(current);
    return err;
}

static esp_err_t begin_install(void)
{
    uint8_t *table=malloc(INSTALL_TABLE_SIZE);
    if (!table) return ESP_ERR_NO_MEM;
    esp_err_t err=esp_flash_read(NULL,table,0x8000,INSTALL_TABLE_SIZE);
    if (err==ESP_OK && !table_md5(table,false)) err=ESP_ERR_INVALID_CRC;
    /* Preserve the previous backup if a retry is interrupted during setup. */
    uint32_t marker=0;
    if (err==ESP_OK) err=esp_flash_read(NULL,&marker,INSTALL_JOURNAL,4);
    if (err==ESP_OK && marker!=PASSPORT_JOURNAL_MAGIC) {
        err=esp_flash_erase_region(NULL,INSTALL_BACKUP,0x1000);
        if (err==ESP_OK) err=esp_flash_write(NULL,table,INSTALL_BACKUP,INSTALL_TABLE_SIZE);
        if (err==ESP_OK) err=esp_flash_read(NULL,table,INSTALL_BACKUP,INSTALL_TABLE_SIZE);
        if (err==ESP_OK && !table_md5(table,false)) err=ESP_ERR_INVALID_CRC;
        if (err==ESP_OK && marker!=UINT32_MAX)err=esp_flash_erase_region(NULL,INSTALL_JOURNAL,0x1000);
        marker=PASSPORT_JOURNAL_MAGIC;
        if (err==ESP_OK) err=esp_flash_write(NULL,&marker,INSTALL_JOURNAL,4);
        if(err==ESP_OK)err=esp_flash_read(NULL,&marker,INSTALL_JOURNAL,4);
        if(err==ESP_OK && marker!=PASSPORT_JOURNAL_MAGIC)err=ESP_ERR_INVALID_CRC;
    }
    free(table);
    return err;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool all_ff(const uint8_t *buf, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        if (buf[i] != 0xffu) return false;
    }
    return true;
}

static void scan_non_ff_partitions(const uint8_t *table, uint32_t at, uint32_t end,
                                   const uint8_t *buf, uint32_t *non_ff_mask)
{
    for (unsigned idx = 0, off = 0; idx < INSTALL_MAX_PARTS && off < INSTALL_TABLE_SIZE; idx++, off += 32) {
        const uint8_t *e = table + off;
        if (e[0] == 0xeb && e[1] == 0xeb) break;
        if (e[0] != 0xaa || e[1] != 0x50) break;
        if ((*non_ff_mask & (1u << idx)) != 0) continue;
        uint32_t p_off = le32(e + 4), p_sz = le32(e + 8);
        if (!p_sz || p_off >= 0x1000000u || p_sz > 0x1000000u - p_off) continue;
        uint32_t left = at > p_off ? at : p_off;
        uint32_t right = end < p_off + p_sz ? end : p_off + p_sz;
        if (left < right && !all_ff(buf + (left - at), right - left)) {
            *non_ff_mask |= (1u << idx);
        }
    }
}

static esp_err_t open_package(const install_source_t *work,esp_http_client_handle_t *out) {
    esp_http_client_config_t config={.url=work->url,.crt_bundle_attach=esp_crt_bundle_attach,
        .timeout_ms=15000,.buffer_size=16384,.disable_auto_redirect=true};
    *out=esp_http_client_init(&config);
    if(!*out)return ESP_ERR_NO_MEM;
    esp_err_t err=esp_http_client_open(*out,0);
    if(err!=ESP_OK)return err;
    int64_t n=esp_http_client_fetch_headers(*out);
    return esp_http_client_get_status_code(*out)==200 && n==work->total_size?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}

/* The phone's hash and the actual ESP segment extent are checked before the
 * first erase. A 6 MiB factory declaration often contains a much smaller app. */
static esp_err_t transfer_pass(const install_source_t *work,install_layout_t *plan,uint8_t *table,
                               uint32_t *app_bytes,uint32_t *non_ff_mask,bool writing,uint8_t *buf,uint32_t buf_size,install_progress_t progress) {
    esp_http_client_handle_t client=NULL;
    esp_err_t err=open_package(work,&client);
    mbedtls_sha256_context sha,app_hash;
    uint8_t trailer[32]={0},descriptor[80]={0};
    mbedtls_sha256_init(&app_hash);mbedtls_sha256_init(&sha);
    if(err==ESP_OK && !writing && mbedtls_sha256_starts(&app_hash,0))err=ESP_FAIL;
    if(err==ESP_OK && mbedtls_sha256_starts(&sha,0))err=ESP_FAIL;
    uint32_t at=0,last_percent=UINT32_MAX;
    install_stream_t image={0};
    while(err==ESP_OK && at<work->total_size){
        uint32_t want=work->total_size-at;
        if(want>buf_size)want=buf_size;
        int got=esp_http_client_read(client,(char*)buf,want);
        if(got<=0 || (unsigned)got>want){err=ESP_ERR_INVALID_RESPONSE;break;}
        uint32_t end=at+(unsigned)got;
        if(mbedtls_sha256_update(&sha,buf,got)){err=ESP_FAIL;break;}
        if(!writing){
            if(work->expected_version){
                uint32_t start=work->app_offset+32;
                uint32_t left=at>start?at:start, right=end<start+sizeof descriptor?end:start+sizeof descriptor;
                if(right>left)memcpy(descriptor+(left-start),buf+(left-at),right-left);
            }
            if(work->app_offset && at<0x8000+INSTALL_TABLE_SIZE && end>0x8000){
                uint32_t left=at>0x8000?at:0x8000,right=end<0x8000+INSTALL_TABLE_SIZE?end:0x8000+INSTALL_TABLE_SIZE;
                memcpy(table+(left-0x8000),buf+(left-at),right-left);
            }
            if(work->app_offset && non_ff_mask && end>=0x8000+INSTALL_TABLE_SIZE){
                scan_non_ff_partitions(table,at,end,buf,non_ff_mask);
            }
            if(end>work->app_offset && !image.complete){
                uint32_t from=at>work->app_offset?at:work->app_offset;
                uint32_t pos=from-work->app_offset,last=end-work->app_offset;
                if(!install_stream_feed(&image,buf+(from-at),end-from,INSTALL_APP_LIMIT)){err=ESP_ERR_NOT_SUPPORTED;break;}
                uint32_t signed_end=image.size?image.size-(image.appended?32u:0u):UINT32_MAX;
                uint32_t right=last<signed_end?last:signed_end;
                if(right>pos && mbedtls_sha256_update(&app_hash,buf+(from-at),right-pos)){err=ESP_FAIL;break;}
                if(image.appended && image.size && last>signed_end){
                    uint32_t left=pos>signed_end?pos:signed_end;
                    right=last<image.size?last:image.size;
                    if(right>left)memcpy(trailer+(left-signed_end),buf+(from-at)+(left-pos),right-left);
                }
            }
        }else for(unsigned i=0;i<plan->count;i++){
            const install_part_t *part=&plan->parts[i];
            if(!part->copy || part->preserve)continue;
            uint32_t size=part->target==APP_OFFSET?*app_bytes:part->size;
            uint32_t left=at>part->source?at:part->source,right=end<part->source+size?end:part->source+size;
            if(left>=right)continue;
            uint32_t dest=part->target+(left-part->source);
            uint32_t chunk_len=right-left;
            if(!range_writable(plan,dest,chunk_len)){err=ESP_ERR_INVALID_SIZE;break;}
            if(!all_ff(buf+(left-at),chunk_len)){
                err=esp_flash_write(NULL,buf+(left-at),dest,chunk_len);
                if(err!=ESP_OK)break;
            }
        }
        at=end;
        uint32_t percent=(writing?40u:0u)+(uint64_t)at*(writing?59u:40u)/work->total_size;
        if(percent!=last_percent){if(progress)progress(percent);last_percent=percent;}
    }
    uint8_t digest[32];
    if(err==ESP_OK && (mbedtls_sha256_finish(&sha,digest) || memcmp(digest,work->sha256,32)))err=ESP_ERR_INVALID_CRC;
    if(err==ESP_OK && !writing){
        if(!image.complete || image.size>work->total_size-work->app_offset)err=ESP_ERR_INVALID_SIZE;
        else if(image.appended && (mbedtls_sha256_finish(&app_hash,digest) || memcmp(digest,trailer,32)))err=ESP_ERR_INVALID_CRC;
        else if(work->expected_version){
            char version[32];
            if(!update_read_descriptor(descriptor,version) || strcmp(version,work->expected_version))err=ESP_ERR_INVALID_VERSION;
            else *app_bytes=image.size;
        }else *app_bytes=image.size;
    }
    mbedtls_sha256_free(&sha);mbedtls_sha256_free(&app_hash);
    if(client)esp_http_client_cleanup(client);
    return err;
}

esp_err_t installer_apply(const install_source_t *work,install_progress_t progress) {
    bool merged=work->app_offset>=APP_OFFSET && (work->app_offset%0x10000u)==0;
    if(strncmp(work->url,"https://",8) || (!merged && work->app_offset) ||
       work->total_size<=work->app_offset || work->total_size>(merged?0x800000u:0x600000u))return ESP_ERR_INVALID_ARG;
    install_layout_t *plan=calloc(1,sizeof(*plan));
    uint32_t buf_size=16384;
    uint8_t *table=malloc(INSTALL_TABLE_SIZE),*buffer=malloc(buf_size);
    if(!buffer){buf_size=8192;buffer=malloc(buf_size);}
    if(!buffer){buf_size=4096;buffer=malloc(buf_size);}
    esp_err_t err=ESP_ERR_NO_MEM;
    if(!plan || !table || !buffer)goto done;
    uint32_t app_bytes=0,non_ff_mask=0;
    err=transfer_pass(work,plan,table,&app_bytes,&non_ff_mask,false,buffer,buf_size,progress);
    if(err!=ESP_OK)goto done;
    if(!merged){err=esp_flash_read(NULL,table,0x8000,INSTALL_TABLE_SIZE);if(err!=ESP_OK)goto done;}
    if(!table_md5(table,false) || !install_layout_build_for_app_ex(table,merged?work->app_offset:APP_OFFSET,app_bytes,merged?work->total_size:0,non_ff_mask,merged,plan) || app_bytes>plan->app_size){err=ESP_ERR_NOT_SUPPORTED;goto done;}
    if(work->expected_version){
        if(work->app_offset!=APP_OFFSET || strcmp(work->url,UPDATE_DOWNLOAD_URL)){err=ESP_ERR_INVALID_ARG;goto done;}
        err=esp_flash_read(NULL,buffer,0x8000,INSTALL_TABLE_SIZE);
        if(err!=ESP_OK)goto done;
        if(!table_md5(buffer,false) || !install_default_app_plan(plan,table,buffer,app_bytes)){
            err=ESP_ERR_NOT_SUPPORTED;goto done;
        }
    }else if(!merged){
        install_part_t app={0},ota={0};
        for(unsigned i=0;i<plan->count;i++){
            if(plan->parts[i].target==APP_OFFSET && plan->parts[i].type==0)app=plan->parts[i];
            if(plan->parts[i].type==1 && plan->parts[i].subtype==0)ota=plan->parts[i];
        }
        app.source=0;plan->parts[0]=app;plan->count=1;
        if(ota.size)plan->parts[plan->count++]=ota;
        memcpy(plan->table,table,INSTALL_TABLE_SIZE);
    }else if(!table_md5(plan->table,true)){err=ESP_ERR_INVALID_CRC;goto done;}
    err=begin_install();
    if(err==ESP_OK && plan->vault_identity)err=ensure_identity_vaulted(buffer);
    for(unsigned i=0;err==ESP_OK && i<plan->count;i++){
        const install_part_t *part=&plan->parts[i];
        if(part->preserve)continue;
        uint32_t bytes=part->size;
        if(part->target==APP_OFFSET)bytes=app_bytes;
        else if(part->copy){
            if(part->source>=work->total_size)continue;
            if(bytes>work->total_size-part->source)bytes=work->total_size-part->source;
        }
        bytes=(bytes+0xfff)&~0xfffu;
        err=range_writable(plan,part->target,bytes)?esp_flash_erase_region(NULL,part->target,bytes):ESP_ERR_INVALID_SIZE;
    }
    if(err==ESP_OK)err=transfer_pass(work,plan,table,&app_bytes,NULL,true,buffer,buf_size,progress);
    if(err==ESP_OK && !plan->vault_identity)err=restore_identity_from_vault_if_needed(buffer);
    if(err==ESP_OK){
        esp_partition_pos_t pos={.offset=APP_OFFSET,.size=plan->app_size};
        esp_image_metadata_t metadata={0};err=esp_image_verify(ESP_IMAGE_VERIFY,&pos,&metadata);
    }
    if(err==ESP_OK && !work->expected_version){
        err=esp_flash_erase_region(NULL,0x8000,0x1000);
        if(err==ESP_OK)err=esp_flash_write(NULL,plan->table,0x8000,INSTALL_TABLE_SIZE);
        if(err==ESP_OK)err=esp_flash_read(NULL,table,0x8000,INSTALL_TABLE_SIZE);
        if(err==ESP_OK && memcmp(table,plan->table,INSTALL_TABLE_SIZE))err=ESP_ERR_INVALID_CRC;
    }
    if(err==ESP_OK)err=esp_flash_erase_region(NULL,INSTALL_JOURNAL,0x1000);
done:
    if(err!=ESP_OK)ESP_LOGE(TAG,"HTTPS install failed: %s",esp_err_to_name(err));
    free(plan);free(table);free(buffer);
    return err;
}

