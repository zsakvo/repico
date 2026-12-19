#include "css.h"
#include <strings.h>

// Deliberately small CSS subset. Selectors and declaration lists live for
// one archive. Inline rules and the element stack reset at each spine item.
enum { MAX_SHEETS=16, MAX_RULES=256, MAX_VALUES=1536, MAX_DEPTH=32, CSS_BUCKETS=128 };
enum Property {
    SIZE, ALIGN, INDENT, LEADING, WEIGHT, ITALIC, COLOR, UNDERLINE, DISPLAY, FLOAT,
    MT, MR, MB, ML, PT, PR, PB, PL, WIDTH, HEIGHT, BACK, BG_W, BG_H, BREAK, NPROP
};
enum { UNSET=-32768, AUTO=-32767, REL=10000 };
typedef struct { int16_t value; uint8_t key, important; } Value;
typedef struct { char *selector; uint16_t first, end, specificity, sheet; uint8_t len; int16_t next; } Rule;
typedef struct {
    char tag[16], classes[96], id[64];
    uint8_t tag_len, id_len;
    CssStyle style;
    int back;
    CssDim bottom;
    bool hidden, block;
} Element;
typedef struct { int entry, order; char *source; } Sheet;
typedef struct { int16_t tag[CSS_BUCKETS], cls[CSS_BUCKETS], id[CSS_BUCKETS], any; } CssIndex;
struct Css {
    CssUrl url;
    void *context;
    Sheet sheets[MAX_SHEETS];
    Rule rules[MAX_RULES];
    Value values[MAX_VALUES];
    Element stack[MAX_DEPTH];
    CssIndex index, keep_index;
    int count, rules_n, values_n, depth, overflow, order;
    int external, keep_rules, keep_values;
    CssDim pending;
};

static uint32_t hash_bytes(const char *s, size_t n, bool lower)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (lower) ch = (unsigned char)ascii_lower(ch);
        h = (h ^ ch) * 16777619u;
    }
    return h;
}

static void index_rule(Css *c, int idx)
{
    Rule *r = c->rules + idx;
    const char *s = r->selector, *end = s + r->len, *start = end;
    while (start > s && !ascii_space(start[-1]) && start[-1] != '>') --start;
    const char *id_s = NULL, *cls_s = NULL, *tag_s = NULL;
    size_t id_n = 0, cls_n = 0, tag_n = 0;
    const char *p = start;
    while (p < end) {
        int tok = *p == '#' || *p == '.' ? *p++ : 0;
        const char *b = p;
        while (p < end && *p != '#' && *p != '.') ++p;
        size_t n = (size_t)(p - b);
        if (!n) break;
        if (tok == '#' && !id_s) { id_s = b; id_n = n; }
        else if (tok == '.' && !cls_s) { cls_s = b; cls_n = n; }
        else if (!tok && !tag_s && !(n == 1 && *b == '*')) { tag_s = b; tag_n = n; }
    }
    int16_t *head = &c->index.any;
    if (id_s) head = &c->index.id[hash_bytes(id_s, id_n, false) & (CSS_BUCKETS - 1)];
    else if (cls_s) head = &c->index.cls[hash_bytes(cls_s, cls_n, false) & (CSS_BUCKETS - 1)];
    else if (tag_s) head = &c->index.tag[hash_bytes(tag_s, tag_n, true) & (CSS_BUCKETS - 1)];
    r->next = *head;
    *head = (int16_t)idx;
}

static char *trim(char *s)
{
    while (ascii_space(*s)) ++s;
    char *end=s+strlen(s);
    while (end>s && ascii_space(end[-1])) --end;
    *end=0;
    return s;
}

static char *split(char **s, char delim)
{
    char *start=*s, *end=strchr(start,delim);
    if (end) *end++=0;
    *s=end ? end : start+strlen(start);
    return trim(start);
}

static int clamp(int value,int low,int high)
{
    return value<low ? low : value>high ? high : value;
}

int css_length(int n, int px, int area)
{
    if (n==UNSET || n==AUTO) return 0;
    if (n<=-REL || n>=REL) return (n<0 ? n+REL : n-REL)*area/1000;
    return n*px/100;
}

int css_pixels(CssDim dim,int px,int area)
{
    return dim.em*px/100+dim.pc*area/1000;
}

// Parse finite decimals directly. Limit lengths before doing arithmetic,
// including on 32-bit targets without a hardware floating-point parser.
static int length(const char *s)
{
    if (!strcasecmp(s,"auto")) return AUTO;
    int sign=1, n=0;
    if (*s=='-' || *s=='+') sign=*s++=='-' ? -1 : 1;
    if (!ascii_digit(*s) && !(*s=='.' && ascii_digit(s[1]))) return UNSET;
    while (ascii_digit(*s)) n=clamp(n*10+*s++-'0',0,4096);
    n*=100;
    if (*s=='.') {
        ++s;
        int place=10;
        while (ascii_digit(*s)) {
            n+=place*(*s++-'0');
            place/=10;
        }
    }
    if (!strcmp(s,"%")) return sign*(REL+clamp(n/10,0,2000));
    if (!strcasecmp(s,"px")) n/=35;
    else if (!strcasecmp(s,"pt")) n/=26;
    else if (*s && strcasecmp(s,"em") && strcasecmp(s,"rem")) return UNSET;
    return sign*clamp(n,0,6000);
}

static void value(Css *c, int key, int n, bool important)
{
    if (n!=UNSET && c->values_n<MAX_VALUES)
        c->values[c->values_n++]=(Value){n,key,important};
}

static int color(const char *s)
{
    if (!strcasecmp(s,"white")) return RD_LINE_WHITE;
    if (!strcasecmp(s,"gray") || !strcasecmp(s,"grey")) return RD_LINE_DIM;
    if (*s!='#' || (strlen(s)!=4 && strlen(s)!=7)) return 0;
    char *end;
    unsigned n=strtoul(s+1,&end,16);
    if (*end) return 0;
    if (strlen(s)==4) n=((n&0xf00)<<8 | (n&0xf0)<<4 | (n&15))*17;
    unsigned luminance=((n>>16)*3+((n>>8)&255)*6+(n&255))/10;
    return luminance>=174 ? RD_LINE_WHITE : luminance>=88 ? RD_LINE_DIM : 0;
}

static void property(Css *c,int entry,char *key,char *v,bool important)
{
    static const char *const props[]={
        "font-size","text-align","text-indent","line-height","font-weight","font-style",
        "color","text-decoration","display","float","margin-top","margin-right",
        "margin-bottom","margin-left","padding-top","padding-right","padding-bottom",
        "padding-left","width","height","background-image","background-size"
    };
    if (!strcasecmp(key,"margin") || !strcasecmp(key,"padding")) {
        int sides[4], n=0;
        while (*v && n<4) {
            char *start=v;
            while (*v && !ascii_space(*v)) ++v;
            if (*v) *v++=0;
            while (ascii_space(*v)) ++v;
            sides[n++]=length(start);
        }
        if (!n || *v) return;
        if (n<2) sides[1]=sides[0];
        if (n<3) sides[2]=sides[0];
        if (n<4) sides[3]=sides[1];
        for (int i=0;i<4;++i) value(c,(*key=='m' || *key=='M' ? MT : PT)+i,sides[i],important);
        return;
    }
    if (!strcasecmp(key,"page-break-before") || !strcasecmp(key,"break-before")) {
        value(c,BREAK,!strcasecmp(v,"always") || !strcasecmp(v,"page"),important);
        return;
    }
    int k=0;
    while (k<=BG_W && strcasecmp(key,props[k])) ++k;
    if (k>BG_W) return;
    int n=UNSET;
    switch (k) {
    case ALIGN:
        n=!strcasecmp(v,"center") ? CSS_CENTER : !strcasecmp(v,"right") || !strcasecmp(v,"end")
            ? CSS_RIGHT : !strcasecmp(v,"justify") ? CSS_JUSTIFY : CSS_LEFT;
        break;
    case WEIGHT: n=!strcasecmp(v,"bold") || (*v>='6' && *v<='9'); break;
    case ITALIC: n=!strcasecmp(v,"italic") || !strcasecmp(v,"oblique"); break;
    case UNDERLINE: n=!strcasecmp(v,"underline"); break;
    case COLOR: n=color(v); break;
    case DISPLAY: n=!strcasecmp(v,"none") ? -1 : !strcasecmp(v,"block"); break;
    case FLOAT: n=!strcasecmp(v,"left") ? 1 : !strcasecmp(v,"right") ? 2 : 0; break;
    case BACK: {
        if (strncasecmp(v,"url(",4) || v[strlen(v)-1]!=')') return;
        v[strlen(v)-1]=0;
        char *ref=trim(v+4);
        if (*ref=='"' || *ref==39) {
            char *last=ref+strlen(ref)-1;
            if (last==ref || *last!=*ref) return;
            *last=0;
            ++ref;
        }
        if (*ref && strlen(ref)<512) n=c->url(c->context,entry,ref);
        break;
    }
    case BG_W: {
        if (!strcasecmp(v,"cover")) n=REL+1000;
        else n=length(split(&v,' '));
        value(c,BG_H,*v ? length(trim(v)) : n,important);
        break;
    }
    default: n=length(v);
    }
    value(c,k,n,important);
}

static void declarations(Css *c,int entry,char *s)
{
    while (*s && c->values_n<MAX_VALUES) {
        char *decl=split(&s,';');
        char *key=split(&decl,':');
        char *priority=strchr(decl,'!');
        bool important=false;
        if (priority) {
            *priority++=0;
            important=!strcasecmp(trim(priority),"important");
        }
        if (*key && *decl) property(c,entry,key,trim(decl),important);
    }
}

Css *css_create(CssUrl resolve, void *context)
{
    Css *c=calloc(1,sizeof(*c));
    if (c) {
        c->url=resolve;
        c->context=context;
        memset(&c->index,-1,sizeof(c->index));
        c->keep_index=c->index;
    }
    return c;
}

void css_begin(Css *c)
{
    if (!c) return;
    while (c->count>c->external) free(c->sheets[--c->count].source);
    c->rules_n=c->keep_rules;
    c->values_n=c->keep_values;
    c->index=c->keep_index;
    c->order=c->depth=c->overflow=0;
    c->pending=(CssDim){0};
    for (int i=0;i<c->count;++i) c->sheets[i].order=0;
}

void css_free(Css *c)
{
    if (c) for (int i=0;i<c->count;++i) free(c->sheets[i].source);
    free(c);
}

bool css_sheet(Css *c,int entry,char *owned,bool local)
{
    if (!c || c->count==MAX_SHEETS || c->rules_n==MAX_RULES) return false;
    int sheet=c->count++;
    c->sheets[sheet]=(Sheet){entry,local ? ++c->order : 0,owned};
    char *s=owned;
    while (*s && c->rules_n<MAX_RULES) {
        char *selectors=split(&s,'{');
        if (!*s) break;
        char *decl=split(&s,'}');
        if (*selectors=='@' || strchr(decl,'{')) continue;
        int first=c->values_n;
        declarations(c,entry,decl);
        if (first==c->values_n) continue;
        while (*selectors && c->rules_n<MAX_RULES) {
            char *selector=split(&selectors,',');
            size_t slen=strlen(selector);
            if (!slen || slen>96 || strpbrk(selector,":+~[]()")) continue;
            int weight=1;
            for (char *p=selector;*p;++p) {
                if (*p=='#') weight+=256;
                else if (*p=='.') weight+=16;
                else if (ascii_alpha(*p) && (p==selector || ascii_space(p[-1]))) ++weight;
            }
            int idx=c->rules_n++;
            c->rules[idx]=(Rule){selector,(uint16_t)first,(uint16_t)c->values_n,(uint16_t)weight,(uint16_t)sheet,(uint8_t)slen,-1};
            index_rule(c,idx);
        }
    }
    if (!local) {
        c->external=c->count;
        c->keep_rules=c->rules_n;
        c->keep_values=c->values_n;
        c->keep_index=c->index;
    }
    return true;
}

void css_link(Css *c,int entry)
{
    if (!c || c->order>=MAX_SHEETS) return;
    for (int i=0;i<c->external;++i) if (c->sheets[i].entry==entry) c->sheets[i].order=++c->order;
}

static bool member(const char *classes,const char *word,size_t length)
{
    while (*classes) {
        while (ascii_space(*classes)) ++classes;
        const char *start=classes;
        while (*classes && !ascii_space(*classes)) ++classes;
        if ((size_t)(classes-start)==length && !memcmp(start,word,length)) return true;
    }
    return false;
}

static bool compound(const Element *e,const char *s,const char *end)
{
    while (s<end) {
        int token=*s=='#' || *s=='.' ? *s++ : 0;
        const char *begin=s;
        while (s<end && *s!='#' && *s!='.') ++s;
        size_t n=s-begin;
        if (!n) return false;
        if (token=='.') {
            if (!member(e->classes,begin,n)) return false;
        } else if (token=='#') {
            if (e->id_len!=n || memcmp(e->id,begin,n)) return false;
        } else if (!(n==1 && *begin=='*') && (e->tag_len!=n || strncasecmp(e->tag,begin,n)))
            return false;
    }
    return true;
}

static bool matches(const Css *c,const char *s,size_t slen)
{
    int i=c->depth-1;
    const char *end=s+slen;
    bool direct=true;
    while (end>s) {
        const char *start=end;
        while (start>s && !ascii_space(start[-1]) && start[-1]!='>') --start;
        if (start==end) return false;
        while (i>=0 && !compound(c->stack+i,start,end)) {
            if (direct) return false;
            --i;
        }
        if (i--<0) return false;
        end=start;
        while (end>s && ascii_space(end[-1])) --end;
        direct=end>s && end[-1]=='>';
        if (direct) --end;
        while (end>s && ascii_space(end[-1])) --end;
    }
    return true;
}

static void cascade(const Css *c,int first,int end,int rank,int *values,int *scores)
{
    for (int i=first;i<end;++i) {
        const Value *v=c->values+i;
        int score=rank+(v->important ? 1<<29 : 0);
        if (score>=scores[v->key]) {
            scores[v->key]=score;
            values[v->key]=v->value;
        }
    }
}

static void apply(CssDim *d,int n,int scale)
{
    if (n==AUTO || n==UNSET) return;
    if (n>=REL || n<=-REL)
        d->pc=clamp(d->pc+css_length(n,scale,1000),-2000,2000);
    else d->em=clamp(d->em+css_length(n,scale,1000),-6000,6000);
}

static bool block_tag(const char *tag)
{
    return !strcmp(tag,"body") || !strcmp(tag,"html") || !strcmp(tag,"p") ||
        !strcmp(tag,"div") || !strcmp(tag,"li") || !strcmp(tag,"blockquote") ||
        !strcmp(tag,"section") || !strcmp(tag,"article") || !strcmp(tag,"hr") ||
        (tag[0]=='h' && tag[1]>='1' && tag[1]<='6' && !tag[2]);
}

bool css_hidden(const Css *c)
{
    return c && c->depth && c->stack[c->depth-1].hidden;
}

static void flag(uint8_t *flags,int mask,int value)
{
    if (value==UNSET) return;
    if (value) *flags|=mask;
    else *flags&=~mask;
}

static void match_bucket(const Css *c,int16_t head,int *values,int *scores)
{
    for (int i=head;i>=0;i=c->rules[i].next) {
        const Rule *r=c->rules+i;
        int order=c->sheets[r->sheet].order;
        if (order && matches(c,r->selector,r->len))
            cascade(c,r->first,r->end,r->specificity*8192+order*MAX_RULES+i,values,scores);
    }
}

bool css_push(Css *c,int entry,const char *tag,const char *classes,const char *id,char *style)
{
    if (!c) return false;
    if (c->depth==MAX_DEPTH) {
        ++c->overflow;
        return false;
    }
    Element *parent=c->depth ? c->stack+c->depth-1 : NULL;
    Element *e=c->stack+c->depth++;
    e->back=-1;
    e->bottom=(CssDim){0};
    rd_copy(e->tag,sizeof(e->tag),tag);
    rd_copy(e->classes,sizeof(e->classes),classes);
    rd_copy(e->id,sizeof(e->id),id);
    e->tag_len=(uint8_t)strlen(e->tag);
    e->id_len=(uint8_t)strlen(e->id);
    int values[NPROP], scores[NPROP]={0};
    for (int i=0;i<NPROP;++i) values[i]=UNSET;
    match_bucket(c,c->index.any,values,scores);
    if (e->tag_len)
        match_bucket(c,c->index.tag[hash_bytes(e->tag,e->tag_len,true)&(CSS_BUCKETS-1)],values,scores);
    if (e->id_len)
        match_bucket(c,c->index.id[hash_bytes(e->id,e->id_len,false)&(CSS_BUCKETS-1)],values,scores);
    for (const char *cls=e->classes;*cls;) {
        while (ascii_space(*cls)) ++cls;
        const char *start=cls;
        while (*cls && !ascii_space(*cls)) ++cls;
        if (cls>start)
            match_bucket(c,c->index.cls[hash_bytes(start,(size_t)(cls-start),false)&(CSS_BUCKETS-1)],values,scores);
    }
    if (*style) {
        int old=c->values_n;
        declarations(c,entry,style);
        cascade(c,old,c->values_n,1<<28,values,scores);
        c->values_n=old;
    }
    e->hidden=(parent && parent->hidden) || values[DISPLAY]==-1;
    if (e->hidden) return false;
    e->block=values[DISPLAY]==UNSET ? block_tag(tag) : values[DISPLAY]==1;
    CssStyle *s=&e->style;
    *s=parent ? parent->style : (CssStyle){.scale=100,.indent=UNSET};
    if (e->block) {
        s->mode=CSS_FLOW;
        s->width=s->height=s->bg_w=s->bg_h=0;
    }
    if (values[SIZE]!=UNSET)
        s->scale=clamp(css_length(values[SIZE],s->scale,s->scale),50,240);
    if (values[LEADING]!=UNSET)
        s->leading=clamp(css_length(values[LEADING],100,100),100,300);
    if (values[INDENT]!=UNSET) s->indent=values[INDENT];
    if (values[ALIGN]!=UNSET) s->align=values[ALIGN];
    if (values[WIDTH]>0) s->width=values[WIDTH];
    if (values[HEIGHT]>0) s->height=values[HEIGHT];
    if (values[BG_W]>0) s->bg_w=values[BG_W];
    if (values[BG_H]>0) s->bg_h=values[BG_H];
    if (values[COLOR]!=UNSET) s->flags=(s->flags&~(RD_LINE_WHITE|RD_LINE_DIM))|values[COLOR];
    flag(&s->flags,RD_LINE_BOLD,values[WEIGHT]);
    flag(&s->flags,RD_LINE_ITALIC,values[ITALIC]);
    flag(&s->flags,RD_LINE_UNDERLINE,values[UNDERLINE]);
    if (!strcmp(tag,"hr")) s->mode|=CSS_RULE;
    if (values[BREAK]==1) s->mode|=CSS_BREAK;
    if (values[FLOAT]>0) s->mode|=CSS_FLOAT;
    if (values[FLOAT]==2 || (values[ML]==AUTO && values[MR]!=AUTO)) s->mode|=CSS_END;
    if (values[ML]==AUTO && values[MR]==AUTO) s->mode|=CSS_AUTO;
    if (values[BACK]>=0) e->back=values[BACK];
    if (e->block || !strcmp(tag,"img")) {
        apply(&s->left,values[ML],s->scale);
        apply(&s->left,values[PL],s->scale);
        apply(&s->right,values[MR],s->scale);
        apply(&s->right,values[PR],s->scale);
        if (!strcmp(tag,"h1") && values[MT]==UNSET) apply(&c->pending,67,s->scale);
        apply(&c->pending,values[MT],s->scale);
        apply(&c->pending,values[PT],s->scale);
        apply(&e->bottom,values[MB],s->scale);
        apply(&e->bottom,values[PB],s->scale);
        if (!strcmp(tag,"p") && values[MB]==UNSET && !(s->mode&CSS_FLOAT))
            apply(&e->bottom,100,s->scale);
    }
    return e->block;
}

bool css_pop(Css *c,const char *tag)
{
    if (!c) return false;
    if (c->overflow) {
        --c->overflow;
        return false;
    }
    int depth=c->depth;
    while (depth>0 && strcmp(c->stack[depth-1].tag,tag)) --depth;
    if (!depth) return false;
    c->depth=depth-1;
    const Element *e=c->stack+c->depth;
    if (e->style.mode&CSS_FLOAT) c->pending=(CssDim){0};
    else {
        c->pending.em=clamp(c->pending.em+e->bottom.em,-6000,6000);
        c->pending.pc=clamp(c->pending.pc+e->bottom.pc,-2000,2000);
    }
    return e->block;
}

int css_record(Css *c,rd_book_t *b,uint32_t at,int *back,int *page)
{
    CssStyle style={0};
    if (c && c->depth) {
        style=c->stack[c->depth-1].style;
        style.before=c->pending;
        c->pending=(CssDim){0};
        for (int i=0;i<c->depth;++i) {
            Element *e=&c->stack[i];
            if (e->back<0) continue;
            if (!strcmp(e->tag,"body") || !strcmp(e->tag,"html")) *page=e->back;
            else {
                *back=e->back;
                style.bg_w=css_length(e->style.bg_w,e->style.scale,0);
                style.bg_h=css_length(e->style.bg_h,e->style.scale,0);
            }
            e->back=-1;
        }
    }
    if (b->block_count && !memcmp(&style,&b->blocks[b->block_count-1].css,sizeof(style))) return RD_OK;
    if (!b->block_count && !style.scale) return RD_OK;
    // At the cap, reset to plain text once instead of leaking the last
    // title, color or alignment into the rest of a large document.
    if (b->block_count==RD_BLOCKS-1) style=(CssStyle){0};
    if (b->block_count==b->block_cap) {
        if (b->block_cap==RD_BLOCKS) return RD_OK;
        unsigned cap=b->block_cap ? 2*b->block_cap : 16;
        struct RdBlock *next=realloc(b->blocks,cap*sizeof(*next));
        if (!next) return RD_MEMORY;
        b->blocks=next;
        b->block_cap=cap;
    }
    b->blocks[b->block_count++]=(struct RdBlock){at,style};
    return RD_OK;
}
