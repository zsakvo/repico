#include "notebook.h"
#include "device.h"
#include "lunar.h"
#include "app_prompt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef ESP_PLATFORM
#include "esp_vfs_fat.h"
#include "esp_heap_caps.h"
#else
#include <sys/statvfs.h>
#endif

static const int default_keys[3] = {EV_PREV,EV_MENU,EV_NEXT};

static bool valid_key(int key)
{
    return key==EV_PREV || key==EV_NEXT || key==EV_MENU || key==EV_BOOKMARK || key==EV_TOC;
}

static bool capacity(const char *root, uint64_t *total, uint64_t *available)
{
    *total = *available = 0;
    if (!*root) return true;
#ifdef ESP_PLATFORM
    return esp_vfs_fat_info(root,total,available)==ESP_OK;
#else
    struct statvfs fs;
    if (statvfs(root,&fs)) return false;
    *total = (uint64_t)fs.f_blocks * fs.f_frsize;
    *available = (uint64_t)fs.f_bavail * fs.f_frsize;
    return true;
#endif
}

static SharedModel initial_model(void)
{
    return (SharedModel){ .font_error="", .keys={EV_PREV,EV_MENU,EV_NEXT}, .current_book=-1, .style=rd_default_style(), .battery=-1,
        .lunar="", .username="", .signature="", .active_font="", .system_font="", .notice="", .transfer_url="", .transfer_ssid="", .transfer_password="",
        .directory="", .image="", .clipboard="", .trash_name="", .sleep_minutes=10, .refresh_pages=20 };
}

Device *device_create(Present present, void *context)
{
    Device *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->raster = raster_create();
    d->display = calloc(1, sizeof(Display));
    if (!d->raster || !d->display) {
        device_destroy(d);
        return NULL;
    }
    d->display->submit = present;
    d->display->ctx = context;
    d->model = initial_model();
    d->gesture = (Gesture){0};
    ui_init(&d->ui);
    d->dirty = true;
    return d;
}

void device_notice(Device *d, const char *message)
{
    d->model.notice = message;
    d->notice_until = d->now + 2500;
    d->dirty = true;
}

static void activate_font(Device *d, int target, int index)
{
    SharedModel *m = &d->model;
    raster_apply_preview(d->raster,target);
    const char *name = m->font_count ? m->fonts[index].name : "";
    if (target!=FONT_SYSTEM) {
        m->active_font_index = index;
        m->active_font = name;
    }
    if (target!=FONT_READING) {
        m->system_font_index = index;
        m->system_font = name;
    }
}

static void restore_font(Device *d)
{
    SharedModel *m = &d->model;
    Preferences *p = &d->prefs;
    raster_reset_fonts(d->raster);
    activate_font(d,FONT_BOTH,0);
    m->preview_font_index = 0;
    for (int i=1; i<m->font_count; ++i) {
        const char *path = m->fonts[i].path;
        bool body = path && !strcmp(path,p->font) && (!d->safe_font || d->allow_body);
        bool system = path && !strcmp(path,p->system_font) && (!d->safe_font || d->allow_system);
        if ((!body && !system) || !raster_font(d->raster,path,true)) continue;
        m->preview_font_index = i;
        activate_font(d,body && system ? FONT_BOTH : system ? FONT_SYSTEM : FONT_READING,i);
    }
    if ((*p->font && !m->active_font_index) || (*p->system_font && !m->system_font_index))
        device_notice(d,"部分字体已回退至内置字体");
}

static bool valid_interval(int seconds)
{
    return !seconds || seconds==15 || seconds==30 || seconds==60 || seconds==90 || seconds==120;
}

static void apply_prefs(Device *d)
{
    Preferences *p = &d->prefs;
    SharedModel *m = &d->model;
    Ui *u = &d->ui;
    if (p->sleep >= 0 && p->sleep <= 1440) m->sleep_minutes = p->sleep;
    if (p->refresh >= 0 && p->refresh <= 10000) m->refresh_pages = p->refresh;
    u->rows = p->rows;
    u->gallery_rows = p->photos;
    u->by_name = p->sort;
    u->reverse_taps = p->reverse;
    u->show_battery = p->battery;
    m->pure = p->pure;
    for (int i=0; i<3; ++i) m->keys[i] = valid_key(p->keys[i]) ? p->keys[i] : default_keys[i];
    if (p->rotation < 4) m->reader_rotation = p->rotation;
    if (valid_interval(p->auto_seconds)) m->auto_seconds = p->auto_seconds;
    if (p->source >= 0 && p->source <= 2) u->source = p->source;
    unsigned mask = 0;
    for (int i = 0; i < 6; ++i)
        if ((unsigned)p->order[i] < 6) mask |= 1u << p->order[i];
    if (mask == 63) memcpy(u->app_order, p->order, sizeof(p->order));
    p->username[sizeof(p->username)-1] = 0;
    m->username = p->username;
    p->signature[sizeof(p->signature)-1] = 0;
    m->signature = p->signature;
    if (p->lock_style <= 2) m->lock_style = p->lock_style;
    p->image[RD_PATH-1] = p->font[RD_PATH-1] = p->system_font[RD_PATH-1] = 0;
    for (int i = 0; i < m->gallery_count; ++i)
        if (!strcmp(m->gallery[i].path,p->image)) m->image = p->image;
    restore_font(d);
}

static void collect_prefs(Device *d)
{
    Preferences *p = &d->prefs;
    p->sleep = d->model.sleep_minutes;
    p->refresh = d->model.refresh_pages;
    p->rows = d->ui.rows;
    p->photos = d->ui.gallery_rows;
    p->sort = d->ui.by_name;
    p->reverse = d->ui.reverse_taps;
    p->battery = d->ui.show_battery;
    p->pure = d->model.pure;
    for (int i=0; i<3; ++i) p->keys[i] = d->model.keys[i];
    p->source = d->ui.source;
    memcpy(p->order, d->ui.app_order, sizeof(p->order));
}

static int save_prefs(Device *d)
{
    if (!d->pending_save || !*d->prefs_path) return RD_OK;
    collect_prefs(d);
    Preferences *p = &d->prefs;
    int err = rd_record_save(d->prefs_path, p, sizeof(*p), d->generation + 1);
    if (!err) {
        ++d->generation;
        d->pending_save = false;
    }
    return err;
}

typedef struct {
    uint32_t version;
    Preferences values;
} SettingsBackup;

static bool known_file(const SharedEntry *items, int count, const char *path)
{
    if (!*path) return true;
    if (!clean_text(path,RD_PATH)) return false;
    for (int i=0; i<count; ++i) if (!strcmp(items[i].path,path)) return true;
    return false;
}

static bool valid_backup(Device *d, const SettingsBackup *copy)
{
    const Preferences *p = &copy->values;
    if (copy->version!=2 || p->sleep<0 || p->sleep>1440 || p->refresh<0 || p->refresh>10000 ||
        (unsigned)p->source>2 || p->rows>1 || p->photos>1 || p->sort>1 || p->battery>1 ||
        p->reverse>1 || p->pure>1 || p->lock_style>2 || p->rotation>3 ||
        !valid_interval(p->auto_seconds) || !clean_text(p->username,sizeof(p->username)) ||
        !clean_text(p->signature,sizeof(p->signature))) return false;
    unsigned mask = 0;
    for (int i=0; i<6; ++i)
        if ((unsigned)p->order[i]<6) mask |= 1u << p->order[i];
    return mask==63 && known_file(d->model.fonts,d->model.font_count,p->font) &&
           known_file(d->model.fonts,d->model.font_count,p->system_font) &&
           known_file(d->model.gallery,d->model.gallery_count,p->image);
}

static int backup_settings(Device *d, bool restore)
{
    char path[RD_PATH];
    if (!d->library || d->book || d->script || !d->model.sd_ready || !*d->prefs_path ||
        !path_join(path,d->sources.cache,"settings-backup")) return RD_RANGE;
    SettingsBackup backup = {0};
    uint32_t generation;
    if (rd_record_load(path,&backup,sizeof(backup),&generation)) return RD_IO;
    if (!restore) {
        collect_prefs(d);
        backup = (SettingsBackup){.version=2,.values=d->prefs};
        backup.values.week = backup.values.last = backup.values.streak = 0;
        memset(backup.values.reading,0,sizeof(backup.values.reading));
        if (!valid_backup(d,&backup)) return RD_FORMAT;
        if (rd_record_save(path,&backup,sizeof(backup),generation+1)) return RD_IO;
        device_notice(d,"已将设置备份至存储卡");
        return RD_OK;
    }
    if (!generation || !valid_backup(d,&backup)) return RD_FORMAT;
    Preferences *p = &backup.values;
    p->week = d->prefs.week;
    p->last = d->prefs.last;
    p->streak = d->prefs.streak;
    memcpy(p->reading,d->prefs.reading,sizeof(p->reading));
    // Commit the validated candidate before mutating any live UI state.
    if (rd_record_save(d->prefs_path,p,sizeof(*p),d->generation+1)) return RD_IO;
    ++d->generation;
    d->pending_save = false;
    d->prefs = *p;
    d->model.image = "";
    device_notice(d,"已从存储卡恢复设置");
    apply_prefs(d);
    return RD_OK;
}

static int sync_all(Device *d)
{
    d->last_save = d->now;
    int status = save_prefs(d);
    if (d->book && rd_save(d->book)) status = RD_IO;
    if (status) device_notice(d, "保存失败，请检查存储设备");
    return status;
}

static void discard_warm(Device *d)
{
    if (!d->warm) return;
    raster_swap(d->raster,NULL);
    free(d->warm);
    d->warm=NULL;
}

static void release_book(Device *d)
{
    discard_warm(d);
    raster_book_font(d->raster,NULL);
    d->model.epub = d->model.embedded_font = false;
    d->study=(Study){0};
    rd_close(d->book);
    d->book = NULL;
    d->auto_deadline = 0;
    SharedModel *m = &d->model;
    m->page = NULL;
    m->chapters = NULL;
    m->marks = NULL;
    m->current_book = -1;
    m->chapter_count = m->mark_count = 0;
}

static void stop_font_job(Device *d, bool removed)
{
    if (d->font_job) {
        d->download(removed ? 4 : 5,&d->model.font_progress);
        d->font_job = false;
    }
    d->model.font_state = FONT_IDLE;
}

static bool pause_radios(Device *d)
{
    if (d->network && d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_ENABLE})) return false;
    return !d->pager_pause || d->pager_pause(true);
}

void device_detach(Device *d)
{
    app_prompt_close(d);
    stop_font_job(d,false);
    if (d->transfer && d->model.transferring) d->transfer(d,0);
    script_close(d->script);
    d->script = NULL;
    d->radio_quiet = pause_radios(d);
    manage_cancel(d,false);
    d->scan_requested = false;
    if (d->library) {
        sync_all(d);
        release_book(d);
        raster_reset_fonts(d->raster);
        catalog_free(d->library);
        d->library = NULL;
    }
    d->prefs = (Preferences){0};
    d->prefs_path[0] = 0;
    d->pending_save = false;
    d->generation = 0;
    d->model = initial_model();
    d->home_shown = -2;
    d->gesture = (Gesture){0};
    ui_init(&d->ui);
    d->dirty = true;
}

void device_removed(Device *d)
{
    discard_warm(d);
    stop_font_job(d,true);
    manage_cancel(d,true);
    script_abandon(d->script);
    d->script = NULL;
    d->study=(Study){0};
    rd_abandon(d->book);
    d->book = NULL;
    d->pending_save = false;
    device_detach(d);
}

void device_destroy(Device *d)
{
    if (!d) return;
    device_detach(d);
    free(d->display);
    raster_destroy(d->raster);
    free(d);
}

void device_attach(Device *d, Catalog *c)
{
    if (d->library) device_detach(d);
    d->home_shown = -2;
    d->model.pending_book_plus_one = c ? catalog_pending(c,&d->sources) : 0;
    if (!c) {
        d->model.history_pending = false;
        device_notice(d,"无法加载书库");
        return;
    }
    d->library = c;
    d->allow_body = d->allow_system = false;
    c->generation = ++d->media_generation;
    d->catalog_redraw = d->now;
    d->catalog_dirty = false;
    d->model.sd_ready = *d->sources.sd != 0;
    d->model.internal_ready = *d->sources.flash != 0;
    d->model.import_target = d->model.sd_ready ? IMPORT_SD :
                             d->model.internal_ready ? IMPORT_INTERNAL : IMPORT_NONE;
#ifdef PICO_USB_MSC
    d->model.usb_available = true;
#endif
    d->model.transfer_available = d->transfer && (*d->sources.sd || *d->sources.flash);
    catalog_bind(c,&d->model);
    if (c->partial) device_notice(d,"部分文件未能载入");
    if (path_join(d->prefs_path,d->sources.cache,"prefs-dev2")) {
        int err = rd_record_load(d->prefs_path,&d->prefs,sizeof(d->prefs),&d->generation);
        if (err) {
            d->prefs_path[0] = 0;
            device_notice(d,"设置读取失败，已暂停写入");
        } else if (d->generation) apply_prefs(d);
    }
    if (!d->generation) restore_font(d);
    d->model.pin_set = d->lock.required;
    d->model.pin_readonly = d->lock.readonly || !d->lock.store;
    manage_resume(d);
    if (d->welcome && !d->welcomed && !d->lock.locked && d->ui.route==UI_HOME) {
        d->welcomed = d->welcome(false);
        if (!d->welcomed) {
            d->model.onboarding = true;
            d->ui.route = UI_WELCOME;
        }
    }
    d->last_save = d->now;
    d->dirty = true;
}

static void bind_page(Device *d)
{
    SharedModel *m = &d->model;
    m->page = rd_page(d->book);
    m->style = *rd_style(d->book);
    m->chapter_count = m->page->chapter_count;
    m->chapters = rd_chapter(d->book,0);
    m->mark_count = m->page->mark_count;
    m->marks = rd_mark(d->book,0);
    catalog_update(d->library->book + m->current_book,m->page);
}

static void begin_open(Device *d)
{
    d->open_started = d->now;
    d->next_open_yield = d->now+128;
    d->next_open_poll = 0;
    d->open_overlay = d->open_cancelled = false;
    d->model.opening = true;
}

static int end_open(Device *d, int status)
{
    // The last card/cancel check must never trigger a new loading screen.
    d->open_overlay = true;
    d->next_open_poll = 0;
    if (status != RD_CANCEL && d->cancel_open && d->cancel_open(d)) status = RD_CANCEL;
    d->model.opening = false;
    if (d->gesture.first.kind) d->gesture.handled = true;
    d->last_input = d->now;
    d->dirty = true;
    return status;
}

static int read_book(Device *d, const char *path, rd_book_t **out)
{
    d->model.pending_book_plus_one = 0;
    begin_open(d);
    // Only an interactive open may defer hashing. Metadata edits must finish
    // validating the edition before a progress record can be replaced.
    int code = (out==&d->book ? rd_open_deferred : rd_open_layout)(
        out,path,d->sources.cache,d->model.reader_rotation,d->model.pure,d->cancel_open,d);
    code = end_open(d,code);
    if (code && *out) {
        rd_abandon(*out);
        *out = NULL;
    }
    return code;
}

static int book_font(Device *d, bool enable)
{
    if (!d->book || !d->model.epub) return RD_RANGE;
    bool old = rd_use_embedded_font(d->book);
    if (old!=enable && rd_set_embedded_font(d->book,enable)) return RD_IO;
    raster_book_font(d->raster,NULL);
    d->model.embedded_font = false;
    if (!enable) return RD_OK;
    begin_open(d);
    char font[RD_PATH] = "";
    int code = rd_epub_font_cancellable(d->book,font,d->cancel_open,d);
    code = end_open(d,code);
    size_t n = strlen(d->sources.cache);
    const char *ext = strrchr(font,'.');
    if (!code && ext && (!strcasecmp(ext,".ttf") || !strcasecmp(ext,".otf")) &&
        !strncmp(font,d->sources.cache,n) && font[n]=='/' && font[n+1]!='.' &&
        !strpbrk(font+n+1,"/\\") && raster_book_font(d->raster,font)) {
        d->model.embedded_font = true;
        return RD_OK;
    }
    if (rd_set_embedded_font(d->book,code==RD_CANCEL && old)) return RD_IO;
    device_notice(d,code==RD_CANCEL ? "已取消载入书内字体" : "书内字体不可用，已使用阅读字体");
    return code==RD_CANCEL ? RD_CANCEL : RD_END;
}

static int open_book(Device *d, int i)
{
    if ((unsigned)i >= (unsigned)d->model.book_count || d->book) return RD_RANGE;
    if (!*d->sources.cache) return RD_IO;
    SharedBook *b = &d->library->book[i];
    int status = read_book(d,b->path,&d->book);
    if (status) return status;
    d->auto_stopped = false;
    const char *suffix = strrchr(b->path,'.');
    d->model.epub = suffix && !strcasecmp(suffix,".epub");
    if (d->model.epub && rd_use_embedded_font(d->book) && !d->safe_font) {
        int loaded = book_font(d,true);
        if (loaded==RD_CANCEL) {
            rd_abandon(d->book);
            d->book = NULL;
            d->model.epub = false;
            return RD_CANCEL;
        }
        if (loaded<0) device_notice(d,"书内字体加载失败，已回退");
    }
    catalog_forget(d->library,b->path);
    b->finished = rd_is_finished(d->book);
    int64_t rank = d->clock > UI_MAX_BOOKS ? d->clock : UI_MAX_BOOKS+1;
    for (int j = 0; j < d->model.book_count; ++j)
        if (d->model.books[j].timestamp >= rank) rank = d->model.books[j].timestamp + 1;
    b->timestamp = rank;
    d->model.current_book = i;
    bind_page(d);
    ui_open_reader(&d->ui,&d->model);
    return rd_fingerprint_pending(d->book) ? RD_OK : rd_save(d->book);
}

static int style(Device *d, int index, int value)
{
    if (!d->book) return RD_RANGE;
    RdStyle s = d->model.style;
    switch (index) {
    case STYLE_FONT: s.font_px = value; break;
    case STYLE_LINE: s.line_gap = value; break;
    case STYLE_PARAGRAPH: s.paragraph_gap = value; break;
    case STYLE_MARGIN: s.margin = value; break;
    case STYLE_INDENT: s.indent = value; break;
    case STYLE_BOLD: s.bold = value; break;
    case STYLE_JUSTIFY: s.justify = value; break;
    case STYLE_TITLE: s.large_title = value; break;
    case STYLE_HEADER: s.header = value; break;
    case STYLE_FOOTER: s.footer = value; break;
    case STYLE_PURE: {
        int err = rd_set_pure(d->book,!!value);
        if (err) return err;
        d->model.pure = value;
        d->pending_save = true;
        return save_prefs(d);
    }
    default: return RD_RANGE;
    }
    return rd_set_style(d->book,&s);
}

static int book_status(Device *d, int index, SharedAction a)
{
    if (!*d->sources.cache) return RD_IO;
    if ((unsigned)index >= (unsigned)d->model.book_count || d->book) return RD_RANGE;
    SharedBook *b = &d->library->book[index];
    rd_book_t *book;
    int err = read_book(d,b->path,&book);
    if (err) return err;
    err = a.type == ACT_FINISHED ? rd_finished(book,a.value) : rd_clear_progress(book);
    if (!err) {
        catalog_forget(d->library,b->path);
        catalog_update(b,rd_page(book));
        b->finished = rd_is_finished(book);
        if (a.type == ACT_CLEAR_PROGRESS) b->timestamp = 0;
    }
    // Both mutations save explicitly. Never retry an unsuccessful commit on close.
    rd_abandon(book);
    return err;
}

int device_clear_progress(Device *d, int index)
{
    return book_status(d,index,(SharedAction){.type=ACT_CLEAR_PROGRESS});
}

static int preference(Device *d, SharedAction a);

static int file_action(Device *d, SharedAction a)
{
    SharedModel *m = &d->model;
    int i = a.index;
    if (!d->library) return RD_IO;
    if (i >= m->file_count) return RD_RANGE;
    if (i >= 0 && !m->files[i].directory) {
        const char *path = m->files[i].path;
        int book = catalog_find(d->library,path);
        if (book >= 0) return open_book(d,book);
        if (!ui_open_file(&d->ui,m,path)) return RD_FORMAT;
        if (d->ui.route == UI_FONTS) {
            m->preview_font_index = -1;
            return preference(d,(SharedAction){.type=ACT_PREVIEW_FONT,.index=d->ui.selected});
        }
        return RD_OK;
    }
    if (!catalog_enter(d->library,&d->sources,i)) return RD_IO;
    catalog_bind(d->library,m);
    manage_bind(d);
    return RD_OK;
}

// Local calendar is fixed at UTC+8. Avoid mktime and host TZ normalization.
static int set_date(Device *d, const char *text)
{
    int part[6] = {0};
    for (int j = 0; j < 12; ++j) {
        if (text[j] < '0' || text[j] > '9') return RD_RANGE;
        part[j/2] = 10*part[j/2] + text[j]-'0';
    }
    int year = 100*part[0]+part[1], month = part[2], day = part[3];
    if (text[12] || year < 2000 || year > 2099 || month < 1 || month > 12 ||
        part[4] > 23 || part[5] > 59) return RD_RANGE;
    int days[] = {31,28 + (year%4==0),31,30,31,30,31,31,30,31,30,31};
    if (day < 1 || day > days[month-1]) return RD_RANGE;
    int offset = 365*(year-2000) + (year-2000+3)/4 + day-1;
    for (int j = 1; j < month; ++j) offset += days[j-1];
    int64_t utc = 946684800 + 86400LL * offset + 3600*(part[4]-8) + 60*part[5];
    if (utc < 946684800 || utc > 4102444799LL) return RD_RANGE;
    if (!d->set_clock || !d->set_clock((uint32_t)utc)) return RD_IO;
    if (d->network && d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_AUTO})) {
        d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_SYNC});
        device_notice(d,"时间已更新，自动校时未关闭");
    } else device_notice(d,"日期与时间已更新");
    return RD_OK;
}

static int preference(Device *d, SharedAction a)
{
    SharedModel *m = &d->model;
    int i = a.index;
    if (a.type == ACT_FONT || a.type == ACT_PREVIEW_FONT) {
        m->preview_font_index = -1;
        if ((unsigned)i >= (unsigned)m->font_count || (unsigned)a.value>FONT_SYSTEM) return RD_RANGE;
        const char *path = m->fonts[i].path;
        if (!path || strlen(path)>=RD_PATH || !raster_font(d->raster,path,true)) return RD_FORMAT;
        m->preview_font_index = i;
        if (a.type == ACT_PREVIEW_FONT) return RD_OK;
        if (!*d->prefs_path) return RD_IO;
        collect_prefs(d);
        Preferences candidate = d->prefs;
        char *saved = a.value==FONT_SYSTEM ? candidate.system_font : candidate.font;
        memset(saved,0,RD_PATH);
        strcpy(saved,path);
        if (rd_record_save(d->prefs_path,&candidate,sizeof(candidate),d->generation+1)) return RD_IO;
        d->prefs = candidate;
        ++d->generation;
        d->pending_save = false;
        if (a.value==FONT_READING) d->allow_body = true;
        else d->allow_system = true;
        activate_font(d,a.value,i);
        if (a.value==FONT_READING && m->epub && d->book && rd_use_embedded_font(d->book) &&
            (book_font(d,false) || rd_save(d->book))) return RD_IO;
        return RD_OK;
    } else if (a.type == ACT_WALLPAPER) {
        if (i < -1 || i >= m->gallery_count) return RD_RANGE;
        memset(d->prefs.image,0,sizeof(d->prefs.image));
        strcpy(d->prefs.image,i < 0 ? "" : m->gallery[i].path);
        m->image = d->prefs.image;
        d->prefs.standby=0;
        d->prefs.lock_style = m->lock_style = 0;
    } else if (i == SET_EMBEDDED_FONT && (unsigned)a.value <= 1) {
        int code = book_font(d,a.value);
        if (code==RD_CANCEL) return RD_END;
        if (!code && rd_save(d->book)) return RD_IO;
        return code;
    } else if (i == SET_READER_ROTATION && (unsigned)a.value < 4) {
        int code = d->book ? rd_set_rotation(d->book,a.value) : RD_OK;
        if (code) return code;
        d->prefs.rotation = m->reader_rotation = a.value;
    } else if (i == SET_AUTO_SECONDS && valid_interval(a.value)) {
        d->prefs.auto_seconds = m->auto_seconds = a.value;
        d->auto_stopped = false;
    } else if (i == SET_DATE) return set_date(d,a.text);
    else if (i == SET_LOCK_STYLE && (unsigned)a.value <= 2) {
        d->prefs.standby=0;
        d->prefs.lock_style = m->lock_style = a.value;
    } else if (i == SET_PROFILE || i == SET_SIGNATURE) {
        size_t n = strnlen(a.text,sizeof(a.text));
        if (n >= sizeof(d->prefs.username) || !clean_text(a.text,sizeof(a.text))) return RD_RANGE;
        memset(i == SET_PROFILE ? d->prefs.username : d->prefs.signature,0,sizeof(d->prefs.username));
        memcpy(i == SET_PROFILE ? d->prefs.username : d->prefs.signature,a.text,n+1);
        m->signature = d->prefs.signature;
        m->username = d->prefs.username;
    } else if (i == SET_SLEEP && a.value >= 0 && a.value <= 1440)
        m->sleep_minutes = a.value;
    else if (i == SET_REFRESH && a.value >= 0 && a.value <= 10000)
        m->refresh_pages = a.value;
    else return RD_RANGE;
    if (!*d->prefs_path) return RD_IO;
    d->pending_save = true;
    return save_prefs(d);
}

static int transfer(Device *d, int mode)
{
    if (!d->transfer) return mode ? RD_RANGE : RD_OK;
    if (d->model.transferring) {
        int status = d->transfer(d,0);
        if (status) return status;
        if (!d->scan_requested) restore_font(d);
    }
    if (!mode) return RD_OK;
    if (mode > 2 || mode < 1) return RD_RANGE;
    if (d->scan_requested || d->book || d->script || !d->library) return RD_RANGE;
    if (sync_all(d) || !pause_radios(d)) return RD_IO;
    raster_reset_fonts(d->raster);
    d->model.preview_font_index = 0;
    int code = d->transfer(d,mode);
    if (code) restore_font(d);
    return code;
}

static int font_failure(Device *d, const char *message)
{
    d->model.font_error = message;
    d->model.font_state = FONT_FAILED;
    d->dirty = true;
    return RD_IO;
}

static int finish_setup(Device *d)
{
    SharedModel *m = &d->model;
    m->font_state = FONT_IDLE;
    if (m->onboarding) {
        if (!d->welcome || !d->welcome(true))
            device_notice(d,"未能保存引导状态，重启后将再次显示");
        m->onboarding = false;
        d->welcomed = true;
        ui_home(&d->ui);
    } else if (d->ui.route==UI_GET_FONT) {
        ui_handle(&d->ui,m,(SharedEvent){.type=EV_BACK});
    }
    return RD_OK;
}

// Only the verified worker output may be inserted into the live catalog.
static int installed_font(Device *d)
{
    Catalog *c = d->library;
    char path[RD_PATH];
    if (!path_join(path,d->sources.sd,"fonts/ChillDuanSansVF.ttf")) return -1;
    for (int i=1; i<c->fonts; ++i)
        if (!strcasecmp(c->font[i].path,path)) return i;
    if (c->fonts>=FONT_CAP) return -1;
    char *copy = strdup(path);
    if (!copy) return -1;
    int index = c->fonts++;
    c->font[index] = (SharedEntry){.path=copy,.name=strrchr(copy,'/')+1,.size=16320196};
    d->model.font_count = c->fonts;
    return index;
}

static int apply_download(Device *d, int index)
{
    if (preference(d,(SharedAction){.type=ACT_FONT,.index=index,.value=FONT_READING}))
        return font_failure(d,"文件已校验，无法启用阅读字体");
    if (d->ui.route==UI_GET_FONT && !d->model.onboarding && d->ui.depth>0) {
        d->ui.stack[d->ui.depth-1].page = index/3;
        d->ui.stack[d->ui.depth-1].selected = -1;
    }
    return finish_setup(d);
}

static int font_worker(Device *d, int command)
{
    SharedModel *m = &d->model;
    int before = m->font_progress;
    int result = d->download(command,&m->font_progress);
    d->font_job = result==0;
    if (d->font_job) {
        if (before/5!=m->font_progress/5) d->dirty = true;
        return RD_OK;
    }
    d->dirty = true;
    if (result==-2 || m->font_state==FONT_CANCEL) {
        m->font_state = FONT_IDLE;
        return RD_OK;
    }
    if (result==-3) return font_failure(d,"同名文件内容不同，请先重命名或从字体册选择");
    if (result!=1) return font_failure(d,"下载或校验失败，请检查网络与存储卡");
    m->font_present = true;
    int index = installed_font(d);
    if (index<0) return font_failure(d,"无法添加至字体册");
    if (m->font_state==FONT_VERIFY) return apply_download(d,index);
    if (preference(d,(SharedAction){.type=ACT_PREVIEW_FONT,.index=index}))
        return font_failure(d,"文件已校验，无法预览字体");
    m->font_progress = 100;
    m->font_state = FONT_INSTALLED;
    return RD_OK;
}

static int download_font(Device *d, int request)
{
    SharedModel *m = &d->model;
    if (request==0) {
        if (d->font_job) {
            m->font_state = FONT_CANCEL;
            return font_worker(d,2);
        }
        if (m->font_state==FONT_SYNC && d->network)
            d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_SYNC});
        m->font_state = FONT_IDLE;
        return RD_OK;
    }
    if (d->font_job || !d->library || d->scan_requested || d->script) return RD_RANGE;
    if (d->ui.route!=UI_GET_FONT && !(request==1 && d->ui.route==UI_WIFI)) return RD_RANGE;
    if (request==3) {
        if (m->font_state!=FONT_INSTALLED) return RD_RANGE;
        return apply_download(d,m->preview_font_index);
    }
    if (!d->download || !m->sd_ready) return font_failure(d,"请插入 TF 卡后重试");
    if (request!=1 && request!=2) return RD_RANGE;
    m->font_error = "";
    m->font_progress = 0;
    catalog_pause(d->library);
    if (m->font_present) {
        m->font_state = FONT_VERIFY;
        return font_worker(d,3);
    }
    if (request==2) return font_failure(d,"未找到字体文件");
    if (m->font_count>=FONT_CAP) return font_failure(d,"字体册已满");
    if (m->sd_free<17000000) return font_failure(d,"TF 卡可用空间不足");
    if (!d->network) return font_failure(d,"无线网络暂不可用");
    m->font_state = FONT_WIFI;
    return RD_OK;
}

static void poll_download(Device *d)
{
    SharedModel *m = &d->model;
    if (d->font_job) {
        d->last_input = d->now;
        font_worker(d,0);
    } else if (m->font_state==FONT_WIFI && m->net.connected && d->ui.route==UI_GET_FONT) {
        m->font_state = FONT_SYNC;
        d->dirty = true;
        if (d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_SYNC,.value=1}))
            font_failure(d,"无法开始校时");
    } else if (m->font_state==FONT_SYNC && !m->net.syncing) {
        if (!m->net.connected || !m->net.sync_ok) {
            font_failure(d,"校时失败，请检查网络后重试");
            return;
        }
        m->font_state = FONT_DOWNLOADING;
        d->dirty = true;
        font_worker(d,1);
    }
}

static int dispatch(Device *d, SharedAction a)
{
    int i = a.index;
    switch (a.type) {
    case ACT_NONE: return RD_OK;
    case ACT_WELCOME:
        return a.value==1 && d->model.onboarding ? finish_setup(d) : RD_RANGE;
    case ACT_DOWNLOAD: return download_font(d,a.value);
    case ACT_STORAGE: {
        if (!d->library || d->scan_requested) return RD_RANGE;
        d->model.font_present = false;
        char path[RD_PATH];
        if (path_join(path,d->sources.sd,"fonts/ChillDuanSansVF.ttf"))
            for (int j=1; j<d->model.font_count; ++j)
                if (!strcasecmp(path,d->model.fonts[j].path)) d->model.font_present = true;
        bool sd = capacity(d->sources.sd,&d->model.sd_total,&d->model.sd_free);
        bool flash = capacity(d->sources.flash,&d->model.flash_total,&d->model.flash_free);
        return sd && flash ? RD_OK : RD_IO;
    }
    case ACT_KEY:
        if ((unsigned)i>3 || (i!=3 && !valid_key(a.value))) return RD_RANGE;
        if (!*d->prefs_path) return RD_IO;
        if (i==3) memcpy(d->model.keys,default_keys,sizeof(default_keys));
        else d->model.keys[i] = a.value;
        d->pending_save = true;
        return save_prefs(d);
    case ACT_NET:
        if (!d->network || !d->library || d->scan_requested) return RD_RANGE;
        if ((i==NET_CONNECT || i==NET_SCAN || (i==NET_ENABLE && a.value)) &&
            d->pager_pause && !d->pager_pause(true)) return RD_RANGE;
        return d->network(d,&a);
    case ACT_BLE:
        if (!d->pager_action || !d->library || d->scan_requested) return RD_RANGE;
        return d->pager_action(i,a.value) ? RD_RANGE : RD_OK;
    case ACT_COVER: {
        Ui *u=&d->ui;
        if (!d->library || d->script || d->book || d->scan_requested || u->route!=UI_COVERS ||
            u->cover_revision!=d->media_generation || u->cover_revision!=d->model.catalog_revision ||
            u->cover_book!=i ||
            (a.value>=0 && u->selected!=a.value)) return RD_RANGE;
        raster_drop_covers(d->raster);
        int err=catalog_cover(d->library,&d->sources,i,a.value);
        if (err) return err;
        ui_handle(u,&d->model,(SharedEvent){.type=EV_BACK});
        device_notice(d,a.value<0 ? "已恢复默认封面" : "已更新封面");
        return RD_OK;
    }
    case ACT_BACKUP: case ACT_RESTORE_PREFS:
        return a.value==1 ? backup_settings(d,a.type==ACT_RESTORE_PREFS) : RD_RANGE;
    case ACT_PIN:
        if (d->script || d->book || (unsigned)a.value > 1) return RD_RANGE;
        return lock_begin(&d->lock, a.value == 0) ? RD_OK : RD_RANGE;
    case ACT_OPEN_BOOK: return open_book(d,i);
    case ACT_CLOSE_BOOK: {
        int status = sync_all(d);
        release_book(d);
        return status;
    }
    case ACT_TURN: return rd_turn(d->book,a.value);
    case ACT_CHAPTER: return rd_jump(d->book,i,0);
    case ACT_SEEK: return rd_seek(d->book,a.value);
    case ACT_MARK: return rd_jump_mark(d->book,i);
    case ACT_TOGGLE_MARK: return rd_bookmark(d->book);
    case ACT_DELETE_MARK: return rd_delete_mark(d->book,i);
    case ACT_STYLE: return style(d,i,a.value);
    case ACT_FINISHED: case ACT_CLEAR_PROGRESS: return book_status(d,i,a);
    case ACT_FONT: case ACT_PREVIEW_FONT: case ACT_WALLPAPER: case ACT_SETTING:
        return preference(d,a);
    case ACT_FILE: return file_action(d,a);
    case ACT_COPY: case ACT_MOVE: case ACT_RENAME: case ACT_MKDIR: case ACT_PASTE:
    case ACT_TRASH: case ACT_RESTORE: case ACT_TRASH_BOOK: case ACT_BATCH_CLEAR:
    case ACT_IMPORT: case ACT_BATCH_IMPORT: case ACT_SHELF: {
        raster_drop_covers(d->raster);
        int status = manage_action(d,a);
        if (status == RD_END) device_notice(d,"同名文件已存在，未覆盖");
        return status;
    }
    case ACT_REFRESH: d->force = true; return RD_OK;
    case ACT_RESCAN: d->scan_requested = true; return RD_OK;
    case ACT_SLEEP:
        if (study_active(d)) study_close(d);
        app_prompt_close(d);
        if (script_networked(d->script)) {
            if (d->ui.wifi_return) ui_home(&d->ui);
            script_close(d->script);
            d->script=NULL;
        }
        stop_font_job(d,false);
        memset(d->ui.pass,0,sizeof(d->ui.pass));
        d->ui.visible = d->ui.attempted = false;
        if (d->model.transferring) transfer(d,0);
        d->radio_quiet = pause_radios(d);
        d->sleeping = true;
        d->gesture = (Gesture){0};
        lock_arm(&d->lock);
        return sync_all(d);
    case ACT_APP:
        if (!d->script && (unsigned)i < (unsigned)d->model.app_count)
            return app_launch(d,d->model.apps[i].path,a.value!=0);
        return RD_RANGE;
    case ACT_TRANSFER: return transfer(d,a.value ? i : 0);
    default: return RD_RANGE;
    }
}

int device_action(Device *d, SharedAction action)
{
    if (d->lock.locked || d->sleeping) return RD_RANGE;
    if (!action.type) return RD_OK;
    if (d->font_job && action.type!=ACT_SLEEP && action.type!=ACT_DOWNLOAD) return RD_RANGE;
    d->auto_deadline = 0;
    if (d->model.file_busy) {
        if (action.type != ACT_SLEEP) return RD_RANGE;
        manage_cancel(d,false);
    }
    if (d->model.transferring && action.type != ACT_TRANSFER &&
        action.type != ACT_REFRESH && action.type != ACT_SLEEP) return RD_RANGE;
    d->dirty = true;
    switch (action.type) {
    case ACT_OPEN_BOOK: case ACT_FILE: case ACT_APP: case ACT_TRANSFER: case ACT_SLEEP:
    case ACT_SHELF: case ACT_FINISHED: case ACT_CLEAR_PROGRESS: case ACT_IMPORT: case ACT_PIN: case ACT_COVER:
        catalog_pause(d->library);
        break;
    default: break;
    }
    int code = dispatch(d,action);
    if (!code && action.type==ACT_TURN) d->turned=true;
    if (d->book) {
        bind_page(d);
        if (!code && (action.type==ACT_TURN || action.type==ACT_MARK ||
                      action.type==ACT_SEEK || action.type==ACT_CHAPTER)) d->auto_stopped = false;
    }
    if (code < 0) {
        const char *msg = code == RD_CANCEL ? "已取消打开图书" :
                          code == SCRIPT_UNAVAILABLE ? "此应用需要当前未支持的功能" :
                          code == RD_MEMORY ? "可用内存不足" :
                          code == RD_IO ? "读写失败，请检查存储设备" :
                          code == RD_LIMIT ? "超过支持的容量上限" :
                          code == RD_FORMAT ? "文件损坏或格式不受支持" : "此操作当前不可用";
        if (action.type == ACT_RESTORE_PREFS && code == RD_FORMAT)
            msg = "备份无效或缺少资源，当前设置未更改";
        if (action.type==ACT_DOWNLOAD && *d->model.font_error) msg = d->model.font_error;
        if (action.type == ACT_NET)
            msg = *d->model.net.error ? d->model.net.error : "无线网络暂时不可用";
        if (action.type == ACT_BLE)
            msg = d->model.net.enabled ? "请先关闭无线网络" : "蓝牙操作未完成";
        if (action.type == ACT_SETTING && action.index == SET_DATE)
            msg = code == RD_RANGE ? "日期或时间超出范围" : "无法确认设备时间，请检查后重试";
        device_notice(d,msg);
    } else if (code == RD_END && action.type == ACT_TURN)
        device_notice(d,action.value > 0 ? "已到最后一页" : "已到第一页");
    return code;
}

static int script_result(Device *d, int code)
{
    if (code) {
        script_close(d->script);
        d->script = NULL;
        if (code == SCRIPT_UNAVAILABLE) device_notice(d,"此应用需要当前未支持的功能");
        else if (code < 0) device_notice(d,"应用出错，已退出");
        d->dirty = true;
    } else if (script_dirty(d->script)) d->dirty = true;
    return code;
}

// Keep the VM alive but isolate every input, timer and pixel during native Wi-Fi.
static bool script_active(const Device *d)
{
    return d->script && !d->ui.wifi_return;
}

static int request_wifi(Device *d)
{
    if (!d->network || !d->model.net.available || !ui_open_wifi(&d->ui)) return RD_RANGE;
    d->wifi_started=!d->model.net.enabled;
    return device_action(d,(SharedAction){.type=ACT_NET,.index=NET_ENABLE,.value=1});
}

void device_input(Device *d, Input input)
{
    Gesture *g = &d->gesture;
    Gesture old = *g;
    SharedEvent event;
    bool emitted = gesture(g,input,d->now,&event);
    if (script_active(d) && !d->sleeping && !d->lock.locked) {
        if (!old.first.kind && !old.handled && input.kind == INPUT_TOUCH) {
            if (script_result(d,script_touch(d->script,false,input.x,input.y))) {
                g->handled = true;
                return;
            }
        }
        if (old.first.kind == INPUT_TOUCH && !old.handled &&
            (input.kind == INPUT_CANCEL || (!emitted && input.kind == INPUT_UP))) {
            script_result(d,script_touch(d->script,true,0,0));
            return;
        }
        if (emitted && event.type >= EV_SWIPE_LEFT && event.type <= EV_SWIPE_DOWN) {
            event.x = old.last.x;
            event.y = old.last.y;
            d->last_input = d->now;
            script_result(d,script_swipe(d->script,event,old.first.x,old.first.y));
            return;
        }
        // Scripts can own short page presses. Holding either side always offers an exit.
        // A cancellation or a finger crossing keys must not be mistaken for a hold.
        bool side = old.first.kind==INPUT_PREV || old.first.kind==INPUT_NEXT;
        bool held = input.kind==old.first.kind && !g->handled;
        if (side && !old.handled && (held || emitted) && d->now-old.start>=500 &&
            script_owns_keys(d->script)) {
            if (held) g->handled = true;
            d->last_input = d->now;
            script_result(d,RD_END);
            return;
        }
    }
    if (emitted) device_event(d,event);
}

static int body_rotation(const Device *d)
{
    return d->ui.route==UI_READER && !d->ui.panel && !d->sleeping && !d->lock.locked &&
           !d->model.opening && !study_active(d) ? d->model.reader_rotation : 0;
}

static SharedEvent reader_event(SharedEvent e, int rotation)
{
    if (!rotation || e.type>EV_SWIPE_DOWN) return e;
    Point p = panel_point((Point){e.x,e.y},4-rotation);
    e.x = p.x;
    e.y = p.y;
    // Transform the screen gesture into the unrotated reader's frame.
    static const SharedEventType inverse[] = { EV_SWIPE_DOWN, EV_SWIPE_UP, EV_SWIPE_LEFT, EV_SWIPE_RIGHT };
    if (e.type>=EV_SWIPE_LEFT)
        for (int j=0; j<rotation; ++j) e.type = inverse[e.type-EV_SWIPE_LEFT];
    return e;
}

static SharedEvent mapped_event(Device *d, SharedEvent event)
{
    Ui *u = &d->ui;
    if (!u->panel && !u->selecting && !d->model.transferring &&
        event.type==EV_SWIPE_DOWN && (unsigned)event.y<48) event.type = EV_QUICK;
    if (!u->panel && (u->route==UI_READER || u->route==UI_KEYS_TEST)) {
        int i = event.type==EV_PREV ? 0 : event.type==EV_RECENT ? 1 : event.type==EV_NEXT ? 2 : -1;
        if (i>=0) event.type = d->model.keys[i];
    } else if ((event.type==EV_PREV || event.type==EV_NEXT) &&
               (u->panel || u->route!=UI_HOME)) {
        // Outside the book the side keys unwind exactly one layer. Swipes still paginate.
        event.type = EV_BACK;
    }
    return reader_event(event,body_rotation(d));
}

// Resolve hits against the just-presented frame. Never stage a write or a confirmation.
static __attribute__((noinline)) SharedAction preview_event(Device *d, SharedEvent event)
{
    Ui copy = d->ui;
    return ui_handle(&copy,&d->model,mapped_event(d,event));
}

bool device_turn_hit(Device *d, SharedEvent event)
{
    return !study_active(d) && d->ui.route==UI_READER && !d->ui.panel && !d->study.returnable && preview_event(d,event).type==ACT_TURN;
}

unsigned device_captured(Device *d, const SharedEvent *events, unsigned count)
{
    Ui *u = &d->ui;
    if (study_active(d) || !d->display->valid || d->sleeping || d->lock.locked || d->prompt || d->model.file_busy ||
        d->model.transferring || d->model.opening || d->model.usb_active || d->scan_requested ||
        !d->library) return 0;
    if (d->script) {
        if (!count || !script_active(d) || !script_capture_safe(d->script)) return 0;
        SharedEvent e=events[0];
        if (e.type!=EV_TAP && e.type!=EV_PREV && e.type!=EV_NEXT && e.type!=EV_BACK) return 0;
        return device_event(d,e)==RD_OK;
    }
    // Accept only a navigation-only Back from the hold buffer, at most once.
    if (count && (events[0].type==EV_PREV || events[0].type==EV_NEXT) &&
        mapped_event(d,events[0]).type==EV_BACK) {
        if (preview_event(d,events[0]).type!=ACT_NONE) return 0;
        return device_event(d,events[0])==RD_OK;
    }
    if (u->selecting || (u->panel && u->panel!=UI_MENU)) return 0;
    if (u->route!=UI_HOME && u->route!=UI_DESK && u->route!=UI_READER && u->route!=UI_SHELF &&
        !(u->route==UI_APPS && !u->tab && u->arrange<0)) return 0;
    int step = 0;
    unsigned i = 0;
    while (i<count) {
        SharedEvent event = events[i];
        if (event.type==EV_LONG_PRESS || event.type==EV_RECENT) break;
        SharedAction a = preview_event(d,event);
        if (a.type==ACT_TURN && u->route==UI_READER && !u->panel) {
            if (step && step!=a.value) break;
            step = a.value;
        } else if (i || (a.type!=ACT_NONE && a.type!=ACT_OPEN_BOOK && a.type!=ACT_CLOSE_BOOK)) break;
        if (device_event(d,event)) break;
        ++i;
        if (!step) break;
    }
    return i;
}

int device_event(Device *d, SharedEvent event)
{
    d->last_input = d->now;
    d->auto_deadline = 0;
    if (d->sleeping) {
        d->sleeping = false;
        d->dirty = true;
        return RD_OK;
    }
    if (d->model.file_busy) {
        if (event.type == EV_BACK || event.type == EV_HOME ||
            event.type == EV_PREV || event.type == EV_NEXT) manage_cancel(d,false);
        return RD_OK;
    }
    if (d->lock.locked) {
        if (lock_input(&d->lock,event,d->now)) {
            d->dirty = true;
            if (!d->lock.locked) {
                d->model.pin_set = d->lock.required;
                if (d->lock.saved) device_notice(d,d->lock.required ? "锁屏密码已更新" : "锁屏密码已移除");
            }
        }
        return RD_OK;
    }
    if (d->prompt) return app_prompt_event(d,event);
    if (script_active(d)) {
        if (event.type == EV_RECENT) return device_action(d,(SharedAction){ .type=ACT_REFRESH });
        if (event.type == EV_HOME) {
            script_result(d,RD_END);
            ui_home(&d->ui);
            return RD_OK;
        }
        if ((event.type == EV_NEXT || event.type == EV_PREV) && !script_owns_keys(d->script))
            return script_result(d,RD_END);
        int result=script_result(d,script_event(d->script,event));
        if (!result && script_take_wifi(d->script)) return request_wifi(d);
        return result;
    }
    Ui *u = &d->ui;
    if (study_event(d,study_active(d) ? event : mapped_event(d,event))) {
        if (d->book && d->dirty) bind_page(d);
        return RD_OK;
    }
    unsigned before = u->rows | u->gallery_rows << 1 | u->by_name << 2 |
                      u->reverse_taps << 3 | u->show_battery << 4 | u->source << 5;
    int order[6];
    memcpy(order,u->app_order,sizeof(order));
    UiRoute origin = u->route;
    if (origin==UI_HOME && event.type==EV_TAP && event.y>=294 && event.y<646 &&
        d->display->valid && d->home_shown!=ui_home_book(&d->model)) {
        d->dirty = true;
        return RD_OK;
    }
#ifdef PICO_USB_MSC
    bool usb_confirmed = u->panel==UI_USB_CONFIRM && u->tab==2 && event.type==EV_TAP;
#endif
    bool quick = u->panel==UI_QUICK;
    bool picker = u->wifi_return;
    SharedAction a = ui_handle(u,&d->model,mapped_event(d,event));
    if (quick && a.type==ACT_NET && a.index==NET_ENABLE && a.value) return request_wifi(d);
    bool wifi_before = origin==UI_WIFI || origin==UI_WIFI_JOIN || origin==UI_WIFI_INFO;
    bool wifi_after = u->route==UI_WIFI || u->route==UI_WIFI_JOIN || u->route==UI_WIFI_INFO;
    if (origin==UI_GET_FONT && u->route!=origin && u->route!=UI_WIFI &&
        !d->font_job && d->model.font_state!=FONT_SYNC) {
        if (u->route==UI_FONTS && d->model.font_state==FONT_INSTALLED) u->selected = -1;
        d->model.font_state = FONT_IDLE;
    }
    if (wifi_before && !wifi_after && d->script) {
        if (event.type==EV_HOME) script_result(d,RD_END);
        else script_invalidate(d->script);
        d->dirty=true;
    }
    if (wifi_before && !wifi_after && !d->model.net.connected) {
        if (picker && d->wifi_started && d->network)
            d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_ENABLE});
        else if (d->model.net.connecting && d->network)
            d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_DISCONNECT});
        if (d->network) d->network(d,&(SharedAction){.type=ACT_NET,.index=NET_SYNC});
        if (d->model.font_state==FONT_WIFI) download_font(d,0);
    }
    if (d->model.onboarding && u->route==UI_HOME) u->route = UI_WELCOME;
    if (origin==UI_BLE && u->route!=UI_BLE && d->pager_action) d->pager_action(BLE_LEAVE,0);
    if (a.type == ACT_TRANSFER && a.value &&
        ((origin != UI_TRANSFER && origin != UI_IMPORT) || event.type != EV_TAP)) return RD_RANGE;
#ifdef PICO_USB_MSC
    if (a.type==ACT_TRANSFER && a.value==1 && a.index==3) {
        if (!usb_confirmed || !d->library || !d->model.sd_ready || d->model.transferring ||
            d->scan_requested || d->book || d->script || d->font_job || d->model.file_busy ||
            d->model.opening || d->usb_requested || !d->model.usb_available) return RD_RANGE;
        catalog_pause(d->library);
        d->dirty = true;
        if (sync_all(d) || d->pending_save || !pause_radios(d)) return RD_IO;
        d->usb_requested = true;
        return RD_OK;
    }
#endif
    if (d->model.transferring && u->route != UI_TRANSFER && u->route != UI_IMPORT)
        transfer(d,0);
    unsigned after = u->rows | u->gallery_rows << 1 | u->by_name << 2 |
                     u->reverse_taps << 3 | u->show_battery << 4 | u->source << 5;
    if (before != after || memcmp(order,u->app_order,sizeof(order))) d->pending_save = true;
    d->dirty |= ui_dirty(u).h > 0;
    int code = device_action(d,a);
    if (!code && u->route==UI_WIFI && (origin==UI_TIME || origin==UI_GET_FONT) &&
        (a.type==ACT_NET || a.type==ACT_DOWNLOAD)) {
        u->wifi_return=true;
        return request_wifi(d);
    }
    if (code==RD_OK && a.type==ACT_FONT && u->route==UI_FONTS && u->depth>0 &&
        u->stack[u->depth-1].route==UI_READER) ui_handle(u,&d->model,(SharedEvent){.type=EV_BACK});
    return code;
}

static void calendar(Device *d, time_t clock, int elapsed)
{
    SharedModel *m = &d->model;
    Preferences *p = &d->prefs;
    if (clock < 946684800) {
        m->year = 0;
        m->lunar = "";
        return;
    }
    time_t local = clock + 8 * 3600;
    struct tm tm;
    if (!gmtime_r(&local,&tm)) return;
    int day = local / 86400;
    if (m->day != tm.tm_mday || m->month != tm.tm_mon + 1 || m->year != tm.tm_year + 1900) {
        lunar_date(day,d->lunar);
        m->lunar = d->lunar;
    }
    m->year = tm.tm_year + 1900;
    m->month = tm.tm_mon + 1;
    m->day = tm.tm_mday;
    m->weekday = (tm.tm_wday + 6) % 7;
    m->hour = tm.tm_hour;
    m->minute = tm.tm_min;
    if (p->week != day - m->weekday) {
        p->week = day - m->weekday;
        memset(p->reading,0,sizeof(p->reading));
    }
    if (elapsed > 0) {
        int32_t *sum = &p->reading[m->weekday];
        if (*sum < 0 || *sum > 86400000) *sum = 0;
        *sum += elapsed;
        unsigned slot=day%93;
        if (p->history[slot].day!=day) {
            p->history[slot].day=day;
            p->history[slot].ms=0;
        }
        uint32_t ms=p->history[slot].ms;
        p->history[slot].ms=ms<86400000 && (uint32_t)elapsed<86400000-ms ? ms+elapsed : 86400000;
        if (p->last != day) {
            p->streak = p->last == day - 1 && p->streak < 100000 ? p->streak + 1 : 1;
            p->last = day;
        }
        d->pending_save = true;
    }
    for (int j=0; j<7; ++j) {
        int ms = p->reading[j];
        if (ms<0 || ms>86400000) ms=0;
        m->week_mins[j] = ms/60000;
        m->daily_seconds[j] = ms && ms<1000 ? 1 : ms/1000;
    }
    m->streak_days = p->last >= day - 1 ? p->streak : 0;
}

static void poll_radios(Device *d)
{
    SharedModel *m = &d->model;
    bool active = d->library && !d->sleeping && !d->lock.locked && !m->usb_active &&
                  !d->scan_requested && !m->transferring;
    if (active && d->network) {
        bool connected = m->net.connected;
        d->network(d,NULL);
        if (!connected && m->net.connected && ui_wifi_connected(&d->ui,m)) {
            if (d->gesture.first.kind) d->gesture.handled=true;
            if (d->script) script_invalidate(d->script);
            d->dirty=true;
        }
    }
    if (!d->pager_poll) return;
    bool reading = active && d->book && !study_active(d) && !d->script && !m->file_busy && !m->opening &&
                   d->ui.route==UI_READER && !d->ui.panel && !m->net.enabled;
    if (d->pager_pause) d->pager_pause(!active || m->net.enabled);
    BleView view = {0};
    int turn = d->pager_poll(&view,reading);
    if (memcmp(&m->ble,&view,sizeof(view))) {
        m->ble = view;
        m->bluetooth = view.connected;
        if (active) d->dirty = true;
    }
    if (reading && (turn==1 || turn==-1)) {
        d->last_input = d->now;
        device_action(d,(SharedAction){.type=ACT_TURN,.value=turn});
    }
}

static bool visible_cover(Device *d)
{
    Ui *u=&d->ui;
    Catalog *c=d->library;
    if (u->panel || c->cover_pos>=c->count) return false;
    if (u->route==UI_HOME) {
        int i=d->home_shown;
        return (unsigned)i<(unsigned)c->count && c->book[i].timestamp && catalog_focus(c,i);
    }
    if (u->route!=UI_SHELF || u->shown_revision!=d->model.catalog_revision ||
        u->shown_count<=0 || u->shown_count>c->count || (unsigned)u->page>=UI_MAX_BOOKS) return false;
    int n=u->rows ? 5 : 9;
    for (int j=u->page*n;j<u->shown_count && j<(u->page+1)*n;++j)
        if (catalog_focus(c,u->order[j])) return true;
    return false;
}

void device_tick(Device *d, int64_t ms, time_t clock)
{
    if (ms < d->now) return;
    if (!d->sleeping && !d->lock.locked) d->radio_quiet = false;
    if ((d->sleeping || d->lock.locked) && !d->radio_quiet)
        d->radio_quiet = pause_radios(d);
    if (d->lock.locked || d->model.file_busy) poll_radios(d);
    if (d->model.transferring && d->transfer) {
        d->now = ms;
        d->transfer(d,-1);
    }
    if (d->model.file_busy) {
        d->now = ms;
        manage_step(d);
        return;
    }
    if (d->lock.locked) {
        if (ms >= d->lock.retry && d->now < d->lock.retry) d->dirty = true;
        if (ms - d->last_input >= 60000 && !d->sleeping) {
            lock_arm(&d->lock);
            d->dirty = d->sleeping = true;
        }
        d->now = ms;
        return;
    }
    // An active import may finish the current chapter before idle sleep.
    if (script_active(d) && !d->sleeping && script_downloading_book(d->script))
        d->last_input=ms;
    int64_t deadline = d->model.sleep_minutes ? d->last_input + d->model.sleep_minutes * 60000LL : INT64_MAX;
    int64_t end = ms < deadline ? ms : deadline;
    int64_t delta = d->ui.route == UI_READER && !study_active(d) && !d->ui.panel && !d->sleeping && end > d->now ? end - d->now : 0;
    if (clock/60!=d->clock/60 && !d->sleeping && !d->lock.locked && script_active(d)) {
        script_status_changed(d->script);
        d->dirty=true;
    }
    if (clock / 60 != d->clock / 60 && !d->sleeping && !d->script &&
        (d->ui.route!=UI_READER || d->ui.panel ||
         (!d->model.pure && d->model.style.footer && d->ui.show_battery))) d->dirty = true;
    // Accrue monotonic time up to the idle deadline, never a wall-clock jump.
    // Process the old day first, even when the new week starts at the exact endpoint.
    if (delta > 0 && d->clock >= 946684800) {
        if (delta > 86400000) delta = 86400000;
        int64_t wall = (clock-d->clock)*1000;
        int64_t span = ms - d->now;
        int64_t until_midnight = (86400 - (d->clock + 8*3600)%86400) * 1000;
        if (wall >= 0 && wall-span > -1000 && wall-span < 1000 && delta > until_midnight) {
            calendar(d,d->clock,(int)until_midnight);
            calendar(d,d->clock+until_midnight/1000,(int)(delta-until_midnight));
        } else calendar(d,d->clock,(int)delta);
    }
    d->clock = clock;
    d->now = ms;
    if (script_active(d) && !d->sleeping && !d->lock.locked) {
        if (!script_result(d,script_tick(d->script)) && script_take_wifi(d->script))
            request_wifi(d);
    }
    calendar(d,clock,0);
    poll_radios(d);
    if (!d->sleeping) poll_download(d);
    if (d->font_job) return;
    if (rd_fingerprint_pending(d->book) && !d->sleeping && !d->scan_requested &&
        !d->gesture.first.kind && !d->dirty && ms-d->last_input>=250) {
        int status=rd_fingerprint_step(d->book,4);
        if (status==RD_OK) status=rd_save(d->book);
        if (status<0) device_notice(d,"保存失败，请检查存储设备");
    }
    if (d->library && !d->script && !d->book && !d->sleeping && !d->model.transferring &&
        !d->scan_requested && !d->gesture.first.kind && !d->dirty && ms-d->last_input >= 250) {
        bool visible=visible_cover(d);
        int previous=d->library->cover_pos;
        bool changed = catalog_step(d->library,&d->sources,d->media_generation);
        if (changed && visible) {
            if (d->ui.route==UI_HOME) d->catalog_redraw=0;
            else if (!d->catalog_dirty) d->catalog_redraw=ms+400;
        } else if (previous!=d->library->cover_pos && !d->ui.panel)
            changed=false; // No display update for off-screen cover work.
        if (d->model.pending_book_plus_one && d->library->history_pos) {
            d->model.pending_book_plus_one = 0;
            changed = true;
        }
        if (changed && d->ui.route==UI_HOME && d->home_shown!=ui_home_book(&d->model))
            d->catalog_redraw = 0;
        d->catalog_dirty |= changed;
        if (d->model.history_pending && d->library->history_pos >= d->library->history_count) {
            d->model.history_pending = false;
            d->catalog_dirty = true;
        }
        if (d->catalog_dirty && ms >= d->catalog_redraw) {
            d->catalog_redraw = ms + 2500;
            d->catalog_dirty = false;
            d->dirty = true;
        }
    }
    if (*d->model.notice && ms >= d->notice_until) device_notice(d,"");
    if (ms >= deadline && !d->sleeping) device_action(d,(SharedAction){ .type=ACT_SLEEP });
    else if (ms - d->last_save >= 30000 && !d->sleeping && !d->model.transferring &&
             !rd_fingerprint_pending(d->book)) sync_all(d);

    study_tick(d);
    if (study_active(d) || !d->book || !d->model.auto_seconds || d->auto_stopped || d->ui.route!=UI_READER ||
        d->ui.panel || d->sleeping || d->lock.locked || d->gesture.first.kind || !d->display->valid)
        d->auto_deadline = 0;
    else if (!d->auto_deadline) d->auto_deadline = ms + 1000LL*d->model.auto_seconds;
    else if (ms >= d->auto_deadline) {
        int code = device_action(d,(SharedAction){.type=ACT_TURN,.value=1});
        if (code) d->auto_stopped = true;
    }
}

// The UI task borrows the existing font cache for one line between input polls.
// No concurrent SD access, speculative progress saves or second reader instance.
typedef struct PageWarm {
    RdPage page;
    RdStyle style;
    int lines;
    uint8_t *target;
    uint8_t frame[FRAME_BYTES];
} PageWarm;

static bool text_page(const Device *d)
{
    const SharedModel *m=&d->model;
    return d->book && !study_active(d) && !d->study.returnable && d->ui.route==UI_READER && !d->ui.panel && !d->script &&
           !d->sleeping && !d->lock.locked && !m->opening && !m->file_busy && !*m->notice &&
           m->page && !m->page->illustration[0] && !m->page->illustration2[0] &&
           m->page->line_count>0;
}

bool device_prepaint(Device *d)
{
    if (d->dirty || d->gesture.first.kind || d->scan_requested || !d->display->valid ||
        !d->shown_text || !text_page(d) || d->now-d->last_input<120) return false;
    if (!d->warm) {
#ifdef ESP_PLATFORM
        if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<sizeof(PageWarm)+768*1024) return false;
        d->warm=heap_caps_malloc(sizeof(PageWarm),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
        d->warm=malloc(sizeof(PageWarm));
#endif
        if (!d->warm) return false;
        d->warm->target=d->warm->frame;
        d->warm->lines=0;
    }
    PageWarm *w=d->warm;
    if (!w->lines) {
        if (rd_peek_next(d->book,&w->page) || w->page.line_count<1) {
            w->lines=-1;
            return false;
        }
        w->style=d->model.style;
    }
    if (w->lines<0 || w->lines>=w->page.line_count) return false;
    uint8_t *current=raster_swap(d->raster,w->target);
    UiCanvas canvas=raster_canvas(d->raster);
    ui_reader_slice(&d->ui,&canvas,&d->model,&w->page,w->lines,w->lines+1,false);
    raster_swap(d->raster,current);
    ++w->lines;
    return true;
}

static int resume_page(Device *d)
{
    PageWarm *w=d->warm;
    const RdPage *p=d->model.page;
    if (!w || w->lines<1 || !d->display->fast_text ||
        w->page.chapter_index!=p->chapter_index || w->page.chapter_offset!=p->chapter_offset ||
        w->page.rotation!=p->rotation || w->page.bookmarked!=p->bookmarked ||
        w->page.line_count!=p->line_count || strcmp(w->page.title,p->title) ||
        strcmp(w->page.book_title,p->book_title) || memcmp(&w->style,&d->model.style,sizeof(w->style)) ||
        memcmp(w->page.lines,p->lines,w->lines*sizeof(RdLine))) return 0;
    w->target=raster_swap(d->raster,w->target);
    return w->lines;
}

DisplayResult device_draw(Device *d)
{
    if (!d->dirty || d->failures >= 3 || d->now < d->retry_after) return DISPLAY_IDLE;
    bool text=text_page(d);
    if (!text) discard_warm(d);
    d->display->turn=d->turned && d->ui.route==UI_READER && !d->ui.panel;
    d->display->fast_text=d->display->turn && text && d->shown_text;
    d->display->overlay=d->shown_panel || d->ui.panel;
    d->heated_lines=resume_page(d);
    if (d->warm) d->warm->lines=0;
    d->turned=false;
    raster_set_rotation(d->raster,body_rotation(d));
    raster_system_ui(d->raster,!d->font_job && !d->lock.locked && !d->model.opening &&
                     !d->model.transferring && !d->model.usb_active);
    raster_use_book_font(d->raster,d->model.embedded_font &&
                         (d->ui.route==UI_READER || d->ui.route==UI_FONTS) &&
                         !d->sleeping && !d->lock.locked);
    UiCanvas c = raster_canvas(d->raster);
    if (d->script && (d->sleeping || d->lock.locked)) script_invalidate(d->script);
    if (d->sleeping) {
        d->model.pin_set = d->lock.required;
        if (!standby_draw(d,&c)) ui_sleep(&d->ui,&c,&d->model);
    } else if (d->lock.locked) lock_draw(&d->lock,&c,d->now);
    else if (study_active(d)) study_draw(d,&c);
    else if (d->prompt) app_prompt_draw(d,&c);
    else if (script_active(d)) {
        int mode = 0;
        UiDirty box = script_region(d->script,&mode);
        if (mode == 2 && box.w == UI_WIDTH && box.h == UI_HEIGHT) d->force = true;
        raster_set_clip(d->raster,box);
        int status = script_draw(d->script,&c);
        raster_set_clip(d->raster,(UiDirty){0});
        if (script_result(d,status)) {
            raster_system_ui(d->raster,true);
            ui_draw(&d->ui,&c,&d->model);
        }
    } else if (d->heated_lines)
        ui_reader_slice(&d->ui,&c,&d->model,d->model.page,d->heated_lines,d->model.page->line_count,true);
    else ui_draw(&d->ui,&c,&d->model);
    if (d->study.returnable && !d->sleeping && !d->lock.locked && !study_active(d) &&
        d->ui.route==UI_READER && !d->ui.panel && d->book) {
        c.fill(c.ctx,0,0,214,76,15);
        c.text(c.ctx,32,23,174,26,0,"返回原文");
    }
    d->dirty = false;
    DisplayResult r = display_update(d->display,raster_pixels(d->raster),d->model.refresh_pages,d->force);
    d->force = false;
    if (r!=DISPLAY_ERROR && !d->sleeping && !d->lock.locked) {
        if (study_active(d)) d->study.shown=true;
        if (d->prompt) app_prompt_shown(d);
        if (script_active(d)) script_shown(d->script);
    }
    if (r == DISPLAY_ERROR) {
        d->dirty = true;
        d->retry_after = d->now + 5000;
        ++d->failures;
    } else {
        d->failures = 0;
        d->shown_text=text;
        d->shown_panel=d->ui.panel!=UI_CLOSED;
        if (d->ui.route==UI_HOME && !d->sleeping && !d->lock.locked && !d->script && !d->model.opening) {
            int target = ui_home_book(&d->model);
            if (d->home_shown!=target && d->gesture.first.kind==INPUT_TOUCH) d->gesture.handled = true;
            d->home_shown = target;
        }
    }
    return r;
}
