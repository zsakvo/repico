#include "reader.h"
#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#undef malloc
#undef calloc
#undef realloc
#undef free

// Reader-owned buffers only. Count requested payload bytes, not libc stdio,
// allocator metadata or stack. Track transient realloc upper bound separately.
typedef union { max_align_t alignment; size_t bytes; } Allocation;
static size_t live, peak, moving;
static unsigned allocations, fail;

void *reader_test_realloc(void *p, size_t size)
{
    if (++allocations==fail) return NULL;
    Allocation *old=p ? (Allocation *)p-1 : NULL;
    size_t before=old ? old->bytes : 0;
    if (moving<live+size) moving=live+size;
    Allocation *next=realloc(old,sizeof(*next)+size);
    if (!next) return NULL;
    next->bytes=size;
    live=live-before+size;
    if (peak<live) peak=live;
    return next+1;
}
void *reader_test_malloc(size_t n) { return reader_test_realloc(NULL,n); }
void *reader_test_calloc(size_t count, size_t size)
{
    void *p=reader_test_malloc(count*size);
    if (p) memset(p,0,count*size);
    return p;
}
void reader_test_free(void *p)
{
    if (!p) return;
    Allocation *head=(Allocation *)p-1;
    assert(live>=head->bytes);
    live-=head->bytes;
    free(head);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1e3+t.tv_nsec*1e-6;
}

static void open_one(const char *path, const char *dir, int count, int warm)
{
    peak=moving=allocations=0;
    double start=now();
    rd_book_t *b=NULL;
    int err=rd_open(&b,path,dir);
    double ms=now()-start;
    if (err) fprintf(stderr,"open %s failed %d\n",path,err);
    assert(!err && b && rd_page(b)->chapter_count==(unsigned)count);
    assert(rd_page(b)->chapter_index==(warm ? (unsigned)count-1 : 0));
    assert(rd_page(b)->line_count>0);
    for (int i=0; i<count; ++i) {
        char title[64];
        snprintf(title,sizeof(title),"第%05d章",i);
        assert(!strcmp(rd_chapter(b,i)->title,title));
    }
    printf("%.6f %zu %zu %u\n",ms,peak,moving,allocations);
    if (!warm) {
        assert(!rd_jump(b,count-1,0));
        assert(!rd_save(b));
    }
    rd_close(b);
    assert(!live);
}

static bool cancel(void *context)
{
    unsigned *budget=context;
    return --*budget==0;
}

static void verify(void)
{
    rd_book_t *b=NULL;
    const char *errors[]={"ids.epub","zip.epub","local.epub","many.epub","oversize.epub"};
    for (unsigned i=0; i<5; ++i) {
        assert(rd_open(&b,errors[i],"errors")== (i<3 ? RD_FORMAT : RD_LIMIT));
        assert(!b && !live);
    }
    assert(!rd_open(&b,"normal.epub","keys") && rd_page(b)->chapter_count==3);
    const char *titles[]={"甲","乙","丙"}, *body[]={"一","二","三"};
    for (int i=0; i<3; ++i) {
        assert(!rd_jump(b,i,0));
        assert(!strcmp(rd_page(b)->title,titles[i]));
        assert(!strcmp(rd_page(b)->lines[0].text,body[i]));
    }
    rd_close(b);
    const char *locales[]={"C","C.UTF-8","zh_CN.UTF-8","en_US.UTF-8"};
    for (int i=0; i<4; ++i) {
        if (!setlocale(LC_CTYPE,locales[i])) continue;
        for (int j=0; j<2; ++j) {
            char dir[64];
            snprintf(dir,sizeof(dir),"locale-%d-%d",i,j);
            assert(!rd_open(&b,j ? "utf8-stored.epub" : "utf8-deflate.epub",dir));
            const RdPage *page=rd_page(b);
            assert(page->chapter_count==513 && !strcmp(page->book_title,"第1章 访山"));
            assert(!strcmp(page->author,"文章华") && !strcmp(page->lines[0].text,"第1章 访山𠮷"));
            for (unsigned n=0; n<513; ++n) {
                char title[64];
                snprintf(title,sizeof(title),"第%u章 访山",n+1);
                assert(!strcmp(rd_chapter(b,n)->title,title));
            }
            rd_close(b);
            assert(!live);
        }
        printf("UTF-8 cross-block checks passed (%s)\n",locales[i]);
    }
    setlocale(LC_CTYPE,"C");
    allocations=0;
    assert(!rd_open(&b,"n128.epub","normal"));
    unsigned count=allocations;
    rd_abandon(b);
    for (fail=1; fail<=count; ++fail) {
        char dir[64];
        snprintf(dir,sizeof(dir),"fault-%u",fail);
        allocations=0;
        assert(rd_open(&b,"n128.epub",dir)==RD_MEMORY);
        assert(!b && !live);
    }
    fail=0;
    for (unsigned i=1; i<140; i+=3) {
        unsigned budget=i;
        assert(rd_open_cancellable(&b,"n128.epub","interrupt",cancel,&budget)==RD_CANCEL);
        assert(!b && !live);
    }
    assert(!rd_open(&b,"n128.epub","interrupt"));
    rd_close(b);
    assert(!live);
    puts("EPUB key, limit, allocation and cancellation checks passed");
}

int main(int argc,char **argv)
{
    if (argc==2 && !strcmp(argv[1],"verify")) { verify(); return 0; }
    assert(argc==4);
    int count=atoi(argv[3]);
    open_one(argv[1],argv[2],count,0);
    open_one(argv[1],argv[2],count,1);
    return 0;
}
