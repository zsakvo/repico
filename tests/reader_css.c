#include "css.h"
#include <assert.h>
#include <string.h>

static void bounds(const RdPage *p)
{
    int w=p->rotation&1 ? 1216 : 684;
    int h=p->rotation&1 ? 684 : 1216;
    for (int i=0;i<p->line_count;++i) {
        const RdLine *l=p->lines+i;
        assert(l->x>=0 && l->x+l->width<=w && l->y>=0 && l->y+l->font_px<=h);
        assert(!strstr(l->text,"隐藏"));
    }
    assert(p->image_x>=0 && p->image_x+p->image_w<=w && p->image_y>=0 && p->image_y+p->image_h<=h);
    assert(p->image2_x>=0 && p->image2_x+p->image2_w<=w && p->image2_y>=0 && p->image2_y+p->image2_h<=h);
}

static void check(rd_book_t *b)
{
    const RdPage *p=rd_page(b);
    assert(!rd_jump(b,0,0));
    assert(p->line_count>=7 && *p->illustration && *p->illustration2 && !p->image_background);
    const RdLine *l=p->lines;
    assert(l[0].flags&RD_LINE_WHITE);
    assert(l[0].font_px==28 && p->image_x<l[0].x && p->image_y<l[0].y);
    assert(p->image_x+p->image_w<p->image2_x && p->image2_y<l[0].y);
    assert(p->caption2_line==3 && p->image2_w>=350 && p->image2_w<390);
    assert((l[3].flags&RD_LINE_CENTER) && (l[4].flags&RD_LINE_CENTER));
    assert(l[3].x+l[3].width/2==235 && l[4].font_px==46 && (l[4].flags&RD_LINE_DIM));
    assert(l[5].x==145 && l[6].x==75 && l[6].y-l[5].y==46);
    bounds(p);
    assert(!rd_jump(b,1,0) && p->image_background && *p->illustration);
    assert((l[0].flags&RD_LINE_WHITE) && l[0].width==450 && !p->caption_line);
    assert(!rd_turn(b,1) && p->image_background && *p->illustration);
    assert((l[0].flags&RD_LINE_WHITE) && l[0].y==88);
    assert(!rd_jump(b,2,0) && p->line_count==2 && p->image_background && *p->illustration2);
    assert(l[0].y>580 && l[0].y<700 && l[1].font_px==78);
    assert(!rd_jump(b,3,0) && p->line_count==4 && !*p->illustration);
    assert(l[0].flags&RD_LINE_RIGHT);
    assert(l[1].flags&RD_LINE_RULE);
    assert(!l[2].flags && l[2].x==75 && (l[3].flags&RD_LINE_CENTER));
    for (int r=1;r<=4;++r) {
        assert(!rd_set_rotation(b,r%4));
        assert(!rd_jump(b,0,0) && *p->illustration && *p->illustration2);
        bounds(p);
        assert(!rd_jump(b,2,0) && p->line_count==2);
        bounds(p);
        assert(!rd_jump(b,0,0));
        for (int i=0;i<6;++i) {
            uint32_t at=p->chapter_offset;
            assert(!rd_turn(b,1));
            bounds(p);
            assert(!rd_turn(b,-1) && p->chapter_offset==at);
            assert(!rd_turn(b,1));
        }
    }
}

int main(int argc,char **argv)
{
    assert(argc==2);
    rd_book_t *b=NULL;
    assert(!rd_open(&b,argv[1],"cache"));
    RdStyle s=rd_default_style();
    s.font_px=35;
    assert(!rd_set_style(b,&s));
    check(b);
    unsigned anchor=rd_page(b)->chapter_offset;
    assert(!rd_bookmark(b));
    rd_close(b);
    assert(!rd_open(&b,argv[1],"cache"));
    assert(rd_page(b)->bookmarked && rd_page(b)->chapter_offset==anchor);
    check(b);
    rd_close(b);
    printf("%s styles, walks, four orientations, cached layout and anchors passed\n",argv[1]);
    return 0;
}
