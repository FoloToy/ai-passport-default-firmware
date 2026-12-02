#include "update_portal.h"
#include "wifi_install.h"
#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "nvs.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char portal_html[] asm("_binary_update_wifi_html_start");
static httpd_handle_t server;
static esp_netif_t *ap;
static bool local_request(httpd_req_t *req){
    struct sockaddr_storage addr={0};socklen_t len=sizeof addr;
    esp_netif_ip_info_t info;
    if(!ap || esp_netif_get_ip_info(ap,&info)!=ESP_OK ||
       getsockname(httpd_req_to_sockfd(req),(struct sockaddr *)&addr,&len)!=0)return false;
    if(addr.ss_family==AF_INET)return ((struct sockaddr_in *)&addr)->sin_addr.s_addr==info.ip.addr;
#if CONFIG_LWIP_IPV6
    if(addr.ss_family==AF_INET6){
        const uint8_t *ip=((struct sockaddr_in6 *)&addr)->sin6_addr.s6_addr;
        const uint8_t mapped[12]={0,0,0,0,0,0,0,0,0,0,255,255};
        return !memcmp(ip,mapped,12) && !memcmp(ip+12,&info.ip.addr,4);
    }
#endif
    return false;
}
static esp_err_t reject(httpd_req_t *req){
    return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid request");
}
static esp_err_t form(httpd_req_t *r){
    if(!local_request(r))return reject(r);
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    return httpd_resp_sendstr(r,portal_html);
}
static esp_err_t networks(httpd_req_t *r){
    if(!local_request(r))return reject(r);
    uint16_t count=16;
    wifi_ap_record_t *list=calloc(count,sizeof(*list));
    cJSON *array=cJSON_CreateArray();
    if(list && array && esp_wifi_scan_start(NULL,true)==ESP_OK &&
       esp_wifi_scan_get_ap_records(&count,list)==ESP_OK){
        for(unsigned i=0;i<count;i++)if(list[i].ssid[0]){
            list[i].ssid[32]=0;cJSON_AddItemToArray(array,cJSON_CreateString((char*)list[i].ssid));
        }
    }
    free(list);
    char *json=array?cJSON_PrintUnformatted(array):NULL;cJSON_Delete(array);
    httpd_resp_set_type(r,"application/json");
    esp_err_t err=httpd_resp_sendstr(r,json?json:"[]");cJSON_free(json);return err;
}
static esp_err_t connect_request(httpd_req_t *r){
    char type[32],body[640];
    if(!local_request(r) || r->content_len==0 || r->content_len>=sizeof body ||
       httpd_req_get_hdr_value_str(r,"Content-Type",type,sizeof type)!=ESP_OK || strcmp(type,"application/json"))
        return reject(r);
    size_t n=0;
    while(n<r->content_len){int got=httpd_req_recv(r,body+n,r->content_len-n);if(got<=0)return ESP_FAIL;n+=got;}
    body[n]=0;
    cJSON *root=cJSON_Parse(body);
    const char *ssid=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"ssid"));
    const char *pass=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"password"));
    bool valid=ssid && *ssid && strlen(ssid)<=32 && pass && (!*pass || (strlen(pass)>=8 && strlen(pass)<=64));
    esp_err_t err=valid?wifi_install_connect(ssid,pass):ESP_ERR_INVALID_ARG;
    cJSON_Delete(root);
    if(err!=ESP_OK)return reject(r);
    return httpd_resp_sendstr(r,"OK");
}
void update_portal_close(void){
    if(server){httpd_stop(server);server=NULL;}
    if(ap)(void)esp_wifi_set_mode(WIFI_MODE_STA);
}
/* The phone remembers the network by SSID. Keep this device's randomly
 * generated setup password in netcfg so a later visit reconnects normally. */
static void hotspot_password(char password[9]){
    if(password[0])return;
    uint32_t pin;
    nvs_handle_t handle;
    bool opened=nvs_open_from_partition("netcfg","wifi_ap",NVS_READWRITE,&handle)==ESP_OK;
    if(!opened || nvs_get_u32(handle,"setup_pin",&pin)!=ESP_OK || pin>=100000000u){
        pin=esp_random()%100000000u;
        if(opened && nvs_set_u32(handle,"setup_pin",pin)==ESP_OK)(void)nvs_commit(handle);
    }
    if(opened)nvs_close(handle);
    snprintf(password,9,"%08lu",(unsigned long)pin);
}
esp_err_t update_portal_open(const char *suffix,char ssid[20],char password[9]){
    if(server)return ESP_OK;
    if(!ap)ap=esp_netif_create_default_wifi_ap();
    if(!ap)return ESP_ERR_NO_MEM;
    /* Advertise the configuration page to phones that recognize DHCP 114.
     * The static URI also remains available for manual entry. */
    static char portal_uri[]="http://192.168.4.1/";
    (void)esp_netif_dhcps_stop(ap);
    (void)esp_netif_dhcps_option(ap,ESP_NETIF_OP_SET,ESP_NETIF_CAPTIVEPORTAL_URI,portal_uri,strlen(portal_uri));
    (void)esp_netif_dhcps_start(ap);
    snprintf(ssid,20,"AI-PASSPORT-%.4s",suffix);
    hotspot_password(password);
    wifi_config_t cfg={0};
    strcpy((char*)cfg.ap.ssid,ssid);cfg.ap.ssid_len=strlen(ssid);
    strcpy((char*)cfg.ap.password,password);cfg.ap.authmode=WIFI_AUTH_WPA2_PSK;
    cfg.ap.channel=1;cfg.ap.max_connection=2;
    esp_err_t err=esp_wifi_set_mode(WIFI_MODE_APSTA);
    if(err==ESP_OK)err=esp_wifi_set_config(WIFI_IF_AP,&cfg);
    httpd_config_t hc=HTTPD_DEFAULT_CONFIG();
    hc.max_open_sockets=3;hc.lru_purge_enable=true;hc.recv_wait_timeout=4;
    if(err==ESP_OK)err=httpd_start(&server,&hc);
    const httpd_uri_t routes[]={
        {.uri="/",.method=HTTP_GET,.handler=form},
        {.uri="/networks",.method=HTTP_GET,.handler=networks},
        {.uri="/connect",.method=HTTP_POST,.handler=connect_request}
    };
    for(unsigned i=0;err==ESP_OK && i<sizeof routes/sizeof *routes;i++)err=httpd_register_uri_handler(server,&routes[i]);
    if(err!=ESP_OK)update_portal_close();
    return err;
}
