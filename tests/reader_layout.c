#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <assert.h>
#include <time.h>

unsigned probe_pages,probe_layouts;
static size_t bytes,written,seeks;
static bool short_read,fail_write;
static const char path[]="chapter.txt", dir[]="cache";

size_t probe_read(void *p, size_t size, size_t n, FILE *f)
{
    if (short_read && size==1 && n==RD_WINDOW-4096) {
        --n;
        short_read=false;
    }
    size_t got=fread(p,size,n,f);
    bytes+=size*got;
    return got;
}

size_t probe_write(const void *p, size_t size, size_t n, FILE *f)
{
    if (fail_write) return 0;
    size_t got=fwrite(p,size,n,f);
    written+=size*got;
    return got;
}

int probe_seek(FILE *f, long offset, int whence)
{
    ++seeks;
    return fseek(f,offset,whence);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000.0+t.tv_nsec/1e6;
}

static rd_book_t *open_at(int rotation, bool pure)
{
    rd_book_t *b;
    assert(!rd_open_layout(&b,path,dir,rotation,pure,NULL,NULL));
    return b;
}

static void compare(const rd_book_t *b, const RdPage *ref)
{
    const RdPage *p=rd_page(b);
    assert(p->page_number==ref->page_number && p->chapter_offset==ref->chapter_offset);
    assert(p->line_count==ref->line_count && p->page_count==ref->page_count);
    assert(p->progress==ref->progress && p->bookmarked==ref->bookmarked);
    for (int i=0;i<p->line_count;++i) {
        const RdLine *a=p->lines+i,*r=ref->lines+i;
        assert(a->x==r->x && a->y==r->y && a->width==r->width && a->font_px==r->font_px);
        assert(!strcmp(a->text,r->text));
    }
}

static bool abort_layout(void *ctx)
{
    return probe_pages>=*(unsigned *)ctx;
}

static void reset(void)
{
    written=seeks=bytes=probe_pages=probe_layouts=0;
}

static rd_book_t *load_book(void)
{
    rd_book_t *b;
    assert(!rd_open(&b,path,"slots"));
    return b;
}

static void redundancy(void)
{
    rd_book_t *b=load_book();
    assert(!rd_save(b) && b->generation==1);
    rd_close(b);
    b=load_book();
    reset();
    assert(!rd_save(b) && b->generation==2 && written>=sizeof(RdState));
    rd_close(b);
    b=load_book();
    reset();
    assert(!rd_save(b) && !written && b->generation==2);
    rd_close(b);

    // Changing the active book still publishes its key and updates recents.
    assert(!rd_open(&b,"./chapter.txt","slots"));
    rd_close(b);
    b=load_book();
    char name[RD_PATH+8];
    snprintf(name,sizeof(name),"%s.ref.1",b->index_base);
    assert(!remove(name));
    reset();
    assert(!rd_save(b) && b->generation==2 && written && written<sizeof(RdState));
    FILE *f=fopen(name,"rb");
    assert(f && !fclose(f));
    RdHistory h;
    assert(rd_history("slots",&h,1)==1 && !strcmp(h.path,path));
    rd_close(b);

    // A write error when changing state cannot be hidden by the mirror.
    b=load_book();
    fail_write=true;
    assert(rd_finished(b,true)==RD_IO && !rd_is_finished(b));
    fail_write=false;
    rd_abandon(b);
    b=load_book();
    assert(b->generation==2 && !rd_is_finished(b));
    assert(!rd_save(b) && b->generation==3);
    rd_close(b);

    b=load_book();
    assert(!rd_finished(b,true) && b->generation==4);
    rd_close(b);
    b=load_book();
    assert(rd_is_finished(b) && !rd_save(b) && b->generation==5);
    rd_close(b);
    b=load_book();
    assert(!rd_save(b) && b->generation==5);
    rd_close(b);
    b=load_book();
    assert(!rd_clear_progress(b) && b->generation==6);
    rd_close(b);
    b=load_book();
    assert(!rd_clear_progress(b) && b->generation==7);
    rd_close(b);
    b=load_book();
    reset();
    assert(!rd_clear_progress(b) && b->generation==8 && written>=sizeof(RdState));
    rd_close(b);

    b=load_book();
    assert(!rd_save(b) && b->generation==9 && rd_is_finished(b));
    assert(!rd_record_save(b->base,&b->state,sizeof(b->state),12));
    rd_close(b);
    b=load_book();
    assert(!rd_save(b) && b->generation==13); // nonadjacent slots
    assert(!rd_record_save(b->base,&b->state,sizeof(b->state),UINT32_MAX-1));
    assert(!rd_record_save(b->base,&b->state,sizeof(b->state),UINT32_MAX));
    rd_close(b);
    b=load_book();
    assert(rd_save(b)==RD_RANGE && b->generation==UINT32_MAX);
    rd_abandon(b);
}

static void windows(void)
{
    rd_book_t *b;
    assert(!rd_open(&b,path,"windows"));
    reset();
    short_read=true;
    assert(rd_seek(b,1000)==RD_IO && !short_read);
    assert(!rd_seek(b,0));
    reset();
    assert(!rd_seek(b,1000) && !seeks && bytes==b->index.size-RD_WINDOW);
    assert(!rd_seek(b,0) && seeks>0);
    rd_abandon(b);
}

static void rollback(void)
{
    rd_book_t *b;
    assert(!rd_open(&b,path,"rollback") && !rd_seek(b,1000));
    const RdPage saved=b->page;
    RdStyle style=*rd_style(b);
    style.font_px+=4;
    for (int i=0; i<3; ++i) {
        uint32_t anchor=b->state.offset;
        short_read=true;
        int err;
        if (i==0) err=rd_set_rotation(b,1);
        else if (i==1) err=rd_set_pure(b,true);
        else err=rd_set_style(b,&style);
        assert(err==RD_IO && !short_read && !b->page_len);
        assert(!b->rotation && !b->pure && rd_style(b)->font_px==style.font_px-4);
        assert(b->state.offset==anchor);
        compare(b,&saved);
        assert(!rd_turn(b,-1) && !rd_turn(b,1));
        compare(b,&saved);
    }

    assert(!rd_save(b));
    for (int count=0; count<=1; ++count) {
        fail_write=true;
        assert(rd_bookmark(b)==RD_IO);
        assert(b->page.mark_count==count && b->page.bookmarked==(count!=0));
        assert((rd_mark(b,0)!=NULL)==(count!=0));
        fail_write=false;
        assert(!rd_bookmark(b) && b->page.mark_count==1-count);
    }
    rd_close(b);
}

static void peeks(void)
{
    rd_book_t *b;
    assert(!rd_open(&b,path,"peeks"));
    RdPage next;
    for (int i=0;i<4;++i) {
        assert(!rd_set_rotation(b,i) && !rd_set_pure(b,i>=2) && !rd_seek(b,0));
        for (int j=0;j<24;++j) {
            RdPage original=b->page;
            RdState state=b->state;
            bool dirty=b->dirty;
            assert(!rd_peek_next(b,&next));
            compare(b,&original);
            assert(!memcmp(&state,&b->state,sizeof(state)) && b->dirty==dirty);
            assert(!rd_turn(b,1) && next.rotation==i);
            compare(b,&next);
        }
        assert(!rd_seek(b,1000) && rd_peek_next(b,&next)==RD_END);
        assert(!rd_bookmark(b) && !rd_turn(b,-1) && !rd_peek_next(b,&next) && next.bookmarked);
        assert(!rd_turn(b,1));
        compare(b,&next);
        assert(!rd_bookmark(b));
    }
    rd_abandon(b);
}

static void check(void)
{
    peeks();
    rd_book_t *b=NULL;
    assert(rd_open_layout(&b,path,dir,-1,false,NULL,NULL)==RD_RANGE && !b);
    assert(rd_open_layout(&b,path,dir,4,true,NULL,NULL)==RD_RANGE && !b);
    // Saved in the previous process with rotation=1 and pure=true.
    for (int i=0;i<2;++i) {
        unsigned stop=i ? 4 : 1;
        reset();
        assert(rd_open_layout(&b,path,dir,1,!i,abort_layout,&stop)==RD_CANCEL && !b);
        assert(probe_pages>=stop);
    }
    reset();
    b=open_at(3,true);
    assert(probe_pages==1 && b->generation==1 && b->page.rotation==3);
    assert(b->state.offset==b->index.size-1 && b->page.page_count>128);
    const uint32_t anchor=b->state.offset;
    assert(!rd_turn(b,-1) && !rd_save(b));
    char name[RD_PATH+8];
    snprintf(name,sizeof(name),"%s.0",b->base);
    rd_close(b);
    FILE *f=fopen(name,"wb");
    assert(f && fputs("torn",f)>=0 && !fclose(f));
    b=open_at(1,true);
    assert(b->generation==1 && b->state.offset==anchor);
    // Valid journal CRC, invalid checkpoints: recover from the saved anchor.
    RdState damaged;
    uint32_t generation;
    assert(!rd_record_load(b->base,&damaged,sizeof(damaged),&generation) && generation==1);
    damaged.starts[0]=UINT32_MAX;
    assert(!rd_record_save(b->base,&damaged,sizeof(damaged),2));
    rd_abandon(b);
    reset();
    b=open_at(1,true);
    assert(probe_pages>128 && b->state.offset==anchor && b->generation==2);
    rd_abandon(b);
    for (int i=0;i<8;++i) {
        int rotation=i%4;
        bool pure=i>=4;
        reset();
        b=open_at(rotation,pure);
        assert(probe_layouts==1 && probe_pages>128 && b->state.offset==anchor);
        RdPage expected=b->page;
        rd_close(b);
        reset();
        b=open_at(rotation^2,pure);
        assert(probe_layouts==1 && probe_pages==1 && bytes>=b->index.size);
        assert(b->page.rotation==(rotation^2) && b->state.offset==anchor);
        compare(b,&expected);
        assert(!rd_turn(b,-1) && !rd_turn(b,1));
        compare(b,&expected);
        rd_abandon(b);
    }
    windows();
    rollback();
    redundancy();
    puts("layout, cancellation, window refill and journal redundancy checks passed");
}

static int by_time(const void *left, const void *right)
{
    double a=*(const double *)left;
    double b=*(const double *)right;
    return (a>b)-(a<b);
}

static void page_io(void)
{
    rd_book_t *b;
    assert(!rd_open(&b,path,"turn-io") && !rd_save(b));
    enum { turns=1000 };
    double latency[turns];
    reset();
    for (int i=0;i<turns;++i) {
        double begin=now();
        assert(!rd_turn(b,1));
        latency[i]=(now()-begin)*1000;
    }
    assert(!written && probe_layouts==turns);
    qsort(latency,turns,sizeof(double),by_time);
    printf("text turns=%d median=%.2f us p99=%.2f us max=%.2f us read=%zu writes=%zu seeks=%zu\n",
           turns,latency[500],latency[990],latency[999],bytes,written,seeks);
    assert(!rd_save(b) && written>0);
    printf("explicit save bytes=%zu\n",written);
    rd_close(b);
}

static void bench(void)
{
    page_io();
    RdPage ref={0};
    for (int i=0;i<2;++i) {
        double times[5];
        for (int k=0;k<5;++k) {
            rd_book_t *b;
            reset();
            double t=now();
            if (!i) {
                // Original device flow: resume portrait, then rotate, then hide chrome.
                assert(!rd_open(&b,path,dir));
                assert(!rd_set_rotation(b,1) && !rd_set_pure(b,true));
            } else b=open_at(1,true);
            times[k]=now()-t;
            if (!i && !k) ref=b->page;
            compare(b,&ref);
            assert(bytes>=b->index.size && probe_layouts==(i ? 1 : 3));
            assert(i ? probe_pages==1 : probe_pages>10000);
            rd_abandon(b);
        }
        qsort(times,5,sizeof(times[0]),by_time);
        printf("%s median=%.3f ms fread=%zu layouts=%u pages=%u final_page=%u\n",
               i?"direct":"sequential",times[2],bytes,probe_layouts,probe_pages,ref.page_number);
    }
}

int main(int argc, char **argv)
{
    assert(argc==2);
    if (!strcmp(argv[1],"save")) {
        rd_book_t *b=open_at(1,true);
        assert(!rd_seek(b,1000) && b->state.offset==b->index.size-1);
        assert(!rd_save(b));
        printf("single chapter %u bytes, final anchor %u\n",b->index.size,b->state.offset);
        rd_close(b);
    } else if (!strcmp(argv[1],"bench")) bench();
    else check();
}
