// No real devices. CD and key events arrive on a deterministic clock.
#include <assert.h>
#include <errno.h>
#include <string.h>
#include "device.h"
#include "factory/components/read_pico/include/read_pico_sd.h"

enum { ESP_ERR_INVALID_STATE=1, ESP_ERR_NOT_FOUND, ESP_ERR_NOT_FINISHED, ESP_ERR_INVALID_ARG };
#define portENTER_CRITICAL(x)
#define portEXIT_CRITICAL(x)
#define vTaskDelay(x)
static bool media_invalidated;
static int probe_state=2;
static read_pico_sd_info_t cached_info = {.present=true,.mounted=true};
static int board, polls, drop_at, key_at, elapsed;
static int64_t now_us;
static int64_t esp_timer_get_time(void) { return now_us += elapsed * 1000; }
static bool read_pico_sd_present(void) { return !drop_at || polls != drop_at; }
static bool board_key(int *b, bool sleep, int64_t now) { return ++polls == key_at; }
static Input board_sample(int *b) { return (Input){0}; }
typedef struct { Catalog *value; bool present, mounted; } Publication;
#include "poll.inc"

#undef fopen
static int attempts;
static bool fail_once, fail_read;
FILE *test_open(const char *path,const char *mode)
{
    const char *base = strrchr(path,'/');
    if (fail_read && base && strstr(base,".txt") && !strcmp(mode,"rb")) {
        fail_read=false;
        errno=EIO;
        return NULL;
    }
    if (base && strlen(base+1)==50 && !strcmp(mode,"wb")) {
        ++attempts;
        if (fail_once) {
            fail_once=false;
            errno=EIO;
            return NULL;
        }
    }
    return fopen(path,mode);
}

static void status(Device *d, int i, bool cleared)
{
    RdHistory h;
    assert(!rd_lookup(d->sources.cache,d->model.books[i].path,&h));
    assert(h.cleared==cleared && h.chapter_index==(cleared ? 0 : 1));
    assert(!h.finished && (cleared ? !h.progress : h.progress>0));
}

static void batch(Device *d)
{
    d->ui.selection[0]=7;
    assert(!device_action(d,(SharedAction){.type=ACT_BATCH_CLEAR,.value=1}));
    assert(d->model.file_busy);
}

static void reset_card(Device *d)
{
    device_removed(d);
    assert(!d->scan_requested);
    media_invalidated=false;
    cached_info=(read_pico_sd_info_t){.mounted=true,.present=true};
    drop_at=polls=0;
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.book_count==3);
}

int main(int argc, char **argv)
{
    Device *d=device_create(NULL,NULL);
    assert(argc==2 && d && sources_init(&d->sources,argv[1],NULL));
    reset_card(d);
    d->cancel_open=poll_open;
    d->model.reader_rotation=3;
    d->model.pure=true;
    int anchor=0;
    for (int i=0; i<3; ++i) {
        assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=i}));
        assert(!device_action(d,(SharedAction){.type=ACT_CHAPTER,.index=1}));
        assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=4}));
        anchor=d->model.page->chapter_offset;
        assert(anchor>0);
        assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
        status(d,i,false);
    }
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(d->model.page->rotation==3 && d->model.page->chapter_offset==anchor);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));

    SharedAction clear={.type=ACT_CLEAR_PROGRESS}, finish={.type=ACT_FINISHED,.value=1};
    elapsed=16;
    attempts=polls=0;
    key_at=3; // interrupt the content check
    assert(device_action(d,finish)==RD_CANCEL && polls==3 && !attempts);
    polls=0;
    assert(device_action(d,clear)==RD_CANCEL && polls==3 && !attempts);
    assert(!d->book && !d->model.opening && !d->scan_requested);
    status(d,0,false);

    // Freeze time. Only the initial and final unthrottled samples can run.
    elapsed=polls=0;
    key_at=2;
    assert(device_action(d,clear)==RD_CANCEL && polls==2 && !attempts);
    status(d,0,false);
    key_at=0;
    fail_once=true;
    int previous=d->model.books[0].permille;
    assert(device_action(d,clear)==RD_IO && attempts==1 && !fail_once);
    assert(d->model.books[0].permille==previous && strstr(d->model.books[0].last_chapter,"江畔"));
    status(d,0,false);

    // Removal is observed for a single sample. Reinsertion cannot clear the latch.
    Publication active={d->library,true,true};
    for (int i=1; i<=2; ++i) {
        polls=attempts=0;
        drop_at=i;
        assert(device_action(d,finish)==RD_CANCEL && !attempts);
        ++polls;
        assert(read_pico_sd_present() && d->scan_requested && media_changed(&active));
        assert(media_invalidated);
        reset_card(d);
        status(d,0,false);
    }
    fail_read=true;
    drop_at=2;
    assert(device_action(d,clear)==RD_CANCEL && !attempts && !fail_read);
    assert(d->scan_requested && media_invalidated);
    reset_card(d);
    status(d,0,false);
    polls=attempts=0;
    drop_at=2;
    batch(d);
    manage_step(d);
    assert(!d->model.file_busy && d->scan_requested && !attempts);
    reset_card(d);
    for (int i=0; i<3; ++i) status(d,i,false);
    batch(d);
    manage_step(d);
    assert(d->model.file_busy && attempts==1 && strstr(d->model.books[0].last_chapter,"岸边"));
    key_at=polls+1;
    manage_step(d);
    assert(!d->model.file_busy && !d->files.job && attempts==1);
    for (int i=0; i<3; ++i) status(d,i,i==0);

    SharedBook *b=&d->library->book[1];
    RdPage page={0};
    strcpy(page.author,"old author");
    catalog_update(b,&page);
    *page.author=0;
    catalog_update(b,&page);
    assert(!*b->author);
    key_at=0;
    assert(!device_action(d,finish) && d->model.books[0].finished);
    device_destroy(d);
    puts("media tests passed: removal latch, cancellation, one-shot journal failure, batch recovery, layout and labels");
}
