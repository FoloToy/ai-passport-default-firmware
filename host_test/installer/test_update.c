#include "update_contract.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *read_data(const char *path,size_t *size){
    FILE *f=fopen(path,"rb");assert(f);
    fseek(f,0,SEEK_END);*size=ftell(f);rewind(f);
    char *d=malloc(*size+1);assert(d && fread(d,1,*size,f)==*size);fclose(f);d[*size]=0;return d;
}
int main(int argc,char **argv){
    int order;
    assert(update_version_order("0.9.0-preview.10","0.9.0-preview.2",&order)&&order==1);
    assert(update_version_order("0.9.0","0.9.0-preview.10",&order)&&order==1);
    assert(update_version_order("0.6.2-preview.2","0.9.0-preview.1",&order)&&order==-1);
    assert(update_version_order("0.9.0+build.3","0.9.0",&order)&&order==0);
    assert(update_version_order("1.0.0-rc.2","1.0.0",&order)&&order==-1);
    const char *bad[]={"","0.1","1.0.0-","1.0.0-preview..2","01.0.0","1.0.0-01","1.0.0+","1.0.x"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)assert(!update_version_order(bad[i],"1.0.0",&order));
    char json[]="{\"ok\":true,\"play\":{\"projectId\":2270,\"slug\":\"community-52fee465\",\"status\":\"published\",\"firmware\":{\"available\":true,\"format\":\"esp-merged-0x0\",\"size\":100000,\"url\":\"" UPDATE_DOWNLOAD_PATH "\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}}}";
    update_release_t release;
    assert(update_parse_release(json,&release)&&release.size==100000&&release.sha[31]==0xef);
    const char *fields[]={"2270","published","esp-merged-0x0","/api/download","012345"};
    for(unsigned i=0;i<sizeof fields/sizeof *fields;i++){
        char *key=strstr(json,fields[i]),c=*key;*key='Z';assert(!update_parse_release(json,&release));*key=c;
    }
    if(argc==4){
        size_t meta_len,bin_len;
        char *meta=read_data(argv[1],&meta_len),*bin=read_data(argv[2],&bin_len);
        assert(update_parse_release(meta,&release)&&release.size==bin_len && bin_len>=UPDATE_APP_OFFSET+112);
        assert(update_read_descriptor((uint8_t*)bin+UPDATE_APP_OFFSET+32,release.version));
        assert(update_version_order(release.version,argv[3],&order));
        printf("Community project %u: %s, running %s, version order %d\n",UPDATE_PROJECT_ID,release.version,argv[3],order);
        bin[UPDATE_APP_OFFSET+80]='?';assert(!update_read_descriptor((uint8_t*)bin+UPDATE_APP_OFFSET+32,release.version));
        free(meta);free(bin);
    }
    return 0;
}
