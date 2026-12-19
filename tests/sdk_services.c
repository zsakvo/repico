// Linked in place of the ESP transport. All decoding, storage and commits use
// production implementations against a throwaway volume.
#include "services.h"
#include "app_https.h"
#include "app_field.h"
#include "app_publish.h"
#include "device.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static size_t bytes;
static bool online,active,pending,cookies,dav;
static int status_code=200;
static const char *fixture;
static const char *body;

bool app_https_online(void) {return online;}
int app_https_request(const Manifest *m,const char *url,const char *output,const AppRequest *req)
{
    assert(!active && manifest_allows_url(m,url));
    if (!online) return WEB_NETWORK;
    active=true;
    dav=req->propfind;
    if (req->login && cookies) {
        app_login_header(req->login,"account=17; Path=/; Secure");
        app_login_header(req->login,"session_cookie=test-secret; HttpOnly; Secure");
    }
    if (req->account) assert(app_same_origin(url,req->account->origin));
    if (req->body) {
        assert(!strcmp(req->account->cookies.secret,"test-secret"));
        assert(!strcmp(req->referer,"https://test.example/"));
        assert(!strcmp(req->body,"{\"page\":1}"));
    }
    if (output) {
        FILE *in=fopen(fixture,"rb"),*out=fopen(output,"wbx");
        assert(in && out);
        char block[4096];
        size_t n;
        while ((n=fread(block,1,sizeof(block),in))) assert(fwrite(block,1,n,out)==n);
        bytes=ftell(out);
        assert(!fclose(in) && !fclose(out));
    } else bytes=strlen(body);
    return 0;
}
int app_https_poll(const uint8_t **data,size_t *length,int *status)
{
    assert(active);
    if (pending) return 0;
    *data=(const uint8_t *)body;
    *length=bytes;
    *status=status_code;
    return status_code>=200 && status_code<300 ? 1 : WEB_STATUS;
}
size_t app_https_progress(size_t *total)
{
    *total=bytes;
    return bytes/2;
}
void app_https_release(void) {active=false;}

static bool mounted(void *p) {return p!=NULL;}
static Service *session;
static int serial;
static UiCanvas canvas;
static void submit(const char *method,const char *args)
{
    const char *error=service_submit(session,method,args,++serial,true);
    if (error) fprintf(stderr,"%s %s: %s\n",method,args,error);
    assert(!error);
}

#define field cJSON_GetObjectItemCaseSensitive
static cJSON *result(const char *error)
{
    char *event=service_poll(session);
    assert(event && !strstr(event,"test-secret") && !service_poll(session));
    cJSON *r=cJSON_Parse(event);
    if (!r || cJSON_IsTrue(field(r,"ok"))!=!error) fprintf(stderr,"unexpected %s\n",event);
    free(event);
    assert(r && field(r,"taskId")->valueint==serial && cJSON_IsTrue(field(r,"ok"))==!error);
    if (error) assert(!strcmp(error,field(field(r,"error"),"code")->valuestring));
    cJSON *value=cJSON_DetachItemFromObjectCaseSensitive(r,"value");
    cJSON_Delete(r);
    return value;
}

static void tap(int x,int y)
{
    assert(service_modal(session) && !service_poll(session));
    SharedEvent event={EV_TAP,x,y};
    assert(!service_event(session,event));
    assert(service_draw(session,&canvas));
    assert(!service_event(session,event));
    service_shown(session);
    assert(service_event(session,event));
    assert(!service_event(session,event));
}

static void stream(char *handle,bool font)
{
    submit("net.request",font ?
        "[{\"url\":\"https://test.example/Reader.ttf\",\"response\":\"stream\"}]" :
        "[{\"url\":\"https://test.example/cover.png\",\"response\":\"stream\"}]");
    if (font) {
        pending=true;
        char *json=service_poll(session);
        assert(json && !service_poll(session));
        cJSON *event=cJSON_Parse(json);
        assert(!strcmp(field(event,"type")->valuestring,"progress"));
        assert(field(event,"taskId")->valueint==serial);
        assert(field(event,"completed")->valuedouble==bytes/2);
        assert(field(event,"total")->valuedouble==bytes);
        cJSON_Delete(event);
        free(json);
        pending=false;
    }
    cJSON *v=result(NULL);
    assert(cJSON_IsString(v) && strlen(v->valuestring)==32);
    strcpy(handle,v->valuestring);
    cJSON_Delete(v);
}

static void open_account(const char *origin,char handle[33],bool expected)
{
    char query[192];
    snprintf(query,sizeof(query),"[{\"origin\":\"%s\"}]",origin);
    submit("accounts.open",query);
    cJSON *v=result(NULL);
    assert(cJSON_IsTrue(field(v,"authenticated"))==expected);
    assert(strlen(field(v,"account")->valuestring)==32);
    strcpy(handle,field(v,"account")->valuestring);
    cJSON_Delete(v);
}

static void login(const char *handle,bool expected)
{
    char args[512];
    snprintf(args,sizeof(args),"[{\"url\":\"https://test.example/login\",\"response\":\"auth\","
        "\"account\":\"%s\",\"auth\":{\"idCookie\":\"account\",\"secretCookie\":\"session_cookie\","
        "\"idField\":\"userId\",\"secretField\":\"accessToken\"}}]",handle);
    submit("net.request",args);
    cJSON *value=result(NULL);
    assert(!field(value,"accessToken") && !field(value,"data"));
    assert(cJSON_IsTrue(field(value,"authenticated"))==expected);
    assert(cJSON_IsTrue(field(value,"persisted"))==expected);
    cJSON_Delete(value);
}

static void field_windows(void)
{
    static const char key[]="\"pageIndex\"", pair[]="\"pageIndex\" : \"A02\"";
    static uint8_t page[1024*1024],window[FIELD_WINDOW+1];
    memset(page,' ',sizeof(page));
    // Slide both the key and its value through the last retained byte.
    for (size_t split=0;split<sizeof(pair);split++) {
        size_t pos=54*FIELD_WINDOW-split,used=0;
        memcpy(page+pos,pair,sizeof(pair)-1);
        for (size_t i=0;i<sizeof(page);) {
            size_t n=(i+split)%8192+1;
            if (n>sizeof(page)-i) n=sizeof(page)-i;
            assert(field_feed(window,&used,key,page+i,n));
            assert(used<=FIELD_WINDOW && window[used]==0);
            i+=n;
        }
        assert(strstr((char *)window,pair));
        memset(page+pos,' ',sizeof(pair)-1);
    }
    size_t used=0;
    static const uint8_t error[]="{\"errCode\":-2012}";
    assert(field_feed(window,&used,key,error,sizeof(error)-1));
    assert(!strcmp((char *)window,(char *)error));
    assert(!field_feed(window,&used,key,error,sizeof(error)));
}

static void accounts(void)
{
    field_windows();
    Manifest m={.origin_count=2,.origins={"https://test.example","https://unrelated.example"},
        .permissions=SDK_NETWORK|SDK_ACCOUNT|SDK_BOOK_IMPORT,.id="org.example.sample"};
    char handle[33],old[33],args[512];
    online=true;
    session=service_open(&m);
    assert(!strcmp(service_submit(session,"accounts.open",
        "[{\"origin\":\"https://test.example/path\"}]",1,true),"DENIED"));
    open_account(m.origins[0],handle,false);
    assert(!strcmp(service_submit(session,"imports.list","[{}]",1,true),"AUTH_REQUIRED"));
    snprintf(args,sizeof(args),"[{\"url\":\"https://unrelated.example/private\","
             "\"account\":\"%s\",\"response\":\"json\"}]",handle);
    assert(!strcmp(service_submit(session,"net.request",args,1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"net.request",
        "[{\"url\":\"https://test.example/\",\"headers\":{},\"response\":\"json\"}]",1,true),
        "UNSUPPORTED"));
    body="{\"succeed\":false,\"data\":{\"userId\":17,\"accessToken\":\"test-secret\"}}";
    login(handle,false);
    body="{\"data\":{\"userId\":17,\"accessToken\":\"test-secret\"}}";
    submit("net.request","[{\"url\":\"https://test.example/login\",\"response\":\"json\"}]");
    result("DENIED");
    login(handle,true);
    strcpy(old,handle);
    service_close(session,false);
    m.digest[0]=1;
    session=service_open(&m);
    open_account(m.origins[0],handle,false);
    service_close(session,false);
    m.digest[0]=0;
    session=service_open(&m);
    open_account(m.origins[1],handle,false);
    open_account(m.origins[0],handle,true);
    assert(strcmp(old,handle));
    snprintf(args,sizeof(args),"[\"%s\"]",old);
    assert(!strcmp(service_submit(session,"accounts.clear",args,1,true),"STALE"));
    snprintf(args,sizeof(args),"[{\"url\":\"https://test.example/private\",\"account\":\"%s\","
        "\"method\":\"POST\",\"body\":{\"page\":1},\"response\":\"json\"}]",handle);
    body="{\"title\":\"public\"}";
    submit("net.request",args);
    cJSON_Delete(result(NULL));
    body="{\"title\":\"test-\\u0073ecret\"}";
    submit("net.request",args);
    result("DENIED");
    snprintf(args,sizeof(args),"[{\"url\":\"https://test.example/page\",\"account\":\"%s\","
        "\"response\":\"field\",\"field\":\"pageIndex\"}]",handle);
    body="";
    submit("net.request",args);
    result("INVALID");
    body="<html>{\"pageIndex\":\"A02\",\"accessToken\":\"test-secret\"}</html>";
    submit("net.request",args);
    cJSON *v=result(NULL);
    assert(!strcmp(v->valuestring,"A02"));
    cJSON_Delete(v);
    // Authenticated text responses and direct text chapter appends reject credential leaks.
    snprintf(args,sizeof(args),"[{\"url\":\"https://test.example/shard\",\"account\":\"%s\",\"response\":\"text\"}]",handle);
    body="shard-body-utf8";
    submit("net.request",args);
    v=result(NULL);
    assert(!strcmp(v->valuestring,"shard-body-utf8"));
    cJSON_Delete(v);
    snprintf(args,sizeof(args),"[{\"account\":\"%s\",\"origin\":\"https://test.example\","
        "\"workId\":\"w1\",\"revision\":\"r1\",\"title\":\"测试\",\"count\":1,\"format\":\"txt\"}]",handle);
    submit("imports.begin",args);
    v=result(NULL);
    char tx[33];
    strcpy(tx,field(v,"tx")->valuestring);
    cJSON_Delete(v);
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"1\",\"title\":\"第1章\",\"text\":\"leak test-secret\"}]",tx);
    assert(!strcmp(service_submit(session,"imports.append",args,1,true),"DENIED"));
    snprintf(args,sizeof(args),"[\"%s\",{\"index\":0,\"uid\":\"1\",\"title\":\"第1章\",\"text\":\"正文\"}]",tx);
    submit("imports.append",args);
    cJSON_Delete(result(NULL));
    snprintf(args,sizeof(args),"[\"%s\"]",tx);
    submit("imports.commit",args);
    cJSON_Delete(result(NULL));
    snprintf(args,sizeof(args),"[\"%s\"]",handle);
    submit("accounts.clear",args);
    cJSON_Delete(result(NULL));
    service_close(session,false);
    session=service_open(&m);
    open_account(m.origins[0],handle,false);
    cookies=true;
    body="{}";
    login(handle,true);
    cookies=false;
    snprintf(args,sizeof(args),"[{\"url\":\"https://test.example/private\",\"account\":\"%s\","
        "\"response\":\"json\"}]",handle);
    status_code=401;
    submit("net.request",args);
    result("AUTH_REQUIRED");
    status_code=200;
    assert(!strcmp(service_submit(session,"net.request",args,1,true),"STALE"));
    open_account(m.origins[0],handle,false);
    service_close(session,false);
}

static void extra_services(Device *d,const char *root)
{
    char args[512],external[33],builtin[33];
    assert(path_join(d->prefs_path,d->sources.cache,"preferences"));
    submit("device.info","[]");
    cJSON *v=result(NULL);
    assert(field(v,"bookCount")->valueint==11 && field(v,"fontCount")->valueint==2);
    cJSON_Delete(v);
    submit("device.refresh","[]");
    cJSON_Delete(result(NULL));
    assert(d->force);
    submit("fonts.list","[]");
    v=result(NULL);
    assert(cJSON_GetArraySize(field(v,"items"))==2);
    const cJSON *file=cJSON_GetArrayItem(field(v,"items"),1);
    strcpy(external,field(file,"fontId")->valuestring);
    strcpy(builtin,field(cJSON_GetArrayItem(field(v,"items"),0),"fontId")->valuestring);
    assert(cJSON_IsTrue(field(file,"removable")) && !field(file,"path"));
    cJSON_Delete(v);
    snprintf(args,sizeof(args),"[\"%s\"]",external);
    submit("fonts.preview",args);
    tap(482,1110);
    cJSON_Delete(result(NULL));
    assert(d->model.preview_font_index==1 && !d->model.active_font_index);
    snprintf(args,sizeof(args),"[\"%s\",\"reading\"]",external);
    submit("fonts.apply",args);
    tap(48,1110);
    result("DENIED");
    assert(!d->model.active_font_index);
    submit("fonts.apply",args);
    tap(482,1110);
    cJSON_Delete(result(NULL));
    assert(d->model.active_font_index==1);
    snprintf(args,sizeof(args),"[\"%s\"]",external);
    assert(!strcmp(service_submit(session,"fonts.remove",args,1,true),"DENIED"));
    snprintf(args,sizeof(args),"[\"%s\",\"reading\"]",builtin);
    submit("fonts.apply",args);
    tap(482,1110);
    cJSON_Delete(result(NULL));
    assert(!d->model.active_font_index);
    snprintf(args,sizeof(args),"[\"%s\"]",external);
    submit("fonts.remove",args);
    tap(482,1110);
    cJSON_Delete(result(NULL));
    assert(d->model.font_count==1);
    assert(!strcmp(service_submit(session,"fonts.remove",args,1,true),"STALE"));

    status_code=207;
    body="<d:multistatus xmlns:d=\"DAV:\"/>";
    submit("net.request","[{\"url\":\"https://test.example/library/\","
           "\"method\":\"PROPFIND\",\"response\":\"text\"}]");
    v=result(NULL);
    assert(!strcmp(v->valuestring,body) && dav);
    cJSON_Delete(v);
    status_code=200;
    assert(!strcmp(service_submit(session,"net.request","[{\"url\":\"https://test.example/library/\","
        "\"method\":\"PROPFIND\",\"body\":{},\"response\":\"text\"}]",1,true),"INVALID"));

    char src[RD_PATH],stream_id[33];
    assert(path_join(src,root,"books/标题.00.txt"));
    fixture=src;
    stream(stream_id,false);
    snprintf(args,sizeof(args),"[\"%s\",{\"name\":\"../bad.txt\"}]",stream_id);
    assert(!strcmp(service_submit(session,"imports.file",args,1,true),"INVALID"));
    snprintf(args,sizeof(args),"[\"%s\",{\"name\":\"sample.epub\"}]",stream_id);
    submit("imports.file",args);
    tap(482,1110);
    result("INVALID");
    snprintf(args,sizeof(args),"[\"%s\",{\"name\":\"sample.txt\"}]",stream_id);
    submit("imports.file",args);
    tap(56,1110);
    result("DENIED");
    submit("imports.file",args);
    tap(482,1110);
    v=result(NULL);
    assert(cJSON_IsString(field(v,"bookId")));
    cJSON_Delete(v);
    assert(!strcmp(service_submit(session,"imports.file",args,1,true),"STALE"));
    stream(stream_id,false);
    snprintf(args,sizeof(args),"[\"%s\",{\"name\":\"sample.txt\"}]",stream_id);
    submit("imports.file",args);
    tap(482,1110);
    result("STALE");
    fixture=NULL;
}

int main(int argc,char **argv)
{
    assert(argc==3);
    char args[512],book[33],image[4][33],handle[33];
    Manifest m={.origin_count=1,.origins={"https://test.example"}};
    Device *d=calloc(1,sizeof(*d));
    assert(d && sources_init(&d->sources,argv[1],NULL));
    d->library=catalog_scan(&d->sources);
    assert(d->library && d->library->count==11);
    d->raster=raster_create();
    canvas=raster_canvas(d->raster);
    d->model.sd_ready=true;
    d->script=(Script *)d;
    app_publish_owner(d,mounted,d);

    session=service_open(&m);
    assert(!strcmp(service_submit(session,"net.connect","[]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"library.list","[{}]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"assets.installFont","[null]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"assets.applyCover","[null,null]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"accounts.open","[{}]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"fonts.remove","[null]",1,true),"DENIED"));
    assert(!strcmp(service_submit(session,"imports.file","[null,null]",1,true),"DENIED"));
    assert(!service_poll(session));
    service_close(session,false);
    m.permissions=SDK_NETWORK|SDK_COVER_WRITE|SDK_LIBRARY_READ|SDK_FONT_INSTALL|SDK_FONT_MANAGE|SDK_BOOK_IMPORT;
    session=service_open(&m);
    submit("net.connect","[]");
    assert(service_take_wifi(session) && !service_take_wifi(session));
    online=true;
    cJSON_Delete(result(NULL));
    assert(!strcmp(service_submit(session,"net.request",
        "[{\"url\":\"https://test.example.evil/path\",\"response\":\"json\"}]",1,true),"DENIED"));
    const char *query="[{\"url\":\"https://test.example/path\",\"response\":\"json\"}]";
    body="{\"ok\":true}";
    submit("net.request",query);
    assert(service_cancel(session,serial) && !service_cancel(session,serial));
    result("CANCELLED");
    submit("net.request",query);
    cJSON *v=result(NULL);
    assert(cJSON_IsTrue(field(v,"ok")));
    cJSON_Delete(v);
    body="true false";
    submit("net.request",query);
    result("INVALID");

    submit("library.list","[{\"limit\":10}]");
    v=result(NULL);
    assert(cJSON_GetArraySize(field(v,"items"))==10);
    snprintf(args,sizeof(args),"[{\"cursor\":\"%s\"}]",field(v,"nextCursor")->valuestring);
    cJSON_Delete(v);
    submit("library.list",args);
    v=result(NULL);
    assert(cJSON_GetArraySize(field(v,"items"))==1 && cJSON_IsNull(field(v,"nextCursor")));
    cJSON_Delete(v);
    assert(!strcmp(service_submit(session,"library.list",args,1,true),"STALE"));
    submit("library.pick","[]");
    assert(!strcmp(service_submit(session,"net.request",query,1,true),"BUSY"));
    assert(service_draw(session,&canvas));
    tap(534,1120);
    tap(47,200);
    v=result(NULL);
    assert(!field(v,"path") && field(v,"title") && field(v,"bookId"));
    strcpy(book,field(v,"book")->valuestring);
    cJSON_Delete(v);

    fixture=argv[2];
    for (int i=0;i<4;++i) {
        stream(handle,false);
        snprintf(args,sizeof(args),"[\"%s\",{\"width\":256,\"height\":256}]",handle);
        submit("assets.preview",args);
        v=result(NULL);
        strcpy(image[i],v->valuestring);
        cJSON_Delete(v);
    }
    for (int i=0;i<4;++i) assert(service_image(session,image[i],&canvas,i*100,40,96,120));
    snprintf(args,sizeof(args),"[\"%s\",\"%s\"]",book,image[0]);
    submit("assets.applyCover",args);
    assert(service_draw(session,&canvas));
    tap(48,1100);
    result("DENIED");
    assert(!d->library->book[9].custom_cover);
    submit("assets.applyCover",args);
    tap(482,1110);
    assert(!service_cancel(session,serial));
    cJSON_Delete(result(NULL));
    assert(d->library->book[9].custom_cover && !access(d->library->book[9].cover,R_OK));
    assert(!strcmp(service_submit(session,"assets.applyCover",args,1,true),"STALE"));

    submit("library.list","[{\"missingCover\":true,\"limit\":2}]");
    v=result(NULL);
    const cJSON *first=cJSON_GetArrayItem(field(v,"items"),0);
    assert(cJSON_IsString(field(first,"book")) && cJSON_IsFalse(field(first,"hasCover")));
    snprintf(args,sizeof(args),"[\"%s\",\"%s\"]",field(first,"book")->valuestring,image[1]);
    cJSON_Delete(v);
    submit("assets.applyCover",args);
    tap(482,1110);
    cJSON_Delete(result(NULL));
    assert(d->library->book[0].custom_cover);
    submit("library.list","[{\"missingCover\":true,\"limit\":1}]");
    cJSON_Delete(result(NULL));
    assert(!strcmp(service_submit(session,"assets.applyCover",args,1,true),"STALE"));

    fixture="main/pico_core.ttf";
    stream(handle,true);
    snprintf(args,sizeof(args),"[\"%s\"]",handle);
    submit("assets.installFont",args);
    tap(482,1110);
    v=result(NULL);
    assert(!strcmp(field(v,"fontId")->valuestring,"Reader.ttf"));
    cJSON_Delete(v);
    extra_services(d,argv[1]);
    submit("net.request",query);
    assert(active);
    service_close(session,false);
    assert(!active);
    session=service_open(&m);
    assert(!service_poll(session));
    assert(!strcmp(service_submit(session,"assets.installFont",args,1,true),"STALE"));
    assert(!service_image(session,image[1],&canvas,1,1,42,42));
    submit("library.pick","[]");
    ++d->media_generation;
    result("MEDIA_GONE");
    service_close(session,true);
    accounts();
    catalog_free(d->library);
    raster_destroy(d->raster);
    free(d);
    puts("SDK service tests passed");
}
