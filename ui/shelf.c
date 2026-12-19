#include "view.h"

#include "read_pico_search.h"

static bool before(const SharedBook *b, int a, int c, bool by_name) {
    if (!by_name && b[a].timestamp!=b[c].timestamp)
        return b[a].timestamp>b[c].timestamp;
    int cmp=strcmp(str(b[a].title),str(b[c].title));
    return cmp<0 || (!cmp && a<c);
}

static size_t parent_length(const SharedBook *b) {
    const char *path=str(b->path), *last=strrchr(path,'/');
    return last ? (size_t)(last-path) : 0;
}

static int folder_order(const SharedBook *a, const SharedBook *b) {
    if (a->internal!=b->internal) return a->internal ? 1 : -1;
    int n=(int)parent_length(a), m=(int)parent_length(b);
    int cmp=memcmp(str(a->path),str(b->path),(size_t)min_i(n,m));
    return cmp ? cmp : n-m;
}

static void folder_name(const SharedBook *b, char text[RD_PATH]) {
    const char *path=str(b->path);
    size_t n=parent_length(b);
    if (n>=RD_PATH) n=0;
    size_t pos=n;
    while (pos && path[pos-1]!='/') pos--;
    if (pos==n || !pos || pos==1) strcpy(text,"未分类");
    else {
        memcpy(text,path+pos,n-pos);
        text[n-pos]=0;
    }
}

static const SharedBook *chosen_folder(View *v) {
    Ui *u=v->u;
    return u->folder_revision==v->m->catalog_revision && u->folder>0 &&
        u->folder<=v->m->book_count ? &v->m->books[u->folder-1] : NULL;
}

// Stable order with a catalog index as the final tie-breaker.
static int collect(View *v) {
    Ui *u=v->u;
    const SharedBook *books=v->m->books;
    const SharedBook *folder=chosen_folder(v);
    int n=0;
    for (int i=0;i<v->m->book_count && i<UI_MAX_BOOKS;i++) {
        const SharedBook *b=books+i;
        if (b->hidden || (folder && folder_order(folder,b))) continue;
        if (u->source && u->source!=1+(int)b->internal) continue;
        if (u->route==UI_SEARCH) {
            if (!read_pico_search_match(b->title,u->query) &&
                !read_pico_search_match(b->author,u->query)) continue;
        } else if ((!u->tab && (!b->timestamp || b->finished)) ||
                   (u->tab==1 && (b->timestamp || b->finished))) continue;
        u->order[n++]=(uint16_t)i;
    }
    for (int gap=n/2;gap>0;gap/=2) {
        for (int i=gap;i<n;i++) {
            int j=i, value=u->order[i];
            while (j>=gap && before(books,value,u->order[j-gap],u->by_name)) {
                u->order[j]=u->order[j-gap];
                j-=gap;
            }
            u->order[j]=(uint16_t)value;
        }
    }
    return n;
}

// Opening an unread book can remove the only item on the last page.
void restore_shelf_page(View *v) {
    Ui *u=v->u;
    if (u->page<=0) return;
    int count=collect(v);
    u->page=min_i(u->page,pages(count,u->rows ? 5 : 9)-1);
}

static void book_cell(View *v, int num, int idx) {
    Ui *u=v->u;
    const SharedBook *b=&v->m->books[idx];
    int x=u->rows ? 40 : 22+(num%3)*214;
    int y=u->rows ? 337+num*156 : 337+(num/3)*260;
    if (v->c && u->panel!=UI_QUICK && y>=panel_top(u->panel)+44) return; // Hidden below the rounded sheet.
    char progress_text[24];
    if (b->finished) strcpy(progress_text,"已读");
    else if (!b->timestamp) strcpy(progress_text,"未读");
    else snprintf(progress_text,sizeof progress_text,"%d%%",bound(b->permille,0,1000)/10);
    if (u->rows) {
        cover(v,x,y+12,94,132,b);
        label(v,162,y+17,u->selecting ? 412 : 475,32,0,b->title);
        label(v,162,y+64,u->selecting ? 412 : 475,26,M,b->author);
        label(v,162,y+114,420,26,0,progress_text);
    } else {
        cover(v,x+33,y+8,146,198,b);
        int progress_width=measure(v,22,M,progress_text)+2;
        int title_width=min_i(192-progress_width,measure(v,26,0,b->title)+2);
        int start=x+(212-progress_width-title_width-8)/2;
        label(v,start,y+219,title_width,26,0,b->title);
        label(v,start+title_width+8,y+222,progress_width,22,M|R,progress_text);
    }
    int width=u->rows ? 604 : 212, height=u->rows ? 156 : 260;
    if (u->selecting) {
        checkbox(v,u->rows ? 614 : x+178,y+(u->rows ? 78 : 28),ui_marked(u,idx));
        if (tap(v,x,y,width,height)) {
            toggle_selection(u,idx);
            damage(v,75);
        }
    } else if (hold(v,x,y,width,height)) {
        u->selected=idx;
        u->cover_revision=v->m->catalog_revision;
        panel(v,UI_DETAILS);
    } else if (tap(v,x,y,width,height)) emit(v,ACT_OPEN_BOOK,idx,0);
}

static void search(View *v, int n) {
    Ui *u=v->u;
    char t[24];
    status(v,false);
    round_box(v,40,92,496,78,39,14);
    icon(v,80,131,28,"search");
    label(v,110,115,394,30,0,u->query);
    label(v,548,115,107,28,C,"取消");
    if (tap(v,542,85,125,90)) {
        back(v);
        return;
    }
    for (int i=0;i<5 && u->page*5+i<n;i++) {
        int y=210+96*i, idx=u->order[u->page*5+i];
        label(v,40,y+32,550,28,0,v->m->books[idx].title);
        icon(v,626,y+47,22,"chevron_right");
        fill(v,40,y+95,604,1,13);
        if (tap(v,40,y,604,96)) {
            emit(v,ACT_OPEN_BOOK,idx,0);
            return;
        }
    }
    snprintf(t,sizeof t,"%d 本图书",n);
    label(v,140,737,404,27,C,t);
    if (u->page>0) icon(v,82,751,23,"chevron_left");
    if (u->page+1<pages(n,5)) icon(v,602,751,23,"chevron_right");
    int step=tap(v,36,705,612,92) ? (v->e.x<342 ? -1 : 1) : direction(v);
    flip(v,&u->page,step,pages(n,5),210);
    fill(v,0,820,W,H-820,14);
    static const char *const keys[]={"QWERTYUIOP","ASDFGHJKL","ZXCVBNM<"};
    for (int row=0;row<3;row++) {
        for (int i=0;keys[row][i];i++) {
            int x=14+66*i+33*row, y=855+106*row;
            char key[2]={keys[row][i],0};
            outline(v,x,y,58,94,10,12);
            label(v,x,y+31,58,29,C,key[0]=='<' ? "←" : key);
            if (!tap(v,x-4,y-6,66,106)) continue;
            size_t len=strlen(u->query);
            if (key[0]=='<') {
                if (len) u->query[len-1]=0;
            } else if (len+1<sizeof u->query) {
                u->query[len]=(char)(key[0]+32);
                u->query[len+1]=0;
            }
            u->page=0;
            u->shown_count=-1;
            damage(v,92);
            return;
        }
    }
}

void shelf(View *v) {
    Ui *u=v->u;
    int n=u->shown_count;
    if (u->selecting && u->cover_revision!=v->m->catalog_revision) {
        ui_clear_selection(u);
        damage(v,0);
        if (!v->c) return;
    }
    bool stale=false;
    if (v->c || n<0) {
        n=collect(v);
        if (v->c) {
            u->shown_count=n;
            u->shown_total=v->m->book_count;
            u->shown_revision=v->m->catalog_revision;
        }
    } else if (u->shown_revision!=v->m->catalog_revision || u->shown_total!=v->m->book_count) {
        // The shelf toolbar and search keyboard do not depend on book indices.
        stale=true;
        damage(v,0);
    }
    if (u->route==UI_SEARCH) {
        search(v,stale ? 0 : n);
        return;
    }
    static const char *const filters[]={"在读","未读","全部"};
    int per=u->rows ? 5 : 9;
    int count=pages(n,per);
    int page=bound(u->page,0,count-1);
    if (v->c) u->page=page;
    char t[30];
    status(v,false);
    int single=-1;
    int selected=u->selecting ? selected_count(u,v->m->book_count,&single) : 0;
    label(v,40,96,96,42,0,u->selecting ? "已选" : "书架");
    snprintf(t,sizeof t,"%d",u->selecting ? selected : n);
    label(v,144,108,122,28,M,t);
    if (u->selecting) {
        label(v,540,102,104,29,R,"完成");
        if (count>1) {
            snprintf(t,sizeof t,"%d / %d",page+1,count);
            label(v,276,104,152,27,C,t);
            if (page>0) icon(v,249,117,25,"chevron_left");
            if (page+1<count) icon(v,455,117,25,"chevron_right");
            if (tap(v,211,75,278,83)) {
                flip(v,&u->page,v->e.x<350 ? -1 : 1,count,75);
                return;
            }
        }
    } else {
        outline(v,580,85,64,64,32,11);
        icon(v,612,117,29,"search");
    }
    int which=tabs(v,40,173,604,3,filters,u->tab);
    label(v,40,274,224,27,M,u->by_name ? "按书名" : "最近阅读");
    for (int i=0;i<7;i++) {
        int x=u->by_name ? 141 : 168;
        fill(v,x-6+i,284+i,2,2,5);
        fill(v,x+6-i,284+i,2,2,5);
    }
    const SharedBook *folder=chosen_folder(v);
    if (folder) {
        char text[RD_PATH];
        folder_name(folder,text);
        label(v,201,274,259,27,M,text);
    } else if (u->source) label(v,292,275,142,25,M|R,u->source==1 ? "TF 卡" : "内置");
    layout_switch(v,260,u->rows);
    if (tap(v,550,72,120,90)) {
        if (u->selecting) back(v);
        else push(v,UI_SEARCH);
        return;
    }
    if (which>=0) {
        if (u->tab!=which) {
            u->tab=which;
            u->page=0;
            u->shown_count=-1;
            if (u->selecting) memset(u->selection,0,sizeof u->selection);
            damage(v,86);
        }
        return;
    }
    if (folder && !u->selecting && tap(v,190,253,280,72)) {
        panel(v,UI_FOLDERS);
        return;
    }
    if (tap(v,30,253,406,72)) {
        panel(v,UI_ORDER);
        return;
    }
    if (tap(v,480,254,170,70)) {
        bool rows=v->e.x>=565;
        if (u->rows!=rows) {
            u->page=page*per/(rows ? 5 : 9);
            u->rows=rows;
            damage(v,253);
        }
        return;
    }
    if (stale) return;
    if (!n) {
        icon(v,342,580,58,"book");
        label(v,40,655,604,30,C|M,"暂无图书");
    }
    for (int i=0;i<per && page*per+i<n;i++)
        book_cell(v,i,u->order[page*per+i]);
    flip(v,&u->page,direction(v),count,u->selecting ? 75 : 329);
    if (u->selecting) {
        int first=page*per, end=min_i(first+per,n);
        bool all=first<end;
        for (int i=first;i<end;i++) all=all && ui_marked(u,u->order[i]);
        if (button(v,40,1126,140,all ? "取消本页" : "本页全选",false)) {
            for (int i=first;i<end;i++)
                if (ui_marked(u,u->order[i])==all) toggle_selection(u,u->order[i]);
            damage(v,75);
        }
        if (selected) {
            if (button(v,195,1126,140,"清进度",false)) panel(v,UI_BATCH_CLEAR);
            if (button(v,350,1126,140,"移出",false)) panel(v,UI_HIDE);
        } else {
            label(v,195,1148,140,27,M|C,"清进度");
            label(v,350,1148,140,27,M|C,"移出");
        }
        if (selected==1) {
            if (button(v,504,1126,140,"删除",false)) {
                u->selected=single;
                panel(v,UI_BOOK_TRASH);
            }
        } else label(v,504,1148,140,25,M|C,"仅限单本");
        return;
    }
    if (count>1) pager(v,40,&u->page,count);
    int x=count>1 ? 354 : 197;
    outline(v,x,1126,290,72,36,10);
    icon(v,x+57,1162,25,"plus");
    label(v,x+78,1148,128,25,0,"导入图书");
    fill(v,x+212,1148,2,28,12);
    icon(v,x+248,1162,24,"more");
    if (tap(v,x,1126,212,72)) push(v,UI_IMPORT);
    else if (tap(v,x+212,1126,78,72)) panel(v,UI_MANAGE);
}

// The modal owns all touches. Its rows can reuse the shelf index until dismissal.
static void shelf_groups(View *v) {
    Ui *u=v->u;
    const SharedBook *books=v->m->books;
    bool folders=u->panel==UI_FOLDERS;
    const SharedBook *active=chosen_folder(v);
    int count=0, visible=0;
    unsigned hash=v->m->catalog_revision;
    u->shown_count=-1;
    for (int i=0;i<v->m->book_count && i<UI_MAX_BOOKS;i++) {
        if (books[i].hidden==folders) continue;
        visible++;
        hash=hash*33u+(unsigned)i+1;
        int pos=count;
        if (folders) {
            // Catalog paths are sorted. Only nested paths can split a parent group.
            int lo=0;
            while (lo<pos) {
                int mid=(lo+pos)/2;
                if (folder_order(books+u->order[mid],books+i)<0) lo=mid+1;
                else pos=mid;
            }
            if (pos<count && !folder_order(books+u->order[pos],books+i)) continue;
            memmove(u->order+pos+1,u->order+pos,(size_t)(count-pos)*sizeof *u->order);
        }
        u->order[pos]=(uint16_t)i;
        count++;
    }
    if (!stable_list(v,hash)) return;
    sheet(v,folders ? "按文件夹筛选" : "已移出");
    if (!folders) label(v,40,720,604,26,M,count ? "点按图书重新上架，保留原来的阅读进度。" : "暂无已移出的图书");
    int total=count+folders, per=folders ? 4 : 3;
    int size=pages(total,per);
    u->sheet_page=bound(u->sheet_page,0,size-1);
    for (int i=0;i<per && u->sheet_page*per+i<total;i++) {
        int pos=u->sheet_page*per+i-folders;
        int idx=pos<0 ? -1 : u->order[pos];
        const SharedBook *b=idx<0 ? NULL : books+idx;
        int y=(folders ? 723 : 779)+i*94;
        char text[RD_PATH],value[40];
        if (folders) {
            int n=visible;
            if (b) {
                n=0;
                for (int j=0;j<v->m->book_count;j++)
                    if (!books[j].hidden && !folder_order(b,books+j)) n++;
                folder_name(b,text);
            }
            icon(v,59,y+47,31,b ? "files" : "book");
            label(v,97,y+30,358,29,0,b ? text : "全部文件夹");
            snprintf(value,sizeof value,"%d 本",n);
            if (b ? active && !folder_order(active,b) : !active) icon(v,625,y+47,28,"check");
        } else {
            label(v,40,y+30,418,29,0,b->title);
            snprintf(value,sizeof value,"%d%%",bound(b->permille,0,1000)/10);
            icon(v,625,y+47,28,"plus");
        }
        label(v,468,y+32,122,27,M|R,value);
        fill(v,40,y+93,604,1,13);
        if (!tap(v,40,y,604,94)) continue;
        if (folders) {
            u->folder=idx+1;
            u->folder_revision=v->m->catalog_revision;
            u->page=u->source=0;
            u->tab=2;
            panel(v,UI_CLOSED);
            damage(v,75);
        } else emit(v,ACT_SHELF,idx,1);
        return;
    }
    if (size>1) pager(v,40,&u->sheet_page,size);
    flip(v,&u->sheet_page,direction(v),size,716);
    if (button(v,size>1 ? 354 : 197,1126,290,"返回书架",false)) back(v);
}

void shelf_panel(View *v) {
    Ui *u=v->u;
    if (u->panel==UI_BATCH_CLEAR || u->panel==UI_BOOK_TRASH) {
        bool trash=u->panel==UI_BOOK_TRASH;
        int single;
        int count=selected_count(u,v->m->book_count,&single);
        bool valid=u->cover_revision==v->m->catalog_revision &&
            (trash ? count==1 && single==u->selected : count>0);
        char t[80];
        sheet(v,trash ? "移至回收站？" : "清除阅读进度？");
        if (trash && valid)
            lines(v,40,966,604,27,M,v->m->books[single].path);
        else {
            snprintf(t,sizeof t,"已选 %d 本图书，书签会保留。",count);
            label(v,40,970,604,27,M,t);
        }
        if (confirm_buttons(v,1092,valid ? (trash ? "确认移入" : "确认清除") : NULL)) {
            if (trash) emit(v,ACT_TRASH_BOOK,single,1);
            else if (count==1) emit(v,ACT_CLEAR_PROGRESS,single,1);
            else emit(v,ACT_BATCH_CLEAR,0,1);
            if (count==1) ui_clear_selection(u);
            panel(v,UI_CLOSED);
        }
    } else if (u->panel==UI_ORDER) {
        static const char *const options[]={"最近阅读","按书名","全部来源","TF 卡","内置"};
        sheet(v,"排序");
        label(v,40,824,316,25,M,"存储位置");
        for (int i=0;i<5;i++) {
            int y=588+i*96+(i>=2 ? 100 : 0);
            label(v,40,y+28,532,29,0,options[i]);
            if (i==u->by_name || i==u->source+2) icon(v,626,y+42,28,"check");
            fill(v,40,y+95,604,1,13);
            if (!tap(v,40,y,604,96)) continue;
            if (i<2) u->by_name=i;
            else if (u->source!=i-2) {
                u->source=i-2;
                u->folder=0;
                if (u->selecting) memset(u->selection,0,sizeof u->selection);
            }
            u->page=0;
            u->shown_count=-1;
            panel(v,UI_CLOSED);
            damage(v,90);
            return;
        }
    } else if (u->panel==UI_MANAGE) {
        sheet(v,"书架管理");
        char count[24];
        int hidden=0;
        for (int i=0;i<v->m->book_count;i++) hidden+=v->m->books[i].hidden;
        snprintf(count,sizeof count,"%d 本",hidden);
        item(v,785,"files","按文件夹筛选","");
        item(v,884,"check","批量管理","");
        item(v,983,"book","已移出",count);
        item(v,1082,"refresh","重新扫描","");
        if (tap(v,40,785,604,99)) panel(v,UI_FOLDERS);
        else if (tap(v,40,884,604,99)) {
            panel(v,UI_CLOSED);
            ui_clear_selection(u);
            u->selecting=true;
            u->cover_revision=v->m->catalog_revision;
            damage(v,75);
        } else if (tap(v,40,983,604,99)) panel(v,UI_HIDDEN);
        else if (tap(v,40,1082,604,99)) {
            panel(v,UI_CLOSED);
            emit(v,ACT_RESCAN,0,0);
        }
    } else if (u->panel==UI_FOLDERS || u->panel==UI_HIDDEN) {
        shelf_groups(v);
    } else if (u->panel==UI_HIDE) {
        char question[64];
        int count=selected_count(u,v->m->book_count,NULL);
        snprintf(question,sizeof question,"从书架移出 %d 本书？",count);
        sheet(v,question);
        lines(v,40,960,604,26,0,"保留原文件、进度和书签。可从书架管理的「已移出」中重新上架。");
        bool valid=count && u->cover_revision==v->m->catalog_revision;
        if (confirm_buttons(v,1100,valid ? "移出书架" : NULL)) {
            emit(v,ACT_SHELF,-1,1);
            panel(v,UI_CLOSED);
        }
    } else if (u->cover_revision==v->m->catalog_revision &&
               u->selected>=0 && u->selected<v->m->book_count) {
        const SharedBook *b=v->m->books+u->selected;
        if (u->panel==UI_CLEAR) {
            sheet(v,"清除阅读进度？");
            label(v,40,982,604,27,M,"书签会保留。");
            if (button(v,40,1092,290,"取消",false)) panel(v,UI_DETAILS);
            if (button(v,354,1092,290,"确认清除",true)) {
                emit(v,ACT_CLEAR_PROGRESS,u->selected,0);
                panel(v,UI_CLOSED);
            }
            return;
        }
        char t[48];
        sheet(v,"图书详情");
        label(v,350,594,190,28,R,"选择封面");
        if (tap(v,346,586,210,76) || tap(v,40,692,174,242)) {
            u->cover_book=u->selected;
            u->cover_sources=false;
            panel(v,UI_CLOSED);
            push(v,UI_COVERS);
            return;
        }
        cover(v,40,692,174,242,b);
        label(v,246,714,396,34,0,b->title);
        label(v,246,770,396,28,M,b->author);
        snprintf(t,sizeof t,"%s  ·  %s",book_type(b->path),b->internal ? "内置" : "TF 卡");
        label(v,246,820,396,27,M,t);
        snprintf(t,sizeof t,"已读 %d%%",b->permille/10);
        label(v,246,868,396,27,M,t);
        if (button(v,40,988,290,"清除进度",false)) panel(v,UI_CLEAR);
        else if (button(v,354,988,290,b->finished ? "恢复在读" : "标记已读",false)) {
            emit(v,ACT_FINISHED,u->selected,!b->finished);
            panel(v,UI_CLOSED);
        } else if (button(v,40,1092,604,"打开图书",true)) emit(v,ACT_OPEN_BOOK,u->selected,0);
    } else {
        sheet(v,"图书不可用");
        label(v,40,976,604,27,M,"请检查存储卡并重新扫描。");
    }
}
