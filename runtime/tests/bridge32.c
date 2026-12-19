// ESP-IDF/QEMU or host. Run the same closures through repeated compacting GC.
#include <assert.h>
#include "runtime.c"

static const char program[] =
    "function createApp(sdk){"
    " var n=0, id=sdk.tasks.delay(600000);"
    " return {onEvent:function(e){"
    "   if (e.id==='tap') n++;"
    "   if (e.type==='back') return !sdk.tasks.cancel(id);"
    "   if (e.type==='result') {"
    "     if (!e.ok || e.taskId!==1 || e.value!==null) throw new Error('timer');"
    "     id=sdk.tasks.delay(600000);"
    "   }"
    " },"
    " render:function(){return sdk.ui.page({title:'header',children:["
    " sdk.ui.button('tap',String(n)),sdk.ui.qr('https://example.com/login?ticket=Q1')]});}};"
    "}";

static int rendered, modules;
#ifndef ESP_PLATFORM
static uint8_t frame[400][624];
#endif
static void fill(void *ctx,int x,int y,int w,int h,int shade)
{
    (void)ctx;
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=UI_WIDTH && y+h<=UI_HEIGHT);
    if (y>=252 && y<652) {
        assert(x>=30 && x+w<=654 && y+h<=652);
        if (!shade) {
            ++modules;
            assert(x>=30+16 && x+w<=654-16 && y>=252+16 && y+h<=652-16);
        }
#ifndef ESP_PLATFORM
        for (int row=y;row<y+h;++row) memset(frame[row-252]+x-30,shade*17,w);
#endif
    }
}
static void text(void *ctx,int x,int y,int w,int px,int flags,const char *msg)
{
    (void)ctx; (void)x; (void)y; (void)w; (void)px; (void)flags;
    rendered=atoi(msg);
}

void app_main(void)
{
    UiCanvas c={.fill=fill,.text=text};
    for (unsigned i=0;i<6;++i) {
        Script *s=calloc(1,sizeof(*s));
        assert(s);
        s->info.kb=128;
        assert(!launch(s,program));
        modules=0;
        assert(!script_capture_safe(s));
        assert(script_dirty(s) && !script_draw(s,&c) && rendered==0);
        script_shown(s);
        assert(script_capture_safe(s));
        script_status_changed(s);
        UiDirty status=script_region(s,NULL);
        assert(!status.x && !status.y && status.w==684 && status.h==77);
        assert(script_capture_safe(s) && !script_draw(s,&c));
        script_shown(s);
        assert(modules>70);
        modules=0;
        for (int n=1;n<=32;++n) {
            JS_GC(s->ctx);
            assert(!script_event(s,(SharedEvent){EV_TAP,40,176}));
            UiDirty clip=script_region(s,NULL);
            assert(clip.x==40 && clip.y==176 && clip.w==604 && clip.h==76);
            assert(!script_capture_safe(s));
            assert(!script_draw(s,&c) && rendered==n);
            // A press from the previous screen cannot arm a new action.
            assert(!script_touch(s,false,40,176));
            assert(!script_capture_safe(s));
            script_shown(s);
            assert(!script_event(s,(SharedEvent){EV_TAP,40,176}));
            assert(!script_dirty(s));
            assert(script_capture_safe(s));
            assert(!script_touch(s,false,39,176));
            assert(!script_event(s,(SharedEvent){EV_TAP,40,176}));
            assert(!script_dirty(s));
            assert(!script_event(s,(SharedEvent){EV_TAP,644,176}));
            assert(!script_dirty(s));
        }
        assert(s->delay_id==1 && !script_tick(s) && !script_dirty(s));
        s->delay_until=0; // Due before the callback attempts cancellation.
        assert(!script_key(s,1,false));
        assert(!script_tick(s) && s->delay_id==2 && !script_dirty(s));
        assert(!script_tick(s) && !script_dirty(s));
        assert(!modules); // Tapping a button never repaints an unchanged QR.
        script_invalidate(s);
        assert(script_region(s,NULL).h==UI_HEIGHT);
        script_abandon(s);
    }
    puts("BRIDGE_CLOSURE_OK");
}

#ifndef ESP_PLATFORM
int main(int argc, char **argv)
{
    app_main();
    if (argc==2) {
        FILE *output=fopen(argv[1],"wb");
        assert(output && fwrite(frame,1,sizeof(frame),output)==sizeof(frame));
        assert(!fclose(output));
    }
    return 0;
}
#endif
