#include "internal.h"
#include <assert.h>

static int line(const rd_book_t *b, const char *text)
{
    const RdPage *page=rd_page(b);
    for (int i=0;i<page->line_count;++i)
        if (strstr(page->lines[i].text,text)) return i;
    fprintf(stderr,"Missing '%s' at %u.%u\n",text,page->chapter_index,page->chapter_offset);
    for (int i=0;i<page->line_count;++i)
        fprintf(stderr,"%u %s\n",page->lines[i].text_start,page->lines[i].text);
    abort();
}

int main(int argc, char **argv)
{
    rd_book_t *b=NULL;
    assert(argc==4);
    assert(rd_open(&b,argv[1],argv[2])==RD_OK);
    assert(!!b->lazy == !strcmp(argv[3],"lazy"));
    bool split=!strcmp(argv[3],"split");
    unsigned second=split ? 2 : 1;
    assert(rd_jump(b,0,0)==RD_OK);
    assert(rd_follow_link(b,-1)==RD_END);
    assert(rd_follow_link(b,rd_page(b)->line_count)==RD_END);
    const char *absent[]={"same","missing","outside","network","invalid","extra","escape"};
    for (size_t i=0;i<sizeof(absent)/sizeof(*absent);++i) {
        assert(rd_follow_link(b,line(b,absent[i]))==RD_END);
        assert(rd_page(b)->chapter_index==0 && !rd_page(b)->chapter_offset);
        if (b->lazy) assert(!b->section_id);
    }
    RdSearch cursor={0};
    while (!cursor.found) assert(rd_search_step(b,"remote target",&cursor)==RD_OK);
    assert(cursor.chapter==second+split);
    assert(rd_search_finish(b)==RD_OK);
    if (b->lazy) assert(!b->section_id);
    RdPage next;
    assert(rd_peek_next(b,&next)==RD_OK);
    assert(rd_follow_link(b,line(b,"same")+1)==RD_OK);
    assert(rd_page(b)->chapter_index==split && (split || rd_page(b)->chapter_offset));
    line(b,"local target");
    int wrapped=line(b,"脚注")+1;
    if (wrapped>=rd_page(b)->line_count) {
        assert(rd_turn(b,1)==RD_OK);
        wrapped=0;
    }
    assert(rd_follow_link(b,wrapped)==RD_OK);
    assert(rd_page(b)->chapter_index==0 && !rd_page(b)->chapter_offset);
    assert(rd_follow_link(b,line(b,"begin"))==RD_OK);
    assert(rd_page(b)->chapter_index==second && !rd_page(b)->chapter_offset);
    line(b,"first");
    assert(rd_jump(b,0,0)==RD_OK);
    assert(rd_follow_link(b,line(b,"remote"))==RD_OK);
    assert(rd_page(b)->chapter_index==cursor.chapter && b->state.offset==cursor.match);
    if (split) assert(!strcmp(rd_page(b)->title,"Remote"));
    if (line(b,"remote target")==rd_page(b)->line_count-1) assert(rd_turn(b,1)==RD_OK);
    assert(rd_follow_link(b,line(b,"return"))==RD_OK);
    assert(rd_page(b)->chapter_index==0 && !rd_page(b)->chapter_offset);
    rd_close(b);
    return 0;
}
