#include "app_install.h"
#include "app_publish.h"
#include "device.h"
#include "manifest.h"
#include <assert.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern unsigned requests;
// Device-backed test store survives host Device recreation, never touches the card.
static struct {char key[15];AppGrant grant;} saved[16];
static unsigned writes;
static bool grants(GrantOp op,const char *key,AppGrant *record)
{
    int free_slot=-1;
    for (int i=0;i<16;i++) {
        if (!saved[i].key[0]) free_slot=i;
        if (strcmp(saved[i].key,key)) continue;
        if (op==GRANT_READ) *record=saved[i].grant;
        else if (op==GRANT_DELETE) saved[i].key[0]=0;
        else {saved[i].grant=*record;writes++;}
        return true;
    }
    if (op!=GRANT_WRITE || free_slot<0) return false;
    strcpy(saved[free_slot].key,key);
    saved[free_slot].grant=*record;
    writes++;
    return true;
}
static bool present(void *ctx,const uint8_t *pixels,UiDirty region,bool full)
{
    return pixels && region.w && region.h;
}
static bool mounted(void *context) {return context!=NULL;}
static void tick(Device *d)
{
    device_tick(d,d->now+50,1735689600);
    assert(device_draw(d)!=DISPLAY_ERROR);
}
static int tap(Device *d,int x,int y)
{
    return device_event(d,(SharedEvent){EV_TAP,x,y});
}
static void launch(Device *d,int i)
{
    assert(!d->script && !d->prompt);
    assert(!device_action(d,(SharedAction){.type=ACT_APP,.index=i}));
}
static int find(Device *d,const char *id)
{
    for (int i=0;i<d->model.app_count;i++)
        if (strstr(d->model.apps[i].path,id)) return i;
    assert(0);
    return -1;
}
static void modify(const char *manifest)
{
    char path[RD_PATH];
    strcpy(path,manifest);
    strcpy(strrchr(path,'/')+1,"main.js");
    FILE *f=fopen(path,"ab");
    assert(f && fputs("\n// new build\n",f)>0 && !fclose(f));
}

static void snapshot(Device *d,const char *name)
{
    const char *dir=getenv("SDK_FRAMES");
    if (!dir) return;
    char out[512];
    assert(snprintf(out,sizeof out,"%s/%s.pgm",dir,name)<(int)sizeof out);
    assert(raster_pgm(d->raster,out));
}

static void check_buttons(Device *d)
{
    // Ignore the outline and check the actual caption pixels in both polarities.
    const uint8_t *buf=raster_pixels(d->raster);
    for (int i=0;i<2;i++) {
        int lo=1216,hi=0,x0=40+314*i;
        for (int y=1094;y<1158;y++) for (int x=x0+56;x<x0+234;x++) {
            int n=y*684+x, shade=(buf[n/2]>>((n&1) ? 0 : 4))&15;
            if (i ? shade>7 : shade<8) {
                if (y<lo) lo=y;
                if (y>hi) hi=y;
            }
        }
        assert(hi>lo && abs((hi+lo+1)-2*1126)<=3);
    }
}

static void consent(Device *d)
{
    int pages=0;
    while (d->prompt) {
        assert(++pages<=6);
        tick(d);
        check_buttons(d);
        assert(!tap(d,520,1110));
    }
    assert(d->script);
    tick(d);
}

static void cover(Device *d,int i,bool accept)
{
    launch(d,i);
    consent(d);
    unsigned before=requests;
    snapshot(d,"covers");
    assert(!tap(d,240,388));
    tick(d);
    snapshot(d,"sources");
    assert(!tap(d,180,446));
    tick(d);
    assert(requests==before);
    assert(!tap(d,303,1120));
    tick(d);
    snapshot(d,"picker");
    assert(!tap(d,293,215));
    for (int step=0;step<10;step++) tick(d);
    assert(d->script && requests==before+5);
    snapshot(d,"grid");
    assert(!tap(d,113,407));
    // An unpainted dialog must not accept a queued tap.
    assert(!tap(d,558,1120));
    tick(d);
    snapshot(d,"confirm");
    check_buttons(d);
    assert(!d->library->book[0].custom_cover);
    assert(!tap(d,accept ? 483 : 115,1120));
    tick(d);
    assert(d->library->book[0].custom_cover==accept);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}) && !d->script);
}

static bool until_cut(void *context)
{
    int *remaining=context;
    return --*remaining>0;
}

static void interrupt_install(const char *root,const uint8_t *data,long n)
{
    // Sweep card loss at every mount check through a complete first install.
    int completed=0;
    for (int cut=1;cut<512;cut++) {
        char sd[RD_PATH];
        snprintf(sd,sizeof(sd),"%s/cut-%03d",root,cut);
        assert(!mkdir(sd,0700));
        Sources sources;
        assert(sources_init(&sources,sd,NULL));
        Catalog *c=catalog_scan(&sources);
        assert(c);
        AppStats stats;
        int remaining=cut;
        int result=app_install(c,sd,data,n,until_cut,&remaining,&stats);
        catalog_free(c);
        c=catalog_scan(&sources);
        assert(c);
        assert(!app_install(c,sd,data,n,mounted,c,&stats));
        assert(c->apps==10 && !stats.failed);
        catalog_free(c);
        if (!result && remaining>0) { completed=cut; break; }
    }
    assert(completed);
    printf("Seed interruption recovery at %d boundaries OK\n",completed-1);
}

int main(int argc,char **argv)
{
    assert(argc==3);
    Device *d=device_create(present,NULL);
    assert(d && sources_init(&d->sources,argv[1],NULL));
    d->grant_store=grants;
    Catalog *c=catalog_scan(&d->sources);
    assert(c && c->count==1 && c->apps==1 && c->skipped_apps>=3);
    FILE *f=fopen("main/apps.bin","rb");
    assert(f && !fseek(f,0,SEEK_END));
    long n=ftell(f);
    rewind(f);
    uint8_t *data=malloc(n);
    assert(data && fread(data,n,1,f)==1 && !fclose(f));
    AppStats stats;
    assert(!app_install(c,argv[1],data,n,mounted,d,&stats));
    assert(stats.installed==10 && c->apps==11);
    assert(!app_install(c,argv[1],data,n,mounted,d,&stats) && stats.existing==10);
    device_attach(d,c);
    app_publish_owner(d,mounted,d);
    tick(d);
    d->model.battery=72;
    int third=find(d,"org.example.reader");
    int bundled=find(d,"org.pico.covers");
    const char *path=c->app[third].path;
    Manifest m;
    assert(!manifest_prepare(path,&m));
    assert(manifest_allows_url(&m,"https://zh.wikipedia.org/w/api.php"));
    const char *denied[]={"http://zh.wikipedia.org","https://zh.wikipedia.org.attacker.test/",
        "https://zh.wikipedia.org@other.test/","https://zh.wikipedia.org:8443/",
        "https://zh.wikipedia.org\\other","https://zh.wikipedia.org/\n"};
    for (size_t j=0;j<sizeof(denied)/sizeof(*denied);j++) assert(!manifest_allows_url(&m,denied[j]));
    assert(!manifest_grant(&m,m.permissions));
    modify(path);
    Script *s=NULL;
    assert(script_open(&s,path)==RD_CANCEL && !s);
    assert(!manifest_prepare(path,&m) && !manifest_grant(&m,m.permissions));
    assert(!script_open(&s,path) && s);
    script_close(s);
    assert(script_open(&s,path)==RD_CANCEL && !s);
    launch(d,third);
    assert(!tap(d,519,1100) && d->prompt && !d->script);
    tick(d);
    assert(!writes);
    snapshot(d,"next");
    assert(!tap(d,122,1100) && !d->prompt && !d->script && !requests);
    for (int i=0;i<d->model.app_count;i++) {
        if (i==bundled || i==third) continue;
        launch(d,i);
        if (d->prompt) {
            tick(d);
            if (i==find(d,"org.pico.weread")) snapshot(d,"permission");
            consent(d);
        }
        tick(d);
        assert(d->script);
        const char *path=d->model.apps[i].path;
        if (strstr(path,".reading/") || strstr(path,".library/") ||
            strstr(path,".standby/") || strstr(path,".dictionary/")) {
            tick(d);
            snapshot(d,strstr(path,".reading/") ? "reading" : strstr(path,".standby/") ?
                     "standby" : strstr(path,".dictionary/") ? "dictionary" : "library");
            assert(!device_event(d,(SharedEvent){.type=EV_HOME}) && !d->script);
            continue;
        }
        if (strstr(path,".tiles/")) {
            for (int k=0;k<26;k++) {
                assert(!device_event(d,(SharedEvent){.type=EV_SWIPE_LEFT+k%4}));
                tick(d);
            }
        }
        if (strstr(path,".go/")) {
            for (int k=0;k<6;++k) {
                assert(!tap(d,342+(k/2)*55,526+(k%2)*55));
                tick(d);
                if (k==0) snapshot(d,"go-selected");
                assert(!tap(d,542,1122));
                tick(d);
            }
        }
        if (strstr(path,".hello/")) {
            assert(!tap(d,260,321));
            tick(d);
            snapshot(d,"gray");
            assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
            tick(d);
            assert(!tap(d,260,416));
            tick(d);
            assert(!tap(d,260,308));
            tick(d);
            snapshot(d,"touch");
            assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
            tick(d);
        }
        snapshot(d,strstr(path,"hello") ? "hello" : strstr(path,"fonts") ? "fonts" :
                    strstr(path,"tiles") ? "tiles" : strstr(path,"weread") ? "login" : "go");
        device_event(d,(SharedEvent){.type=EV_HOME});
        assert(!d->script);
    }
    cover(d,bundled,false);
    modify(path);
    cover(d,third,true);
    extern unsigned auth_polls,shelves,downloads;
    int wr=find(d,"org.pico.weread");
    unsigned confirmed=writes;
    launch(d,wr);
    assert(!d->prompt && d->script && confirmed==writes);
    tick(d);
    tick(d);
    assert(!tap(d,140,1120));
    tick(d);
    tick(d);
    snapshot(d,"qr");
    usleep(3100000);
    for (int j=0;j<5;j++) tick(d);
    assert(auth_polls==1 && shelves==1 && d->script);
    device_event(d,(SharedEvent){.type=EV_HOME});
    launch(d,wr);
    assert(!d->prompt && d->script && confirmed==writes);
    tick(d);
    for (int j=0;j<3;j++) tick(d);
    assert(auth_polls==1 && shelves==2 && d->script);
    snapshot(d,"shelf");
    assert(!tap(d,138,1120));
    tick(d);
    snapshot(d,"account");
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    tick(d);
    assert(!tap(d,555,210));
    tick(d);
    snapshot(d,"shelf-loading");
    for (int j=1;j<9;j++) tick(d);
    assert(d->script);
    snapshot(d,"shelf-grid");
    assert(!tap(d,414,210));
    tick(d);
    assert(!tap(d,150,292));
    tick(d);
    snapshot(d,"chapters");
    assert(!tap(d,490,1120));
    for (int j=0;j<16;j++) tick(d);
    assert(downloads==7 && d->script);
    snapshot(d,"downloaded");
    device_event(d,(SharedEvent){.type=EV_HOME});
    puts("account session survived exit, authenticated shelf and chapter TXT download executed");
    // A review can be dismissed without revoking. Revocation must force a new prompt.
    SharedAction review={.type=ACT_APP,.index=wr,.value=1};
    assert(!device_action(d,review) && d->prompt && !d->script);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!device_action(d,review) && d->prompt);
    tick(d);
    assert(!tap(d,100,1120) && !d->prompt && !d->script);
    launch(d,wr);
    assert(d->prompt && !d->script);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    modify(c->app[bundled].path);
    launch(d,bundled);
    assert(d->prompt && !d->script);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!app_install(c,argv[1],data,n,mounted,d,&stats) && stats.existing==10);
    interrupt_install(argv[2],data,n);
    free(data);
    // Required and optional choices must not be widened on a cached launch.
    assert(!manifest_prepare(path,&m));
    bool matched=false;
    for (int i=0;i<16;i++) if (saved[i].key[0] && !memcmp(saved[i].grant.digest,m.digest,32)) {
        assert(saved[i].grant.bits==m.required && m.permissions!=m.required);
        matched=true;
    }
    assert(matched);
    launch(d,third);
    assert(!d->prompt && d->script);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    FILE *changed=fopen(path,"ab");
    assert(changed && fputc(' ',changed)!=EOF && !fclose(changed));
    launch(d,third);
    assert(d->prompt && !d->script);
    device_removed(d);
    assert(!d->script && !d->prompt);
    app_publish_owner(NULL,NULL,NULL);
    device_destroy(d);
    puts("SDK launcher OK: seed, legacy isolation, persisted consent, review, revocation, changed code, 10 apps, 2 identities, 4 previews, cancel, publish, removal");
}
