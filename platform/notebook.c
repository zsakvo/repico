#include "notebook.h"
#include "../ui/view.h"
#include <stdio.h>
#include <strings.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

static int entry(Device *d,unsigned id,Excerpt *note,bool writing)
{
    char name[32],base[RD_PATH];
    snprintf(name,sizeof name,"excerpt-%06u",id);
    if (!path_join(base,d->sources.cache,name)) return RD_RANGE;
    if (writing) return rd_record_save(base,note,sizeof(*note),1);
    uint32_t gen;
    if (rd_record_load(base,note,sizeof(*note),&gen) || !gen) return RD_IO;
    note->text[sizeof note->text-1]=note->title[sizeof note->title-1]=0;
    return RD_OK;
}

int notebook_read(Device *d,unsigned index,Excerpt *out,unsigned *count)
{
    char base[RD_PATH];
    uint32_t generation;
    *count=0;
    if (!path_join(base,d->sources.cache,"excerpts") ||
        rd_record_load(base,count,sizeof(*count),&generation) || *count>20000) return RD_IO;
    if (!out) return RD_OK;
    return index<*count ? entry(d,*count-index,out,false) : RD_END;
}

int notebook_append(Device *d,const char *text)
{
    char base[RD_PATH];
    const RdPage *p=d->model.page;
    unsigned id=0;
    uint32_t gen;
    if (!p || !text || !*text || strlen(text)>=sizeof(((Excerpt *)0)->text)) return RD_RANGE;
    if (!path_join(base,d->sources.cache,"excerpts") ||
        rd_record_load(base,&id,sizeof(id),&gen)) return RD_IO;
    if (id>=20000) return RD_LIMIT;
    Excerpt note={.chapter=p->chapter_index,.offset=p->chapter_offset,.day=d->prefs.week+d->model.weekday};
    strcpy(note.text,text);
    snprintf(note.title,sizeof note.title,"%s",p->book_title[0]?p->book_title:p->title);
    int err=entry(d,++id,&note,true);
    return err ? err : rd_record_save(base,&id,sizeof(id),gen+1);
}

static uint32_t big(const unsigned char *p)
{
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static FILE *regular(const char *path,long limit)
{
    struct stat st;
#ifdef ESP_PLATFORM
    if (stat(path,&st)) return NULL;
#else
    if (lstat(path,&st)) return NULL;
#endif
    if (!S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>limit) return NULL;
    return fopen(path,"rb");
}

// StarDict 32-bit, plain UTF-8. Read a bounded index with buffered I/O.
// No HTML, shell commands or resource references are interpreted.
static int lookup(char path[RD_PATH],const char *word,char *out,size_t cap)
{
    FILE *f=regular(path,8192);
    if (!f) return RD_IO;
    bool plain=false,allowed=true;
    char line[256];
    while (fgets(line,sizeof line,f)) {
        line[strcspn(line,"\r\n")]=0;
        if (!strncmp(line,"sametypesequence=",17)) plain=!strcmp(line+17,"m");
        if (!strcmp(line,"idxoffsetbits=64")) allowed=false;
    }
    fclose(f);
    if (!plain || !allowed) return RD_FORMAT;
    char *ext=strrchr(path,'.');
    strcpy(ext,".idx");
    f=regular(path,8*1024*1024);
    if (!f) return RD_IO;
    int rc=RD_END;
    unsigned char pair[8];
    while (1) {
        size_t len=0;
        int b;
        while ((b=fgetc(f))>0 && len<sizeof line-1) line[len++]=(char)b;
        if (b<0 && !len && !ferror(f)) break;
        if (b || !len || fread(pair,1,8,f)!=8) { rc=RD_FORMAT; break; }
        line[len]=0;
        int cmp=strcasecmp(line,word);
        if (cmp>0) break;
        if (!cmp) { rc=RD_OK; break; }
    }
    fclose(f);
    if (rc) return rc;
    strcpy(ext,".dict");
    f=regular(path,512*1024*1024);
    if (!f) return RD_IO;
    size_t n=big(pair+4);
    if (n>=cap) n=cap-1;
    uint32_t start=big(pair);
    if (!n || start>512*1024*1024 || fseek(f,start,SEEK_SET) || fread(out,1,n,f)!=n) rc=RD_FORMAT;
    fclose(f);
    if (!rc) {
        out[n]=0;
        for (size_t i=0;i<n;i++) if ((unsigned char)out[i]<32) out[i]=' ';
        if (n==cap-1) {
            while (n && ((unsigned char)out[n-1]&192)==128) --n;
            if (n && (unsigned char)out[n-1]>=192) out[n-1]=0;
        }
    }
    return rc;
}

int dictionary_query(Device *d,const char *word,char *out,size_t size)
{
    char dir[RD_PATH],path[RD_PATH];
    if (!word || !*word || strlen(word)>128 || size<8 || !path_join(dir,d->sources.sd,"dict")) return RD_RANGE;
#ifndef ESP_PLATFORM
    struct stat st;
    if (lstat(dir,&st) || !S_ISDIR(st.st_mode)) return RD_IO;
#endif
    DIR *folder=opendir(dir);
    if (!folder) return RD_IO;
    struct dirent *e;
    int rc=RD_IO;
    unsigned tried=0;
    while (tried<4 && (e=readdir(folder))) {
        const char *ext=strrchr(e->d_name,'.');
        if (!ext || strcmp(ext,".ifo") || *e->d_name=='.' ||
            !path_join(path,dir,e->d_name) || strlen(path)+1>=sizeof path) continue;
        ++tried;
        int result=lookup(path,word,out,size);
        if (!result) {rc=RD_OK; break;}
        if (rc!=RD_END) rc=result;
    }
    closedir(folder);
    return rc;
}

int standby_set(Device *d,unsigned mode)
{
    if (mode>2 || !*d->prefs_path) return RD_RANGE;
    Preferences *p=&d->prefs;
    unsigned old=p->standby;
    p->standby=mode;
    int err=rd_record_save(d->prefs_path,p,sizeof *p,d->generation+1);
    if (err) p->standby=old;
    else ++d->generation;
    return err;
}

bool standby_draw(Device *d,const UiCanvas *canvas)
{
    const SharedModel *m=&d->model;
    int mode=d->prefs.standby;
    if (m->pin_set || mode<1 || mode>2 || !m->year) return false;
    View v={.u=&d->ui,.m=m,.c=canvas};
    d->ui.visible=false;
    fill(&v,0,0,W,H,15);
    char date[64];
    snprintf(date,sizeof date,"%d 年  %02d 月",m->year,m->month);
    label(&v,50,112,584,36,C,date);
    snprintf(date,sizeof date,"%02d",m->day);
    label(&v,20,196,644,220,C|UI_CLOCK,date);
    label(&v,40,462,604,30,C|M,m->lunar);
    fill(&v,62,564,560,2,10);
    int first=(m->weekday-(m->day-1)%7+7)%7;
    int days=31;
    if (m->month==2) days=28+(m->year%4==0 && (m->year%100!=0 || m->year%400==0));
    else if (m->month==4||m->month==6||m->month==9||m->month==11) days=30;
    for (int i=0;i<7;i++) {
        int x=62+80*i;
        label(&v,x,612,80,26,C|M,((const char*[]){"一","二","三","四","五","六","日"})[i]);
        if (mode==2) {
            int h=1+min_i(236,m->week_mins[i]*4);
            round_box(&v,x+22,950-h,36,h,min_i(12,h/2),i==m->weekday?0:8);
            snprintf(date,sizeof date,"%d",m->week_mins[i]);
            label(&v,x,975,80,24,C,date);
        }
    }
    if (mode==1) {
        for (int i=1;i<=days;i++) {
            int k=i-1+first,x=62+(k%7)*80,y=678+k/7*65;
            if (i==m->day) outline(&v,x+11,y-13,58,58,29,0);
            snprintf(date,sizeof date,"%d",i);
            label(&v,x,y,80,28,C,date);
        }
    } else label(&v,40,1070,604,26,C|M,"本周阅读  ·  分钟");
    icon(&v,342,1158,30,"lock");
    return true;
}
