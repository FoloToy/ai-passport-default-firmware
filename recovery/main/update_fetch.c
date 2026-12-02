#include "update_contract.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include <stdlib.h>
#include <string.h>

/* Both fixed first-party URLs return the body directly. Refuse redirects and
 * streaming a different-sized binary between the probe and the installation. */
static esp_err_t open_get(const char *url,esp_http_client_handle_t *client,int64_t *length){
    esp_http_client_config_t config={.url=url,.crt_bundle_attach=esp_crt_bundle_attach,
        .timeout_ms=12000,.disable_auto_redirect=true,.buffer_size=2048};
    *client=esp_http_client_init(&config);
    if(!*client)return ESP_ERR_NO_MEM;
    esp_err_t err=esp_http_client_open(*client,0);
    if(err!=ESP_OK)return err;
    *length=esp_http_client_fetch_headers(*client);
    return esp_http_client_get_status_code(*client)==200?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}
esp_err_t update_check(update_release_t *release){
    esp_http_client_handle_t client=NULL;
    int64_t len;
    esp_err_t err=open_get(UPDATE_PLAY_URL,&client,&len);
    enum { LIMIT=24576 };
    char *data=NULL;
    if(err==ESP_OK){
        if(len>LIMIT)err=ESP_ERR_INVALID_SIZE;
        else if(!(data=malloc(len>0?len+1:LIMIT+1)))err=ESP_ERR_NO_MEM;
    }
    if(err==ESP_OK){
        int capacity=len>0?(int)len:LIMIT, n=esp_http_client_read_response(client,data,capacity);
        if(n<=0 || !esp_http_client_is_complete_data_received(client))err=ESP_ERR_INVALID_RESPONSE;
        else{data[n]=0;if(!update_parse_release(data,release))err=ESP_ERR_INVALID_RESPONSE;}
    }
    free(data);
    if(client)esp_http_client_cleanup(client);
    if(err!=ESP_OK)return err;
    client=NULL;
    err=open_get(UPDATE_DOWNLOAD_URL,&client,&len);
    if(err==ESP_OK && len!=release->size)err=ESP_ERR_INVALID_SIZE;
    uint8_t buffer[1024],descriptor[80];
    uint32_t skip=UPDATE_APP_OFFSET+32;
    while(err==ESP_OK && skip){
        int n=esp_http_client_read(client,(char*)buffer,skip>sizeof buffer?sizeof buffer:skip);
        if(n<=0)err=ESP_ERR_INVALID_RESPONSE;
        else skip-=n;
    }
    if(err==ESP_OK && (esp_http_client_read_response(client,(char*)descriptor,sizeof descriptor)!=sizeof descriptor ||
                      !update_read_descriptor(descriptor,release->version)))err=ESP_ERR_NOT_SUPPORTED;
    if(client)esp_http_client_cleanup(client);
    return err;
}
