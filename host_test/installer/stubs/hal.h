#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
typedef CC_SHA256_CTX mbedtls_sha256_context;
#define SHA_BEGIN(c) CC_SHA256_Init(c)
#define SHA_FEED(c,p,n) CC_SHA256_Update(c,p,(CC_LONG)(n))
#define SHA_END(out,c) CC_SHA256_Final(out,c)
#define MD5_ONCE(p,n,out) CC_MD5(p,(CC_LONG)(n),out)
#else
#include <openssl/md5.h>
#include <openssl/sha.h>
typedef SHA256_CTX mbedtls_sha256_context;
#define SHA_BEGIN(c) SHA256_Init(c)
#define SHA_FEED(c,p,n) SHA256_Update(c,p,n)
#define SHA_END(out,c) SHA256_Final(out,c)
#define MD5_ONCE(p,n,out) MD5(p,n,out)
#endif
static inline void mbedtls_sha256_init(mbedtls_sha256_context *c){memset(c,0,sizeof *c);}
static inline void mbedtls_sha256_free(mbedtls_sha256_context *c){(void)c;}
static inline int mbedtls_sha256_starts(mbedtls_sha256_context*c,int bits){(void)bits;return SHA_BEGIN(c)==1?0:-1;}
static inline int mbedtls_sha256_update(mbedtls_sha256_context*c,const void*p,size_t n){return SHA_FEED(c,p,n)==1?0:-1;}
static inline int mbedtls_sha256_finish(mbedtls_sha256_context*c,uint8_t*p){return SHA_END(p,c)==1?0:-1;}
static inline int mbedtls_md5(const void*p,size_t n,uint8_t*out){return MD5_ONCE(p,n,out)?0:-1;}
typedef int esp_err_t;
enum {ESP_OK,ESP_FAIL,ESP_ERR_NO_MEM,ESP_ERR_INVALID_ARG,ESP_ERR_INVALID_STATE,ESP_ERR_INVALID_SIZE,ESP_ERR_INVALID_CRC,ESP_ERR_INVALID_RESPONSE,ESP_ERR_NOT_SUPPORTED,ESP_ERR_INVALID_VERSION};
typedef struct fake_stream *esp_http_client_handle_t;
typedef struct {const char *url;void *crt_bundle_attach;int timeout_ms,buffer_size;bool disable_auto_redirect;} esp_http_client_config_t;
#define esp_crt_bundle_attach NULL
typedef struct {uint32_t offset,size;} esp_partition_pos_t;
typedef struct {uint32_t image_len;} esp_image_metadata_t;
#define ESP_IMAGE_VERIFY 1
#define ESP_LOGE(tag,...) ((void)tag)
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t*);
int esp_http_client_open(esp_http_client_handle_t,int);
int esp_http_client_fetch_headers(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
int esp_http_client_read(esp_http_client_handle_t,char*,int);
int esp_http_client_cleanup(esp_http_client_handle_t);
int esp_flash_read(void*,void*,uint32_t,size_t);
int esp_flash_erase_region(void*,uint32_t,uint32_t);
int esp_flash_write(void*,const void*,uint32_t,uint32_t);
int esp_image_verify(int,const esp_partition_pos_t*,esp_image_metadata_t*);
void esp_restart(void);
