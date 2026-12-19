#include "internal.h"
#include <assert.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

static rd_book_t *open_profile(const char *book, const char *dir)
{
    rd_book_t *b=NULL;
    assert(!rd_open_deferred(&b,book,dir,0,false,NULL,NULL));
    assert(b && b->lazy && rd_page(b)->chapter_count==1415);
    return b;
}

static void pictures(void)
{
    char cover[RD_PATH];
    const char *cases[]={"hidden.epub","meta.epub","svg.epub","named.epub","body.epub"};
    for (int i=0;i<5;i++) assert(!rd_epub_cover(cases[i],"photos",cover));
    assert(rd_epub_cover("unsafe.epub","photos",cover)!=RD_OK && !*cover);
    rd_book_t *b;
    for (int j=0;j<2;++j) {
        assert(!rd_open(&b,"svg.epub","cache"));
        const RdPage *p=rd_page(b);
        assert(*p->illustration && *p->illustration2 && p->caption_line==1 && p->caption2_line==2);
        assert(p->image_y+p->image_h<=p->image2_y);
        assert(!strcmp(p->lines[0].text,"〔插图〕石 & 水"));
        assert(!rd_jump(b,1,0) && *p->illustration && !*p->illustration2);
        assert(p->image_y>=88 && p->image_y+p->image_h<=1152);
        assert(p->image_h==1064);
        assert(!rd_jump(b,2,0) && !*p->illustration && !*p->illustration2);
        assert(!rd_jump(b,0,0));
        rd_close(b);
    }
}

static void lazy(void)
{
    rd_book_t *b=open_profile("sample.epub","cache");
    const RdPage *p=rd_page(b);
    assert(rd_fingerprint_pending(b) && !p->chapter_index && *p->illustration);
    assert(rd_fingerprint_step(b,4)==RD_END);
    assert(!rd_turn(b,1) && p->chapter_index==1 && p->image_h<=160 && p->caption_line==3);
    assert(!rd_turn(b,-1) && !p->chapter_index);
    assert(!rd_jump(b,22,0) && *p->illustration && !p->caption_line && !strcmp(p->lines[0].text,"卷二"));
    assert(!rd_jump(b,23,0) && !*p->illustration);
    assert(!rd_jump(b,24,0) && *p->illustration);
    struct stat st;
    assert(!stat(p->illustration,&st) && st.st_size>4*1024*1024);
    int last=0, images=0;
    for (unsigned i=0;i<p->chapter_count;++i) {
        assert(!rd_jump(b,i,0));
        assert(p->progress>=last && p->chapter_index==i);
        if (*p->illustration) ++images;
        last=p->progress;
    }
    assert(images==1407);
    for (int i=1000;i>=0;i-=5) {
        assert(!rd_seek(b,i));
        if (i==1000) assert(p->progress==1000);
    }
    assert(!rd_jump(b,851,0) && !rd_turn(b,3));
    unsigned at=p->chapter_offset;
    assert(at);
    while (rd_fingerprint_pending(b)) assert(rd_fingerprint_step(b,8)>=0);
    assert(!rd_bookmark(b));
    assert(!rd_finished(b,true));
    rd_close(b);
    b=open_profile("sample.epub","cache");
    p=rd_page(b);
    assert(!rd_fingerprint_pending(b) && p->chapter_index==851 && at==p->chapter_offset);
    assert(rd_is_finished(b) && p->bookmarked && !rd_jump_mark(b,0));
    assert(!rd_set_rotation(b,1) && !rd_turn(b,-1));
    rd_abandon(b);
    b=open_profile("sample.epub","cancel");
    assert(rd_fingerprint_pending(b));
    rd_abandon(b);
    b=open_profile("sample.epub","cancel");
    assert(rd_fingerprint_pending(b) && !rd_save(b) && !rd_fingerprint_pending(b));
    rd_close(b);
    b=open_profile("bad.epub","broken");
    assert(rd_jump(b,123,0)==RD_FORMAT && !rd_page(b)->chapter_index);
    assert(!rd_turn(b,1));
    rd_abandon(b);
}

int main(int argc,char **argv)
{
    assert(argc==2);
    if (!strcmp(argv[1],"test")) {
        pictures();
        lazy();
    } else if (!strcmp(argv[1],"replace")) {
        rd_book_t *b=open_profile("sample.epub","cache");
        assert(!rd_fingerprint_pending(b) && !rd_is_finished(b));
        assert(!rd_page(b)->chapter_index && !rd_mark(b,0));
        rd_abandon(b);
    } else if (!strcmp(argv[1],"restore")) {
        rd_book_t *b=open_profile("sample.epub","history");
        assert(!rd_fingerprint_pending(b) && rd_page(b)->chapter_index==1414);
        rd_abandon(b);
    }
    return 0;
}
