#include "update_contract.h"
#include "cJSON.h"
#include <stddef.h>
#include <string.h>

typedef struct { const char *start; size_t len; } piece_t;
typedef struct { piece_t number[3],pre[16]; unsigned count; } version_t;
static bool digit(char ch){return ch>='0' && ch<='9';}
static bool letter(char ch){return (ch>='a'&&ch<='z') || (ch>='A'&&ch<='Z');}
static bool all_numeric(piece_t p){
    for(size_t i=0;i<p.len;i++)if(!digit(p.start[i]))return false;
    return true;
}
static bool parse_version(const char *text,version_t *out){
    if(!text || strnlen(text,32)>=32)return false;
    const char *s=text;
    for(unsigned i=0;i<3;i++){
        const char *first=s;
        while(digit(*s))s++;
        if(s==first || (s-first>1 && *first=='0'))return false;
        out->number[i]=(piece_t){first,(size_t)(s-first)};
        if(i<2 && *s++!='.')return false;
    }
    if(*s=='-'){
        do{
            const char *first=++s;
            while(digit(*s)||letter(*s)||*s=='-')s++;
            piece_t p={first,(size_t)(s-first)};
            if(!p.len || out->count>=16 || (p.len>1 && *first=='0' && all_numeric(p)))return false;
            out->pre[out->count++]=p;
        }while(*s=='.');
    }
    if(*s=='+'){
        do{
            const char *first=++s;
            while(digit(*s)||letter(*s)||*s=='-')s++;
            if(s==first)return false;
        }while(*s=='.');
    }
    return !*s;
}
static int compare(piece_t a,piece_t b){
    bool na=all_numeric(a),nb=all_numeric(b);
    if(na!=nb)return na?-1:1;
    if(na && a.len!=b.len)return a.len>b.len?1:-1;
    int c=memcmp(a.start,b.start,a.len<b.len?a.len:b.len);
    return c?c:(a.len>b.len)-(a.len<b.len);
}
bool update_version_order(const char *candidate,const char *installed,int *order){
    version_t a={0},b={0};
    if(!order || !parse_version(candidate,&a) || !parse_version(installed,&b))return false;
    int n=0;
    for(unsigned i=0;i<3&&!n;i++)n=compare(a.number[i],b.number[i]);
    if(!n && (!a.count || !b.count))n=(b.count!=0)-(a.count!=0);
    for(unsigned i=0;!n && i<a.count && i<b.count;i++)n=compare(a.pre[i],b.pre[i]);
    if(!n)n=(a.count>b.count)-(a.count<b.count);
    *order=(n>0)-(n<0);return true;
}
static int hex(char c){
    if(digit(c))return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static bool field_is(cJSON *obj,const char *key,const char *expected){
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,key));
    return s && !strcmp(s,expected);
}
bool update_parse_release(const char *json,update_release_t *release){
    cJSON *root=cJSON_Parse(json),*p=cJSON_GetObjectItemCaseSensitive(root,"play");
    cJSON *f=cJSON_GetObjectItemCaseSensitive(p,"firmware");
    double size=cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(f,"size"));
    const char *sha=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(f,"sha256"));
    bool ok=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"ok")) &&
        cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(p,"projectId"))==UPDATE_PROJECT_ID &&
        field_is(p,"status","published") && field_is(p,"slug","community-52fee465") &&
        cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(f,"available")) &&
        field_is(f,"format","esp-merged-0x0") && field_is(f,"url",UPDATE_DOWNLOAD_PATH) &&
        size>=UPDATE_APP_OFFSET+112 && size<=0x800000 && size==(uint32_t)size && sha && strlen(sha)==64;
    update_release_t parsed={0};
    if(ok){
        parsed.size=(uint32_t)size;
        for(unsigned i=0;i<32;i++){
            int a=hex(sha[2*i]),b=hex(sha[2*i+1]);
            if(a<0 || b<0){ok=false;break;}
            parsed.sha[i]=a*16+b;
        }
    }
    cJSON_Delete(root);
    if(ok)*release=parsed;
    return ok;
}
bool update_read_descriptor(const uint8_t d[80],char version[32]){
    if(memcmp(d,"\x32\x54\xcd\xab",4) || !memchr(d+16,0,32) ||
       !memchr(d+48,0,32) || strcmp((const char *)d+48,"AI-PASSPORT-Offline"))return false;
    version_t parsed={0};
    if(!parse_version((const char *)d+16,&parsed))return false;
    memcpy(version,d+16,32);return true;
}
