#include <stdlib.h>
// Only the HTTP transport is substituted. Production package, VM, native
// consent, image decoding and storage must complete the entire operation.
#include "app_https.h"
#include "app_field.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

unsigned requests;
static bool active;
static size_t length;
static const char *data;
static const char json[]="{\"query\":{\"pages\":["
    "{\"index\":1,\"title\":\"第一版\",\"thumbnail\":{\"source\":\"https://upload.wikimedia.org/wikipedia/a.png\"}},"
    "{\"index\":2,\"title\":\"第二版\",\"thumbnail\":{\"source\":\"https://upload.wikimedia.org/wikipedia/b.png\"}},"
    "{\"index\":3,\"title\":\"第三版\",\"thumbnail\":{\"source\":\"https://upload.wikimedia.org/wikipedia/c.png\"}},"
    "{\"index\":4,\"title\":\"第四版\",\"thumbnail\":{\"source\":\"https://upload.wikimedia.org/wikipedia/d.png\"}}]}}";

bool app_https_online(void) {return true;}
int app_https_start(const Manifest *m,const char *url,const char *out)
{
    assert(!active && manifest_allows_url(m,url));
    ++requests;
    active=true;
    if (!out) {
        assert(strstr(url,"w/api.php") && strstr(url,"gsrsearch="));
        data=json;
        length=strlen(json);
    } else {
        const char *jpeg=getenv("SDK_TEST_JPEG");
        const char *fixtures=getenv("SDK_TEST_COVERS");
        char path[512];
        if (fixtures) {
            const char *leaf=strrchr(url,'/');
            assert(leaf && leaf[1]>='a' && leaf[1]<='d');
            assert(snprintf(path,sizeof path,"%s/%d.png",fixtures,leaf[1]-'a')<(int)sizeof path);
        }
        FILE *in=fopen(fixtures ? path : jpeg ? jpeg : "build/sdk-test.png","rb"),*dest=fopen(out,"wbx");
        assert(in && dest);
        unsigned char buf[4096];
        length=0;
        size_t n;
        while ((n=fread(buf,1,sizeof(buf),in))) {
            assert(fwrite(buf,1,n,dest)==n);
            length+=n;
        }
        assert(length && feof(in) && !fclose(in) && !fclose(dest));
        data=NULL;
    }
    return 0;
}
int app_https_poll(const uint8_t **p,size_t *len,int *status)
{
    assert(active);
    *p=(const uint8_t *)data;
    *len=length;
    *status=200;
    return 1;
}
void app_https_release(void) {active=false;}
size_t app_https_progress(size_t *total) { *total=0; return 0; }

unsigned auth_polls, shelves, downloads;
static char shard_buf[65536];
static int empty_once;
static const char *load_shard(const char *path)
{
    FILE *in=fopen(path,"rb");
    assert(in);
    size_t n=fread(shard_buf,1,sizeof(shard_buf)-1,in);
    assert(n && feof(in) && !fclose(in));
    shard_buf[n]=0;
    return shard_buf;
}
int app_https_request(const Manifest *m,const char *url,const char *out,const AppRequest *req)
{
    if (!strstr(url,"https://weread.qq.com/")) {
        if (strstr(url,"https://cdn.weread.qq.com/")) {
            assert(!req->account && out);
            if (getenv("SDK_WR_MISSING_ART")) return WEB_NETWORK;
        }
        return app_https_start(m,url,out);
    }
    assert(!active && manifest_allows_url(m,url));
    active=true;
    if (strstr(url,"/getLoginUid")) data="{\"data\":{\"uid\":\"fixture-login\"}}";
    else if (strstr(url,"/getLoginInfo")) {
        ++auth_polls;
        assert(req->login);
        data="{\"data\":{\"webLoginVid\":56210999,\"accessToken\":\"fixture-secret-value\"}}";
    } else {
        assert(req->account && !strcmp(req->account->cookies.secret,"fixture-secret-value"));
        if (strstr(url,"/shelf/sync")) {
            ++shelves;
            data="{\"books\": [{\"title\": \"红楼梦\", \"author\": \"曹雪芹\", \"bookId\": \"1001\", \"cover\": \"https://cdn.weread.qq.com/a.png\", \"progress\": 32, \"chapterUid\": 3}, {\"title\": \"浮生六记\", \"author\": \"沈复\", \"bookId\": \"1002\", \"cover\": \"https://cdn.weread.qq.com/b.png\", \"progress\": 54, \"chapterUid\": 3}, {\"title\": \"聊斋志异\", \"author\": \"蒲松龄\", \"bookId\": \"1003\", \"cover\": \"https://cdn.weread.qq.com/c.png\", \"progress\": 81, \"chapterUid\": 3}, {\"title\": \"西游记\", \"author\": \"吴承恩\", \"bookId\": \"1004\", \"cover\": \"https://cdn.weread.qq.com/d.png\", \"progress\": 3, \"chapterUid\": 3}, {\"title\": \"山海经\", \"author\": \"佚名\", \"bookId\": \"1005\"}, {\"title\": \"小窗幽记\", \"author\": \"陈继儒\", \"bookId\": \"1006\"}]}";
        } else if (strstr(url,"chapterInfos")) {
            assert(req->body && strstr(req->body,"1001"));
            data="{\"chapters\": [{\"chapterUid\": 1, \"chapterIdx\": 1, \"title\": \"甄士隐梦幻识通灵\", \"wordCount\": 8200}, {\"chapterUid\": 2, \"chapterIdx\": 2, \"title\": \"贾夫人仙逝扬州城\", \"wordCount\": 8440}, {\"chapterUid\": 3, \"chapterIdx\": 3, \"title\": \"贾雨村夤缘复旧职\", \"wordCount\": 8680}, {\"chapterUid\": 4, \"chapterIdx\": 4, \"title\": \"薄命女偏逢薄命郎\", \"wordCount\": 8920}, {\"chapterUid\": 5, \"chapterIdx\": 5, \"title\": \"游幻境指迷十二钗\", \"wordCount\": 9160}, {\"chapterUid\": 6, \"chapterIdx\": 6, \"title\": \"贾宝玉初试云雨情\", \"wordCount\": 9400}, {\"chapterUid\": 7, \"chapterIdx\": 7, \"title\": \"送宫花贾琏戏熙凤\", \"wordCount\": 9640}]}";
        } else if (strstr(url,"/reader/")) {
            // Model an oversized reader page, with the scalar on a boundary.
            assert(req->field && !strcmp(req->field,"\"psvts\""));
            static uint8_t window[FIELD_WINDOW+1];
            uint8_t block[8192];
            memset(block,' ',sizeof(block));
            size_t used=0;
            for (int i=0;i<128;++i) {
                if (i==127) memcpy(block+sizeof(block)-3,"\"ps",3);
                assert(field_feed(window,&used,req->field,block,sizeof(block)));
            }
            static const uint8_t fragment[]="vts\":\"123456\"}</script></html>";
            assert(field_feed(window,&used,req->field,fragment,sizeof(fragment)-1));
            data=(const char *)window;
        } else {
            assert(!out && req->body && req->referer);
            if (strstr(url,"chapter/e_0")) {
                ++downloads;
                // Exercise {} ticket refresh on chapter 2, TXT meta on chapter 3, t_0/t_1 on chapter 4.
                if (downloads==2 && !empty_once) {
                    empty_once=1;
                    --downloads;
                    data="{}";
                } else if (downloads==3) {
                    data="{\"bookId\":\"1001\",\"content\":\"贾雨村夤缘复旧职\\r\\n　　却说雨村补授了应天府。\\r\\n\"}";
                } else if (downloads==4) {
                    data="{\"bookId\":\"1001\",\"content\":\"\"}";
                } else {
                    data=load_shard("build/sdk-wr-e0.txt");
                }
            } else if (strstr(url,"chapter/e_1")) {
                data=load_shard("build/sdk-wr-e1.txt");
            } else if (strstr(url,"chapter/e_3")) {
                data=load_shard("build/sdk-wr-e3.txt");
            } else if (strstr(url,"chapter/t_0")) {
                data=load_shard("build/sdk-wr-t0.txt");
            } else if (strstr(url,"chapter/t_1")) {
                data=load_shard("build/sdk-wr-t1.txt");
            } else {
                assert(0);
            }
        }
    }
    if (data) length=strlen(data);
    return 0;
}
