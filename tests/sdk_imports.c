// Exercise the real import transaction independent of a provider's network.
#include "imports.h"
#include "device.h"
#include "app_publish.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static Manifest m={.permissions=SDK_NETWORK|SDK_ACCOUNT|SDK_BOOK_IMPORT,
    .origin_count=1,.origins={"https://example.org"}};
static unsigned char user[32]={17};
static ImportState *active;
static cJSON *call(const char *name,const char *json,const char *stream,const char *expected)
{
    cJSON *args=cJSON_Parse(json),*value=NULL;
    assert(args);
    const char *err=import_run(&active,&m,user,m.origins[0],name,args,stream,&value);
    cJSON_Delete(args);
    if ((expected && (!err || strcmp(err,expected))) || (!expected && err))
        fprintf(stderr,"%s expected %s got %s\n",name,expected ? expected : "ok",err ? err : "ok");
    assert(expected ? (err && !strcmp(err,expected) && !value) : (!err && value));
    return value;
}
static bool mounted(void *p) {return p!=NULL;}
static char tx[48];
static const char request[]="[{\"workId\":\"42\",\"revision\":\"v1\",\"title\":\"山水\",\"count\":2,\"format\":\"txt\"}]";
#define item cJSON_GetObjectItemCaseSensitive
static void begin_at(int n)
{
    cJSON *v=call("imports.begin",request,NULL,NULL);
    assert(item(v,"nextIndex")->valueint==n && strlen(item(v,"tx")->valuestring)==32);
    strcpy(tx,item(v,"tx")->valuestring);
    cJSON_Delete(v);
}
static void write_chapter(int i,const char *file,const char *err)
{
    char json[256];
    snprintf(json,sizeof(json),"[\"%s\",{\"index\":%d,\"uid\":\"c%d\",\"title\":\"章%d\"}]",tx,i,i,i);
    cJSON_Delete(call("imports.append",json,file,err));
}
static void reset(void) {import_close(active); active=NULL;}
int main(int argc,char **argv)
{
    assert(argc==2);
    Device *d=calloc(1,sizeof(*d));
    assert(d && sources_init(&d->sources,argv[1],NULL));
    d->library=catalog_scan(&d->sources);
    d->model.sd_ready=true;
    app_publish_owner(d,mounted,d);
    char a[RD_PATH],b[RD_PATH],bad[RD_PATH],args[256];
    assert(path_join(a,argv[1],"a") && path_join(b,argv[1],"b") && path_join(bad,argv[1],"bad"));
    begin_at(0);
    write_chapter(1,b,"STALE");
    write_chapter(0,bad,"INVALID");
    write_chapter(0,a,NULL);
    write_chapter(0,a,NULL);
    write_chapter(0,b,"STALE");
    snprintf(args,sizeof(args),"[\"%s\"]",tx);
    call("imports.commit",args,NULL,"STALE");
    user[0]++;
    write_chapter(1,b,"STALE");
    cJSON *v=call("imports.list","[{}]",NULL,NULL);
    assert(cJSON_GetArraySize(item(v,"items"))==0);
    cJSON_Delete(v);
    user[0]--;
    reset();
    begin_at(1);
    call("imports.commit",args,NULL,"STALE");
    write_chapter(1,b,NULL);
    reset();
    begin_at(2);
    snprintf(args,sizeof(args),"[\"%s\"]",tx);
    v=call("imports.commit",args,NULL,NULL);
    char saved[32];
    strcpy(saved,item(v,"bookId")->valuestring);
    cJSON_Delete(v);
    cJSON_Delete(call("imports.commit",args,NULL,NULL));
    reset();
    v=call("imports.begin",request,NULL,NULL);
    assert(!strcmp(item(v,"bookId")->valuestring,saved));
    cJSON_Delete(v);
    reset();
    v=call("imports.begin","[{\"workId\":\"bad\",\"title\":\"bad\",\"format\":\"epub\",\"revision\":\"2\",\"count\":1}]",NULL,NULL);
    strcpy(tx,item(v,"tx")->valuestring);
    cJSON_Delete(v);
    write_chapter(0,bad,"INVALID");
    const char *invalid[]={"response","missing","partial"};
    for (size_t i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        assert(path_join(bad,argv[1],invalid[i]));
        write_chapter(0,bad,"INVALID");
        snprintf(args,sizeof(args),"[\"%s\"]",tx);
        call("imports.commit",args,NULL,"STALE");
        v=call("imports.list","[{}]",NULL,NULL);
        assert(cJSON_GetArraySize(item(v,"items"))==0);
        cJSON_Delete(v);
    }
    assert(path_join(bad,argv[1],"complete"));
    write_chapter(0,bad,NULL);
    v=call("imports.list","[{}]",NULL,NULL);
    assert(cJSON_GetArraySize(item(v,"items"))==1);
    snprintf(args,sizeof(args),"[\"%s\"]",item(cJSON_GetArrayItem(item(v,"items"),0),"checkpoint")->valuestring);
    cJSON_Delete(v);
    cJSON_Delete(call("imports.discard",args,NULL,NULL));
    call("imports.discard",args,NULL,"STALE");
    reset();
    // Direct UTF-8 text chapter import with optional author front-matter.
    v=call("imports.begin","[{\"workId\":\"txt-direct\",\"revision\":\"v1\",\"title\":\"红楼梦\",\"author\":\"曹雪芹\",\"count\":2,\"format\":\"txt\"}]",NULL,NULL);
    assert(item(v,"nextIndex")->valueint==0);
    strcpy(tx,item(v,"tx")->valuestring);
    cJSON_Delete(v);
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"c1\",\"title\":\"第1章 楔子\",\"text\":\"\"}]",tx);
    call("imports.append",args,NULL,"INVALID");
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"c1\",\"title\":\"第1章 楔子\",\"text\":\"bad\\u0007bell\"}]",tx);
    call("imports.append",args,NULL,"INVALID");
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"c1\",\"title\":\"第1章 楔子\",\"text\":\"　　第一段正文\"}]",tx);
    cJSON_Delete(call("imports.append",args,NULL,NULL));
    // Idempotent repeat of chapter 0 succeeds; conflicting text fails STALE.
    cJSON_Delete(call("imports.append",args,NULL,NULL));
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"c1\",\"title\":\"第1章 楔子\",\"text\":\"　　篡改正文\"}]",tx);
    call("imports.append",args,NULL,"STALE");
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":1,\"uid\":\"c2\",\"title\":\"第2章 续篇\",\"text\":\"　　第二段正文\"}]",tx);
    cJSON_Delete(call("imports.append",args,NULL,NULL));
    snprintf(args,sizeof(args),"[\"%s\"]",tx);
    cJSON_Delete(call("imports.commit",args,NULL,NULL));
    reset();
    catalog_free(d->library);
    free(d);
    puts("Import recovery OK: UTF-8 boundary, duplicate, stale, account, resume, commit replay, reject HTML/JSON/incomplete EPUB, retry, discard");
}
