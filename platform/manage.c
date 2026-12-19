#include "device.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#define lstat stat
#endif

typedef struct FileJob {
    int in, out, cursor, limit, succeeded, skipped, target;
    const char *source; // Catalog/clipboard entries are immutable during a job.
    struct stat snapshot;
    uint8_t selected[UI_MAX_BOOKS/8];
    uint64_t remaining;
    char temp[RD_PATH], destination[RD_PATH];
    SharedActionType action;
    bool cross_move;
    uint8_t buffer[8192];
} FileJob;

static const char *leaf(const char *path)
{
    const char *slash = strrchr(path,'/');
    return slash ? slash+1 : path;
}

static bool valid_name(const char *name)
{
    size_t n = strlen(name);
    if (!n || n>255 || *name=='.' || *name==' ' || name[n-1]=='.' || name[n-1]==' ' ||
        strpbrk(name,"/\\:\"?*<>|") || !strcasecmp(name,"System Volume Information")) return false;
    return clean_text(name,n+1);
}

static bool directory(const char *path, bool create)
{
    struct stat st;
    if (create && mkdir(path,0755) && errno!=EEXIST) return false;
    return !lstat(path,&st) && S_ISDIR(st.st_mode);
}

// Only public folders from the current catalog are addressable. Check each
// component again, including host symlinks and any externally replaced parent.
static const char *volume(const Sources *s, const char *dir)
{
    const char *roots[] = {s->sd,s->flash};
    for (int i=0; i<2; ++i) {
        const char *root = roots[i];
        size_t n = strlen(root);
        if (!n || strncmp(dir,root,n) || (dir[n] && dir[n]!='/')) continue;
        char path[RD_PATH];
        if (strlen(dir)>=RD_PATH || !directory(root,false)) break;
        strcpy(path,dir);
        while (path[n]) {
            char *part = path+n+1;
            n += 1 + strcspn(part,"/");
            char end = path[n];
            path[n] = 0;
            if (!valid_name(part) || !directory(path,false)) return NULL;
            path[n] = end;
        }
        return root;
    }
    return NULL;
}

static bool source_info(const Sources *s, const char *path, char dir[RD_PATH], struct stat *st)
{
    const char *base = leaf(path);
    if (base==path || !valid_name(base) || strlen(path)>=RD_PATH) return false;
    memcpy(dir,path,base-path-1);
    dir[base-path-1] = 0;
    return volume(s,dir) && !lstat(path,st) && S_ISREG(st->st_mode);
}

static bool trash_dir(const Sources *s, const char *dir, bool create, char out[RD_PATH])
{
    const char *root = volume(s,dir);
    if (!root) return false;
    const char *relative = dir+strlen(root);
    char cache[RD_PATH];
    if (!path_join(cache,root,".pico-next") || !directory(cache,create) ||
        !path_join(out,cache,"trash") || !directory(out,create)) return false;
    while (*relative) {
        size_t n = strcspn(++relative,"/");
        size_t pos = strlen(out);
        if (pos+n+2 > RD_PATH) return false;
        out[pos]='/';
        memcpy(out+pos+1,relative,n);
        out[pos+n+1]=0;
        if (!directory(out,create)) return false;
        relative += n;
    }
    return true;
}

static int absent(const char *path)
{
    struct stat st;
    if (!lstat(path,&st)) return RD_END;
    return errno == ENOENT ? RD_OK : RD_IO;
}

// IDF delegates to FatFs f_rename, which rejects an existing destination.
// On the host, link first so POSIX rename cannot replace a racing destination.
static int relocate(const char *src, const char *dst)
{
    int result = absent(dst);
    if (result) return result;
#ifdef ESP_PLATFORM
    if (rename(src,dst)) return errno==EEXIST ? RD_END : RD_IO;
#else
    if (link(src,dst)) return errno==EEXIST ? RD_END : RD_IO;
    if (unlink(src)) return RD_IO;
#endif
    return RD_OK;
}

static int trash(const Sources *s, const char *path)
{
    char dir[RD_PATH], bin[RD_PATH], dest[RD_PATH];
    struct stat st;
    if (!source_info(s,path,dir,&st) || !trash_dir(s,dir,true,bin) ||
        !path_join(dest,bin,leaf(path))) return RD_IO;
    return relocate(path,dest);
}

void manage_bind(Device *d)
{
    SharedModel *m = &d->model;
    FileManager *f = &d->files;
    m->clipboard = leaf(f->path);
    m->moving = f->moving;
    m->trash_name = f->restore;
    m->can_restore = false;
    *f->restore = 0;
    char bin[RD_PATH];
    if (!trash_dir(&d->sources,m->directory,false,bin)) return;
    DIR *dir = opendir(bin);
    if (!dir) return;
    struct dirent *e;
    while ((e=readdir(dir))) {
        char path[RD_PATH];
        struct stat st;
        if (!valid_name(e->d_name) || !path_join(path,bin,e->d_name) ||
            lstat(path,&st) || !S_ISREG(st.st_mode)) continue;
        strcpy(f->restore,e->d_name);
        m->can_restore = true;
        break;
    }
    closedir(dir);
}

static void reload(Device *d, const char *message)
{
    FileManager *f = &d->files;
    snprintf(f->report,sizeof(f->report),"%s",message);
    if (d->ui.route==UI_FILES) strcpy(f->resume_dir,d->model.directory);
    f->refresh = d->scan_requested = true;
}

void manage_resume(Device *d)
{
    FileManager *f = &d->files;
    if (f->refresh) {
        if (*f->resume_dir && volume(&d->sources,f->resume_dir) &&
            catalog_list(d->library,&d->sources,f->resume_dir)) {
            catalog_bind(d->library,&d->model);
            ui_restore_files(&d->ui);
        }
        device_notice(d,f->report);
        f->refresh = false;
        *f->resume_dir = 0;
    }
    manage_bind(d);
}

static void close_streams(FileJob *j, bool removed)
{
    if (j->in>=0) close(j->in);
    if (j->out>=0) close(j->out);
    if (*j->temp && !removed) unlink(j->temp);
    j->in = j->out = -1;
    *j->temp = 0;
}

static bool metadata_only(SharedActionType type)
{
    return type==ACT_BATCH_CLEAR || type==ACT_SHELF;
}

void manage_cancel(Device *d, bool removed)
{
    FileManager *f = &d->files;
    if (f->job) {
        bool changed = f->job->succeeded > 0 && !metadata_only(f->job->action);
        close_streams(f->job,removed);
        free(f->job);
        f->job = NULL;
        d->model.file_busy = false;
        if (!removed && changed) reload(d,"已停止，已完成的文件保留");
        else if (!removed) device_notice(d,"操作已取消");
    }
    f->moving = d->model.moving = false;
    *f->path = 0;
    d->model.clipboard = "";
    if (removed) f->refresh = false;
}

static bool unchanged(const FileJob *j)
{
    struct stat st;
    const struct stat *before = &j->snapshot;
    if (lstat(j->source,&st) || !S_ISREG(st.st_mode) || st.st_size!=before->st_size ||
        st.st_mtime!=before->st_mtime) return false;
#ifndef ESP_PLATFORM
    if (st.st_dev!=before->st_dev || st.st_ino!=before->st_ino) return false;
#ifdef __APPLE__
    if (st.st_mtimespec.tv_nsec!=before->st_mtimespec.tv_nsec) return false;
#else
    if (st.st_mtim.tv_nsec!=before->st_mtim.tv_nsec) return false;
#endif
#endif
    return true;
}

static int prepare_copy(FileJob *j, const char *src, const char *dir, uint64_t bytes)
{
    if (bytes > 256u*1024*1024) return RD_LIMIT;
    if (!path_join(j->destination,dir,leaf(src))) return RD_RANGE;
    int err = absent(j->destination);
    if (err) return err;
    j->in = open(src,O_RDONLY);
    if (j->in<0) return RD_IO;
    j->source = src;
    if (fstat(j->in,&j->snapshot) || !S_ISREG(j->snapshot.st_mode) ||
        j->snapshot.st_size!=bytes) {
        close_streams(j,false);
        return RD_IO;
    }
#ifdef ESP_PLATFORM
    // IDF FAT fstat reports mtime=0. Use the path for the timestamp.
    if (lstat(src,&j->snapshot) || j->snapshot.st_size!=bytes) {
        close_streams(j,false);
        return RD_IO;
    }
#endif
    j->remaining = bytes;
    for (int i=0; i<16; ++i) {
        char tmp[RD_PATH], name[40];
        snprintf(name,sizeof(name),".pico-next-copy-%d.part",i);
        if (!path_join(tmp,dir,name)) break;
        j->out = open(tmp,O_CREAT|O_WRONLY|O_EXCL,0644);
        if (j->out>=0) {
            strcpy(j->temp,tmp);
            return RD_OK;
        }
        if (errno!=EEXIST) break;
    }
    close_streams(j,false);
    return RD_IO;
}

static int copy_step(FileJob *j)
{
    // Limit each turn to 32 KiB so Back/Home can interrupt a long transfer.
    for (int i=0; i<4 && j->remaining; ++i) {
        size_t n = j->remaining > sizeof(j->buffer) ? sizeof(j->buffer) : j->remaining;
        if (read(j->in,j->buffer,n)!=(ssize_t)n || write(j->out,j->buffer,n)!=(ssize_t)n)
            return RD_IO;
        j->remaining -= n;
    }
    if (j->remaining) return RD_END;
    if (read(j->in,j->buffer,1)!=0 || fsync(j->out)) return RD_IO;
    int fd = j->out;
    j->out = -1;
    if (close(fd) || !unchanged(j) || relocate(j->temp,j->destination)) return RD_IO;
    *j->temp = 0;
    return RD_OK;
}

static int begin_import(Device *d, FileJob *j, int index)
{
    if ((unsigned)index>=(unsigned)d->model.file_count) return RD_RANGE;
    const SharedEntry *entry = d->model.files+index;
    if (!(entry->internal ? d->model.internal_ready : d->model.sd_ready)) return RD_RANGE;
    const char *suffix = strrchr(entry->name,'.');
    if (entry->directory || !suffix || (strcasecmp(suffix,".txt") && strcasecmp(suffix,".epub")))
        return RD_FORMAT;
    struct stat st;
    char dir[RD_PATH], parent[RD_PATH];
    const char *root = j->target==IMPORT_SD ? d->sources.sd : d->sources.flash;
    if (!source_info(&d->sources,entry->path,parent,&st) || st.st_size!=entry->size ||
        !*root || !volume(&d->sources,root) || !path_join(dir,root,"books")) return RD_IO;
    if (!strcasecmp(parent,dir)) return RD_END;
    if (!directory(dir,true)) return RD_IO;
    return prepare_copy(j,entry->path,dir,st.st_size);
}

void manage_step(Device *d)
{
    FileJob *j = d->files.job;
    if (!j) return;
    d->last_input = d->now;
    if (j->in<0) {
        while (j->cursor<j->limit && !(j->selected[j->cursor/8] & (1u << (j->cursor%8))))
            ++j->cursor;
        if (j->cursor < j->limit) {
            int index = j->cursor++;
            if (metadata_only(j->action)) {
                int status = j->action==ACT_SHELF ? catalog_shelf(d->library,index,true)
                                                  : device_clear_progress(d,index);
                if (status == RD_CANCEL) {
                    manage_cancel(d,false);
                    return;
                }
                if (status) ++j->skipped;
                else ++j->succeeded;
                return;
            }
            if (begin_import(d,j,index)) {
                ++j->skipped;
                return;
            }
        }
    }
    if (j->in>=0) {
        int err = copy_step(j);
        if (err==RD_END) return;
        close_streams(j,false);
        if (err) ++j->skipped;
        else {
            ++j->succeeded;
            if (j->cross_move && trash(&d->sources,d->files.path)) ++j->skipped;
        }
        return;
    }
    char message[96];
    if (j->cross_move && j->skipped && j->succeeded)
        strcpy(message,"已复制，源文件仍保留");
    else snprintf(message,sizeof(message),"%s完成 %d 项，跳过或失败 %d 项",
                  j->target==IMPORT_SD ? "TF 卡/books " : j->target==IMPORT_INTERNAL ? "内置/books " : "",
                  j->succeeded,j->skipped);
    if (j->succeeded && !metadata_only(j->action)) reload(d,message);
    else {
        strcpy(d->files.report,message);
        device_notice(d,d->files.report);
    }
    free(j);
    d->files.job = NULL;
    d->model.file_busy = false;
    manage_cancel(d,false);
}

static int start_job(Device *d, SharedAction a)
{
    FileJob *j = calloc(1,sizeof(*j));
    if (!j) return RD_MEMORY;
    j->in = j->out = -1;
    j->action = a.type;
    if (a.type==ACT_IMPORT || a.type==ACT_BATCH_IMPORT) j->target = a.value;
    int result = RD_OK;
    if (a.type==ACT_PASTE) {
        const char *dir = d->model.directory;
        char parent[RD_PATH], target[RD_PATH];
        struct stat st;
        const char *to = volume(&d->sources,dir);
        FileManager *f = &d->files;
        if (!to || !source_info(&d->sources,f->path,parent,&st) ||
            st.st_size!=f->size || st.st_mtime!=f->modified || !path_join(target,dir,leaf(f->path))) {
            free(j);
            return RD_RANGE;
        }
        if (f->moving && volume(&d->sources,parent)==to) {
            free(j);
            result = relocate(f->path,target);
            if (!result) {
                manage_cancel(d,false);
                reload(d,"已移动文件");
            }
            return result;
        }
        j->cross_move = f->moving;
        result = prepare_copy(j,f->path,dir,st.st_size);
    } else if (a.type==ACT_IMPORT) result = begin_import(d,j,a.index);
    else {
        j->limit = metadata_only(a.type) ? d->model.book_count : d->model.file_count;
        int selected = 0;
        for (int i=0; i<j->limit; ++i) {
            if (!ui_marked(&d->ui,i)) continue;
            j->selected[i/8] |= 1u << (i%8);
            ++selected;
        }
        if (!selected) result = RD_RANGE;
        ui_clear_selection(&d->ui);
    }
    if (result) {
        free(j);
        return result;
    }
    d->files.job = j;
    d->model.file_busy = true;
    device_notice(d,"处理中，按返回可取消");
    return RD_OK;
}

int manage_action(Device *d, SharedAction a)
{
    SharedModel *m = &d->model;
    if (!d->library || d->files.job || d->script || d->book || d->scan_requested)
        return RD_RANGE;
    catalog_pause(d->library);
    if (a.type==ACT_PASTE && a.value==0) {
        manage_cancel(d,false);
        return RD_OK;
    }
    if (a.type==ACT_IMPORT || a.type==ACT_BATCH_IMPORT) {
        if (a.type==ACT_IMPORT && (unsigned)a.index >= (unsigned)m->file_count) return RD_RANGE;
        if (!(a.value==IMPORT_SD && m->sd_ready && *d->sources.sd) &&
            !(a.value==IMPORT_INTERNAL && m->internal_ready && *d->sources.flash)) return RD_RANGE;
        return start_job(d,a);
    }
    if (a.type==ACT_SHELF) {
        if (a.value!=1 || a.index < -1 || a.index>=m->book_count) return RD_RANGE;
        return a.index==-1 ? start_job(d,a) : catalog_shelf(d->library,a.index,false);
    }
    if (a.type==ACT_BATCH_CLEAR || a.type==ACT_PASTE)
        return a.value==1 ? start_job(d,a) : RD_RANGE;
    const char *dir = m->directory;
    char dst[RD_PATH], parent[RD_PATH];
    struct stat st;
    bool book = a.type==ACT_TRASH_BOOK || ((a.type==ACT_MOVE || a.type==ACT_COPY) && a.value==1)
                || (a.type==ACT_RENAME && a.value==2);
    if (a.type==ACT_MKDIR || a.type==ACT_RENAME) {
        if (a.value != (book ? 2 : 1)) return RD_RANGE;
        if (book) {
            if ((unsigned)a.index >= (unsigned)m->book_count ||
                !source_info(&d->sources,m->books[a.index].path,parent,&st)) return RD_RANGE;
            dir = parent;
        }
        if (!memchr(a.text,0,sizeof(a.text)) || !valid_name(a.text) ||
            !volume(&d->sources,dir) || !path_join(dst,dir,a.text)) return RD_RANGE;
        int err = absent(dst);
        if (err) return err;
        if (a.type==ACT_MKDIR) {
            if (mkdir(dst,0755) || !catalog_list(d->library,&d->sources,dir)) return RD_IO;
            catalog_bind(d->library,m);
            manage_bind(d);
            device_notice(d,"已新建文件夹");
            return RD_OK;
        }
    }
    if (a.type==ACT_RESTORE) {
        char bin[RD_PATH], src[RD_PATH];
        if (a.value!=1 || !m->can_restore || !valid_name(m->trash_name) ||
            !trash_dir(&d->sources,dir,false,bin) || !path_join(src,bin,m->trash_name) ||
            lstat(src,&st) || !S_ISREG(st.st_mode) || !path_join(dst,dir,m->trash_name)) return RD_RANGE;
        int err = relocate(src,dst);
        if (!err) reload(d,"已恢复文件");
        return err;
    }
    if ((unsigned)a.index >= (unsigned)(book ? m->book_count : m->file_count)) return RD_RANGE;
    const char *src = book ? m->books[a.index].path : m->files[a.index].path;
    if (!source_info(&d->sources,src,parent,&st)) return RD_RANGE;
    if (a.type==ACT_COPY || a.type==ACT_MOVE) {
        strcpy(d->files.path,src);
        d->files.size = st.st_size;
        d->files.modified = st.st_mtime;
        d->files.moving = a.type==ACT_MOVE;
        manage_bind(d);
        device_notice(d,"请进入目标文件夹后粘贴");
        return RD_OK;
    }
    int err;
    if (a.type==ACT_RENAME) err = relocate(src,dst);
    else if ((a.type==ACT_TRASH || book) && a.value==1) err = trash(&d->sources,src);
    else return RD_RANGE;
    if (!err) reload(d,a.type==ACT_RENAME ? "已重命名" : "已移至回收站，可在原文件夹恢复");
    return err;
}

// Reuse the file manager's recoverable removal and volume validation.
int manage_trash_font(Device *d,int index)
{
    Catalog *c=d->library;
    SharedModel *m=&d->model;
    if (!c || index<=0 || index>=c->fonts || index==m->active_font_index ||
        index==m->system_font_index || c->font[index].internal) return RD_RANGE;
    const char *path=c->font[index].path;
    if (!strcmp(path,d->prefs.font) || !strcmp(path,d->prefs.system_font)) return RD_RANGE;
    if (m->preview_font_index==index) {
        raster_font(d->raster,NULL,true);
        m->preview_font_index=-1;
    }
    int status=trash(&d->sources,path);
    if (status) return status;
    free((void *)path);
    --c->fonts;
    memmove(c->font+index,c->font+index+1,(c->fonts-index)*sizeof(*c->font));
    m->font_count=c->fonts;
    if (m->active_font_index>index) --m->active_font_index;
    if (m->system_font_index>index) --m->system_font_index;
    if (m->preview_font_index>index) --m->preview_font_index;
    return RD_OK;
}
