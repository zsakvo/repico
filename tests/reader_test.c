#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include <assert.h>
#include <time.h>
#include <utime.h>
#include <inttypes.h>
#include <sys/stat.h>

static rd_book_t *open_ok(const char *path)
{
    rd_book_t *b = NULL;
    int err = rd_open(&b, path, "cache");
    if (err) fprintf(stderr, "failed %s: %d\n", path, err);
    assert(err == RD_OK && b);
    return b;
}


static void formats(void)
{
    const char *source[] = {"utf-8.txt", "gbk.txt", "utf-8-sig.txt", "utf-16.txt"};
    for (unsigned i = 0; i < 4; ++i) {
        rd_book_t *b = open_ok(source[i]);
        assert(rd_page(b)->chapter_count == 3);
        assert(!strcmp(rd_chapter(b,0)->title, "第1章 启程"));
        assert(!strcmp(rd_chapter(b,1)->title, "CHAPTER 2"));
        assert(!strcmp(rd_page(b)->lines[1].text, "一场雨。"));
        assert(!rd_turn(b, 2) && rd_page(b)->progress == 1000);
        assert(rd_turn(b, 1) == RD_END);
        assert(!rd_turn(b,-2) && rd_turn(b,-1) == RD_END);
        rd_close(b);
    }
    rd_book_t *preface = open_ok("preface.txt");
    assert(rd_page(preface)->chapter_count==2);
    assert(!strcmp(rd_chapter(preface,0)->title,"第一章 起点"));
    assert(!strcmp(rd_page(preface)->lines[0].text,"书前说明"));
    assert(!rd_jump(preface,1,0));
    assert(!strcmp(rd_page(preface)->lines[0].text,"第二章 转折"));
    rd_close(preface);
    rd_book_t *edge = open_ok("edge.txt");
    assert(rd_page(edge)->chapter_count == 3);
    assert(!strcmp(rd_chapter(edge,0)->title,"第1章 北"));
    assert(!strcmp(rd_chapter(edge,1)->title,"Chapter Two"));
    assert(!strcmp(rd_chapter(edge,2)->title,"CHAPTER IX"));
    rd_close(edge);
    edge = open_ok("edge16.txt");
    assert(rd_page(edge)->chapter_count==2);
    assert(!rd_jump(edge,1,0) && !rd_turn(edge,-1));
    const RdPage *p = rd_page(edge);
    assert(strstr(p->lines[p->line_count-1].text,"𐐀"));
    rd_close(edge);
    edge = open_ok("gbk-edge.txt");
    assert(rd_page(edge)->chapter_count==2);
    assert(!rd_jump(edge,1,0) && !rd_turn(edge,-1));
    p = rd_page(edge);
    assert(strstr(p->lines[p->line_count-1].text,"山"));
    rd_close(edge);
    const char *epubs[] = {"nav.epub", "ncx.epub"};
    for (unsigned i = 0; i < 2; ++i) {
        rd_book_t *b = open_ok(epubs[i]);
        assert(rd_page(b)->chapter_count == 3);
        assert(!strcmp(rd_page(b)->book_title, "山间 & 河流"));
        assert(!strcmp(rd_page(b)->author, "林木"));
        assert(!strcmp(rd_page(b)->lines[0].text, "甲&乙。"));
        assert(!strcmp(rd_chapter(b,0)->title, "开头"));
        assert(!strcmp(rd_chapter(b,1)->title, "插曲"));
        assert(!strcmp(rd_chapter(b,2)->title, "结尾"));
        assert(!rd_jump(b,2,0) && !strcmp(rd_page(b)->lines[0].text, "归去"));
        assert(!rd_turn(b,-1));
        const RdPage *p = rd_page(b);
        assert(!strcmp(p->lines[p->line_count-1].text, "终了"));
        char text[RD_PATH+8];
        snprintf(text, sizeof(text), "%s.txt", b->index_base);
        rd_close(b);
        FILE *f = fopen(text, "wb");
        assert(f && !fclose(f));
        b = open_ok(epubs[i]);
        assert(rd_page(b)->chapter_index == 1);
        rd_close(b);
    }
    const char *invalid[] = {"bad.txt", "empty.txt", "escape.epub", "broken.epub", "truncated.epub",
                             "cache/../many.txt", "invalid.ext"};
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
        rd_book_t *b = NULL;
        assert(rd_open(&b, invalid[i], "cache") < 0 && !b);
    }
}

static void pictures(void)
{
    const char *formats[]={"v2.epub","v3.epub","guide.epub"};
    for (unsigned i=0; i<3; ++i) {
        char path[RD_PATH];
        assert(!rd_epub_cover(formats[i],"cache",path));
        assert(!strncmp(path,"cache/i",7));
        FILE *image=fopen(path,"rb");
        assert(image && fgetc(image)==137 && !fclose(image));
        // A corrupt cached copy is rebuilt from ZIP data before use.
        image=fopen(path,"wb");
        assert(image && fputs("bad",image)>=0 && !fclose(image));
        rd_book_t *b=open_ok(formats[i]);
        const RdPage *p=rd_page(b);
        assert(b->index.images==2 && p->line_count>=4);
        assert(!strcmp(p->illustration,path));
        assert(p->image_w==604 && p->image_h==302 && p->image_x==40);
        assert(!strcmp(p->lines[0].text,"第一段"));
        assert(strstr(p->lines[1].text,"树下") && p->lines[1].y>=p->image_y+p->image_h);
        assert(strstr(p->lines[3].text,"缺失"));
        assert(!rd_turn(b,1));
        assert(!strcmp(p->illustration,path) && strstr(p->lines[0].text,"山间"));
        assert(!strcmp(p->lines[1].text,"终点"));
        rd_close(b);
        b=open_ok(formats[i]);
        assert(rd_page(b)->page_number==2 && b->index.images==2);
        assert(!rd_turn(b,-1) && !strcmp(rd_page(b)->illustration,path));
        rd_close(b);
    }
    const char *rejected[]={"invalid.epub","oversized.epub","unsafe.epub","nav.epub"};
    for (unsigned i=0; i<4; ++i) {
        char path[RD_PATH];
        assert(rd_epub_cover(rejected[i],"cache",path)!=RD_OK && !*path);
        if (i<3) {
            rd_book_t *b=open_ok(rejected[i]);
            assert(!*rd_page(b)->illustration);
            assert(strstr(rd_page(b)->lines[1].text,"树下"));
            rd_close(b);
        }
    }
}

static void marks(void)
{
    rd_book_t *b = open_ok("many.txt");
    for (unsigned i = 0; i < 64; ++i) {
        assert(!rd_jump(b, i, 0));
        assert(!rd_bookmark(b));
        assert(rd_page(b)->bookmarked);
    }
    assert(!rd_turn(b,1));
    assert(rd_bookmark(b) == RD_LIMIT && rd_page(b)->mark_count == 64);
    assert(!rd_finished(b, true) && rd_is_finished(b));
    assert(!rd_clear_progress(b) && rd_page(b)->bookmarked);
    rd_close(b);
    RdHistory history[32];
    int history_len = rd_history("cache", history, 32);
    assert(history_len >= 0);
    assert(history_len && !strcmp(history[0].path,"many.txt"));
    assert(history[0].cleared && history[0].finished && !history[0].progress);
    b = open_ok("many.txt");
    assert(rd_page(b)->mark_count == 64 && rd_page(b)->chapter_index == 0);
    assert(!rd_jump_mark(b, 42) && rd_page(b)->chapter_index == 42);
    assert(!rename("cache", "uncard"));
    assert(rd_delete_mark(b, 42) == RD_IO && rd_page(b)->mark_count == 64);
    assert(!rename("uncard", "cache"));
    assert(!rd_bookmark(b) && rd_page(b)->mark_count == 63);
    assert(!rd_page(b)->bookmarked && rd_mark(b,42)->chapter_index == 43);
    char cache[RD_PATH+8];
    snprintf(cache, sizeof(cache), "%s.idx", b->index_base);
    rd_close(b);
    FILE *f = fopen(cache, "wb");
    assert(f && fputs("damaged index", f) >= 0 && !fclose(f));
    b = open_ok("many.txt");
    assert(rd_page(b)->chapter_count == 88 && rd_page(b)->chapter_index == 42);
    assert(!rd_mark(b,63) && !rd_chapter(b,88));
    for (unsigned i=0; i<64; ++i) {
        assert(!rd_jump(b,i,0));
        rd_abandon(b);
        b = open_ok("many.txt");
        assert(rd_page(b)->chapter_index == 42);
    }
    rd_close(b);
    RdHistory h;
    assert(rd_history("cache", &h, 1) == 1 && rd_matches("many.txt", &h));
    assert(h.finished && !h.cleared && strstr(h.chapter_title, "43"));
    struct stat st;
    assert(!stat("many.txt",&st) && h.modified==(int64_t)st.st_mtime);
    f = fopen("many.txt", "rb+");
    assert(f && !fseek(f, 23, SEEK_SET) && fputc('7', f) == '7' && !fclose(f));
    assert(!rd_matches("many.txt", &h));
    b = open_ok("many.txt");
    assert(!rd_page(b)->mark_count && !rd_page(b)->chapter_index);
    rd_close(b);
}

static bool stop_open(void *arg)
{
    int *budget=arg;
    return --*budget==0;
}

static void fonts(void)
{
    const char *paths[]={"font-good.epub","font-plain.epub","font-otf.epub"};
    char out[RD_PATH], previous[RD_PATH];
    for (unsigned i=0; i<3; ++i) {
        struct stat st;
        if (i==2 && stat(paths[i],&st)) continue;
        rd_book_t *b=open_ok(paths[i]);
        assert(!rd_use_embedded_font(b));
        int budget=1;
        assert(rd_epub_font_cancellable(b,out,stop_open,&budget)==RD_END && budget==1 && !*out);
        assert(!rd_set_embedded_font(b,true));
        assert(rd_epub_font_cancellable(b,out,stop_open,&budget)==RD_CANCEL && !*out);
        rd_abandon(b);
        b=open_ok(paths[i]);
        assert(!rd_use_embedded_font(b) && !rd_set_embedded_font(b,true));
        assert(!rd_epub_font(b,out) && !strncmp(out,b->base,strlen(b->base)));
        assert(!strcmp(out+strlen(b->base),i==2?".otf":".ttf"));
        assert(!stat(out,&st) && st.st_size>512);
        struct utimbuf times={st.st_atime,1234567890};
        assert(!utime(out,&times));
        strcpy(previous,out);
        rd_close(b);
        b=open_ok(paths[i]);
        assert(rd_use_embedded_font(b) && !rd_epub_font(b,out));
        assert(!strcmp(out,previous) && !stat(out,&st) && st.st_mtime==times.modtime);
        FILE *f=fopen(out,"rb+");
        assert(f && fputc('X',f)=='X' && !fclose(f));
        assert(!rd_epub_font(b,out) && !strcmp(out,previous));
        f=fopen(out,"rb");
        assert(f && fgetc(f)==(i==2?'O':0) && !fclose(f));
        assert(!rd_turn(b,1) && rd_page(b)->chapter_index==1);
        assert(!rd_set_embedded_font(b,false));
        rd_close(b);
        b=open_ok(paths[i]);
        assert(!rd_use_embedded_font(b) && rd_epub_font(b,out)==RD_END && !*out);
        rd_close(b);
    }
    rd_book_t *large=open_ok("font-cancel.epub");
    assert(!rd_set_embedded_font(large,true));
    int chunks=12;
    assert(rd_epub_font_cancellable(large,out,stop_open,&chunks)==RD_CANCEL && !*out);
    char part[RD_PATH+12];
    snprintf(part,sizeof(part),"%s.ttf.part",large->base);
    struct stat info;
    assert(stat(part,&info) && !rd_epub_font(large,out));
    assert(!stat(out,&info) && info.st_size>1024*1024);
    rd_close(large);
    const char *bad[]={"stylesheet","disabled","weight","no-link","foreign-link","inline","encrypted","wrong-mime","missing",
        "other","conflict","duplicate","mixed","import","bold","network","escape","encoded",
        "format","large-css","bad-css","invalid","checksum","truncated","huge","bounds"};
    for (unsigned i=0; i<sizeof(bad)/sizeof(bad[0]); ++i) {
        char path[80];
        snprintf(path,sizeof(path),"font-%s.epub",bad[i]);
        rd_book_t *b=open_ok(path);
        assert(!rd_set_embedded_font(b,true));
        assert(rd_epub_font(b,out)!=RD_OK && !*out);
        assert(!rd_turn(b,1) && rd_page(b)->chapter_index==1);
        rd_abandon(b);
    }
    rd_book_t *b=open_ok("utf-8.txt");
    assert(rd_set_embedded_font(b,true)==RD_RANGE && rd_epub_font(b,out)==RD_END && !*out);
    rd_close(b);
    puts("embedded font checks passed");
}

static void interrupted_open(void)
{
    const char *paths[]={"large.txt","nav.epub","edge16.txt","gbk-edge.txt"};
    for (unsigned i=0; i<sizeof(paths)/sizeof(paths[0]); ++i) {
        rd_book_t *b=NULL;
        int budget=3;
        assert(rd_open_cancellable(&b,paths[i],"interrupted",stop_open,&budget)==RD_CANCEL && !b);
        assert(!budget);
        assert(!rd_open(&b,paths[i],"interrupted"));
        assert(!rd_page(b)->chapter_index);
        rd_close(b);
    }
    int budget=4;
    rd_book_t *b=NULL;
    assert(rd_open_cancellable(&b,"large.txt","interrupted",stop_open,&budget)==RD_CANCEL);
    assert(!b && !budget);
    budget=100000;
    assert(!rd_open_cancellable(&b,"large.txt","interrupted",stop_open,&budget));
    int used=budget;
    assert(!rd_seek(b,800) && budget==used);
    rd_close(b);
}

static void save_long_chapter(void)
{
    rd_book_t *b=open_ok("long.txt");
    assert(!rd_seek(b,950));
    uint32_t count=rd_page(b)->page_number;
    assert(count>10000 && !b->first_page);
    FILE *f=fopen("boundaries","wb");
    assert(f && fwrite(b->pages,sizeof(uint32_t),count,f)==count && !fclose(f));
    rd_close(b);
}

static void resume_long_chapter(void)
{
    rd_book_t *b=open_ok("long.txt");
    uint32_t count=rd_page(b)->page_number;
    assert(count>10000 && b->page_len<=RD_HINTS && b->state.hint_count>RD_HINTS);
    FILE *f=fopen("boundaries","rb");
    assert(f && !fseek(f,0,SEEK_END) && ftell(f)==(long)(count*sizeof(uint32_t)));
    for (unsigned i=1; i<=83; ++i) {
        uint32_t k=(uint64_t)count*((i*37)%83)/83;
        uint32_t pos;
        assert(!fseek(f,(long)(k*sizeof(pos)),SEEK_SET) && fread(&pos,sizeof(pos),1,f));
        assert(!rd_jump(b,0,pos));
        assert(rd_page(b)->chapter_offset==pos && rd_page(b)->page_number==k+1);
        assert(b->page_len<count/10);
        if (k) {
            assert(!rd_turn(b,-1) && rd_page(b)->page_number==k);
            assert(!rd_turn(b,1) && rd_page(b)->chapter_offset==pos);
        }
    }
    assert(!fclose(f));
    rd_close(b);
}

static void populate_shelf(void)
{
    save_long_chapter();
    assert(!mkdir("shelf",0755));
    for (unsigned i=0; i<1024; ++i) {
        char path[64];
        snprintf(path,sizeof(path),"shelf/book-%04u.txt",i);
        FILE *f=fopen(path,"wb");
        assert(f && fputs("第一章 旅途\n起点\n第二章 回家\n终点\n第三章 尾声\n结束",f)>=0 && !fclose(f));
        rd_book_t *b;
        assert(!rd_open(&b,path,"shelf-cache"));
        assert(!rd_jump(b,1,0));
        assert(!rd_finished(b,(i%2)==0));
        if (i==2) assert(!rd_clear_progress(b));
        if (i==3) {
            assert(!rd_turn(b,1));
            assert(!rd_save(b));
            char slot[RD_PATH+8];
            snprintf(slot,sizeof(slot),"%s.%d",b->base,(int)(b->generation&1));
            f=fopen(slot,"wb");
            assert(f && fputs("interrupted",f)>=0 && !fclose(f));
        }
        rd_close(b);
        if (i==32) {
            uint64_t ids[40];
            assert(rd_recents("shelf-cache",ids,40)==32);
            assert(ids[0]==rd_path_id(path) && ids[31]==rd_path_id("shelf/book-0001.txt"));
        }
    }
}

static void restart_shelf(void)
{
    resume_long_chapter();
    uint64_t recent[32];
    assert(rd_recents("shelf-cache",recent,32)==32);
    assert(recent[0]==rd_path_id("shelf/book-1023.txt"));
    assert(recent[31]==rd_path_id("shelf/book-0992.txt"));
    RdHistory h;
    assert(rd_lookup("shelf-cache","never-opened.txt",&h)==RD_END);
    for (unsigned i=0; i<1024; ++i) {
        char path[64];
        snprintf(path,sizeof(path),"shelf/book-%04u.txt",i);
        if (i==4 || i==5) {
            char damaged[RD_PATH];
            snprintf(damaged,sizeof(damaged),"shelf-cache/%016" PRIx64 ".%s",
                     rd_path_id(path),i==4?"idx":"ref.1");
            FILE *f=fopen(damaged,"wb");
            assert(f && fputs("torn",f)>=0 && !fclose(f));
        }
        assert(!rd_lookup("shelf-cache",path,&h));
        assert(!strcmp(h.path,path) && h.finished==(i%2==0));
        assert(h.cleared==(i==2) && h.chapter_index==(i==2?0:1));
        assert(rd_matches(path,&h));
    }
    const char *path="shelf/book-0000.txt";
    assert(!rd_lookup("shelf-cache",path,&h));
    struct stat st;
    assert(!stat(path,&st));
    FILE *f=fopen(path,"rb+");
    assert(f && !fseek(f,10,SEEK_SET) && fwrite("更",3,1,f) && !fclose(f));
    struct utimbuf times={st.st_atime,st.st_mtime};
    assert(!utime(path,&times) && !stat(path,&st));
    assert(h.modified==(int64_t)st.st_mtime && h.size==st.st_size);
    assert(!rd_matches(path,&h));
    rd_book_t *b;
    assert(!rd_open(&b,path,"shelf-cache") && !rd_is_finished(b));
    assert(!rd_page(b)->chapter_index);
    rd_close(b);
    assert(!rd_lookup("shelf-cache",path,&h) && !h.finished && rd_matches(path,&h));
    puts("shelf restart checks passed for 1024 books");
}

static void cancellation(void)
{
    rd_book_t *b=open_ok("large.txt");
    rd_close(b);
    RdHistory h;
    assert(rd_history("cache",&h,1)==1);
    RdVerifier *v;
    assert(!rd_verify_begin(&v,&h) && rd_verify_step(v,1)==RD_END);
    rd_verify_free(v);
    assert(rd_matches(h.path,&h));
    h.checksum^=1;
    assert(!rd_verify_begin(&v,&h));
    unsigned steps=0;
    int result;
    do {
        result=rd_verify_step(v,1);
        ++steps;
    } while (result==RD_END);
    assert(steps==(h.size+RD_WINDOW-1)/RD_WINDOW && result==RD_FORMAT);
    rd_verify_free(v);
    ++h.size;
    assert(rd_verify_begin(&v,&h)==RD_FORMAT && !v);
}

static void crc_collision(void)
{
    const char *a = "670009b22c087272", *b = "a02552f76dbdf5fd";
    assert(rd_crc(0,a,16)==rd_crc(0,b,16));
    FILE *f = fopen("pair.txt","wb");
    assert(f && fputs(a,f)>=0 && !fclose(f));
    rd_book_t *book = open_ok("pair.txt");
    assert(!rd_bookmark(book));
    rd_close(book);
    RdHistory h;
    assert(rd_history("cache",&h,1)==1 && rd_matches("pair.txt",&h));
    f = fopen("pair.txt","wb");
    assert(f && fputs(b,f)>=0 && !fclose(f));
    assert(!rd_matches("pair.txt",&h));
    book = open_ok("pair.txt");
    assert(!rd_page(book)->mark_count && !strcmp(rd_page(book)->lines[0].text,b));
    rd_close(book);
}

static void journal(void)
{
    uint32_t g;
    const char a[] = "slot1", b[] = "slot2";
    char out[sizeof(a)];
    assert(!rd_record_save("journal", a, sizeof(a), 1));
    for (size_t n=0; n < 16+sizeof(b); ++n) {
        assert(!rd_record_save("journal", b, sizeof(b), 2));
        FILE *f = fopen("journal.0", "rb");
        char bytes[16+sizeof(b)];
        assert(f && fread(bytes, 1, sizeof(bytes), f) == sizeof(bytes) && !fclose(f));
        f = fopen("journal.0", "wb");
        assert(f && fwrite(bytes, 1, n, f) == n && !fclose(f));
        assert(!rd_record_load("journal", out, sizeof(out), &g));
        assert(g == 1 && !strcmp(out, a));
    }
}

static uint32_t compact(const char *s, uint32_t sum)
{
    size_t len = strlen(s);
    while (len) {
        uint32_t cp;
        size_t n = rd_decode((const uint8_t *)s, len, &cp);
        assert(cp != 0xfffd);
        if (cp > ' ' && cp != 0x3000) sum = rd_crc(sum, s, n);
        s += n;
        len -= n;
    }
    return sum;
}

static void pagination(void)
{
    const char *path = "novel.一.txt";
    rd_book_t *b = open_ok(path);
    assert(!strcmp(rd_page(b)->book_title,"novel.一"));
    char *data = calloc(b->index.size + 1, 1);
    FILE *f = fopen(path, "rb");
    assert(f && fread(data, 1, b->index.size, f) == b->index.size && !fclose(f));
    uint32_t expected = compact(data, 0);
    free(data);
    for (int size = 20; size <= 80; size += 10) {
        RdStyle s = rd_default_style();
        s.font_px = size;
        s.margin = size;
        s.indent = 3;
        s.line_gap = size / 3;
        s.large_title = size % 20 > 0;
        assert(!rd_set_style(b, &s));
        assert(!rd_seek(b, 0));
        uint32_t checksum = 0, count = 0;
        do {
            const RdPage *p = rd_page(b);
            assert(p->line_count && p->page_number == ++count);
            for (int i = 0; i < p->line_count; ++i) {
                const RdLine *line = p->lines + i;
                assert(line->x >= s.margin && line->y + line->font_px <= 1152);
                checksum = compact(line->text, checksum);
            }
        } while (!rd_turn(b, 1));
        assert(expected == checksum && rd_page(b)->page_count == count);
        assert(!rd_turn(b, -(int)(count-1)) && rd_page(b)->page_number == 1);
    }
    assert(!rd_seek(b, 533));
    assert(!rd_bookmark(b));
    uint32_t anchor = rd_mark(b,0)->chapter_offset;
    assert(!rd_jump_mark(b,0));
    RdStyle s = rd_default_style();
    assert(!rd_set_style(b, &s));
    assert(rd_page(b)->bookmarked && rd_page(b)->chapter_offset <= anchor && anchor < b->page_end);
    uint32_t page = rd_page(b)->chapter_offset;
    uint32_t number = rd_page(b)->page_number;
    rd_close(b);
    b = open_ok(path);
    assert(rd_page(b)->chapter_offset == page && rd_page(b)->bookmarked);
    assert(rd_style(b)->font_px == 40);
    assert(number > RD_HINTS && rd_page(b)->page_number == number);
    assert(b->page_len <= RD_HINTS+1);
    assert(!rd_turn(b,-(int)RD_HINTS));
    assert(rd_page(b)->page_number == number-RD_HINTS);
    assert(!rd_turn(b,RD_HINTS));
    assert(rd_page(b)->chapter_offset == page);
    assert(!rd_set_pure(b,true));
    assert(rd_style(b)->header && rd_style(b)->footer);
    assert(rd_page(b)->lines[0].y == rd_style(b)->margin);
    assert(rd_page(b)->chapter_offset <= anchor && anchor < b->page_end);
    assert(!rd_set_pure(b,false));
    assert(rd_page(b)->chapter_offset == page && rd_page(b)->lines[0].y == 88);
    rd_close(b);
}

static void rotations(void)
{
    rd_book_t *b=open_ok("novel.一.txt");
    assert(!rd_seek(b,573));
    uint32_t anchor=b->state.offset;
    assert(!rd_set_rotation(b,0));
    uint32_t portrait=rd_page(b)->chapter_offset;
    for (int i=0; i<8; ++i) {
        int r=(i+1)%4;
        assert(!rd_set_rotation(b,r));
        const RdPage *p=rd_page(b);
        assert(p->rotation==r && p->line_count && p->chapter_offset<=anchor && anchor<b->page_end);
        assert(b->state.offset==anchor);
        int w=(r&1)?1216:684, h=(r&1)?684:1216;
        for (int line=0; line<p->line_count; ++line) {
            const RdLine *l=p->lines+line;
            assert(l->x>=rd_style(b)->margin && l->y>=88);
            assert(l->y+l->font_px<=h-64);
            int x=l->x;
            const uint8_t *q=(const uint8_t *)l->text;
            size_t left=strlen(l->text);
            while (left) {
                uint32_t c;
                size_t n=rd_decode(q,left,&c);
                x+=rd_advance(c,l->font_px);
                q+=n;
                left-=n;
            }
            assert(x<=w-rd_style(b)->margin);
        }
        if (!(r&1)) assert(p->chapter_offset==portrait);
    }
    assert(rd_set_rotation(b,-1)==RD_RANGE && rd_set_rotation(b,4)==RD_RANGE);
    assert(!rd_set_rotation(b,3));
    rd_close(b);
    b=open_ok("novel.一.txt");
    assert(!rd_page(b)->rotation && b->state.offset==anchor);
    assert(!rd_set_rotation(b,3) && !rd_turn(b,1));
    assert(!rd_turn(b,-1) && rd_page(b)->chapter_offset<=anchor && anchor<b->page_end);
    rd_close(b);
    b=open_ok("v3.epub");
    RdStyle style=rd_default_style();
    style.font_px=80;
    style.margin=120;
    style.large_title=true;
    assert(!rd_set_style(b,&style) && !rd_set_pure(b,true));
    for (int r=0; r<4; ++r) {
        assert(!rd_set_rotation(b,r));
        assert(!rd_jump(b,0,b->images[0].at));
        int w=(r&1)?1216:684, h=(r&1)?684:1216;
        const RdPage *p=rd_page(b);
        assert(*p->illustration && p->image_w>0 && p->image_h>0);
        assert(p->image_x>=120 && p->image_x+p->image_w<=w-120);
        assert(p->image_y>=120 && p->image_y+p->image_h<=h-120);
    }
    rd_close(b);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void bench(void)
{
    double start = now();
    rd_book_t *b = open_ok("large.txt");
    double index = now() - start;
    assert(rd_page(b)->chapter_count == 1024);
    uint32_t size = b->index.size;
    assert(!rd_jump(b, 900, 3067));
    rd_close(b);
    start = now();
    b = open_ok("large.txt");
    double resume = now() - start;
    assert(rd_page(b)->chapter_index == 900);
    start = now();
    for (int i = 0; i < 1000; ++i) assert(!rd_turn(b, 1));
    double page = now() - start;
    start = now();
    assert(!rd_save(b));
    double save = now() - start;
    printf("host TXT bytes=%u cold_index_open_ms=%.3f resume_open_ms=%.3f 1000_turns_ms=%.3f save_ms=%.3f\n",
           size,index,resume,page,save);
    rd_close(b);
    b=open_ok("long.txt");
    start=now();
    assert(!rd_seek(b,950));
    double seek=now()-start;
    uint32_t anchor=rd_page(b)->chapter_offset;
    rd_close(b);
    start=now();
    b=open_ok("long.txt");
    double reopen=now()-start;
    assert(rd_page(b)->chapter_offset==anchor);
    start=now();
    assert(!rd_seek(b,800));
    double reverse=now()-start;
    printf("host single chapter bytes=%u seek_95_ms=%.3f resume_ms=%.3f reverse_80_ms=%.3f\n",
           b->index.size,seek,reopen,reverse);
    rd_close(b);
}

int main(int argc, char **argv)
{
    assert(rd_crc(0, "123456789", 9) == 0xcbf43926);
    if (argc > 1 && !strcmp(argv[1], "bench")) bench();
    else if (argc>1 && !strcmp(argv[1],"populate")) populate_shelf();
    else if (argc>1 && !strcmp(argv[1],"restart")) restart_shelf();
    else {
        formats();
        pictures();
        fonts();
        marks();
        crc_collision();
        cancellation();
        interrupted_open();
        journal();
        pagination();
        rotations();
        puts("reader checks passed");
    }
    return 0;
}
