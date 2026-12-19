#include "view.h"

// Four luminance levels, most significant pixel first. Adjacent rows share a byte.
void coast_print(View *v, int top) {
    if (!v->c) return;
    static const uint8_t image[]={
#include "../spec/assets/coast.inc"
    };
    _Static_assert(sizeof(image)==342*178/4,"coast bitmap dimensions");
    for (int y=0;y<178;y++) {
        int start=0, shade=3;
        for (int x=0;x<=342;x++) {
            int pos=y*342+x;
            int pixel=x==342 ? 3 : (image[pos/4]>>(6-2*(pos%4)))&3;
            if (pixel==shade) continue;
            if (shade!=3) fill(v,2*start,top+2*y,2*(x-start),2,shade*5);
            start=x;
            shade=pixel;
        }
    }
}

static void welcome(View *v) {
    icon(v,61,41,36,"book");
    battery(v,28);
    label(v,40,153,604,84,0,"小纸 Pico");
    label(v,42,267,604,30,M,"翻 开 新 的 一 页");
    coast_print(v,370);
    label(v,40,797,604,39,0,"初次见面");
    label(v,40,871,604,28,M,"内置字体可以离线阅读。");
    label(v,40,917,604,28,M,"也可以先联网，下载完整中文字体。");
    if (button(v,40,1126,290,"直接使用",false)) emit(v,ACT_WELCOME,0,1);
    if (button(v,354,1126,290,"开始设置",true)) {
        push(v,UI_GET_FONT);
        emit(v,ACT_STORAGE,0,0);
    }
}

static void download(View *v) {
    const SharedModel *m=v->m;
    int state=m->font_state, pct=bound(m->font_progress,0,100);
    const char *status_text=state==FONT_VERIFY ? "正在校验字体" : state==FONT_SYNC ?
        "正在校准网络时间" : state==FONT_CANCEL ? "正在取消" :
        state==FONT_WIFI ? "等待连接 Wi-Fi" : "正在下载";
    status(v,false);
    label(v,40,97,604,42,0,"下载字体");
    label(v,40,325,604,37,0,"寒蝉端黑体");
    char value[40];
    snprintf(value,sizeof value,"%d",pct);
    label(v,36,401,340,189,UI_CLOCK,value);
    label(v,45+min_i(302,measure(v,189,UI_CLOCK,value)),496,150,65,0,"%");
    progress(v,40,632,604,pct*10);
    label(v,40,670,392,27,0,status_text);
    snprintf(value,sizeof value,"%.1f / 16.3 MB",16.3*pct/100);
    label(v,420,671,224,25,R|M,value);
    label(v,40,786,604,27,M,"请保持网络连接，不要拔出 TF 卡。");
    if (state!=FONT_CANCEL && button(v,197,1126,290,"取消下载",false))
        emit(v,ACT_DOWNLOAD,0,0);
}

static void font_sample(View *v, const char *status_text, bool local) {
    int face=v->m->font_state==FONT_INSTALLED ? UI_SAMPLE : 0;
    outline(v,40,226,162,162,2,10);
    fill(v,120,228,2,158,13);
    fill(v,42,306,158,2,13);
    label(v,42,248,158,118,C|face,"永");
    label(v,237,261,406,37,0,"寒蝉端黑体");
    label(v,237,327,406,25,M,status_text);
    fill(v,40,452,604,2,13);
    label(v,40,523,604,53,face,"行到水穷处，");
    label(v,40,613,604,53,face,"坐看云起时。");
    label(v,40,741,604,25,M,"王维 《终南别业》");
    fill(v,40,823,604,2,13);
    label(v,40,877,604,27,M,local ? "用于正文阅读，系统字体保持不变。" : "内置字体已覆盖常用汉字。");
    label(v,40,923,604,27,M,local ? "以后可以在「字体册」中更换。" : "下载完整版可显示更多生僻字。");
}

void onboarding(View *v) {
    const SharedModel *m=v->m;
    if (v->u->route==UI_WELCOME) {
        welcome(v);
        return;
    }
    int state=m->font_state;
    bool ready=state==FONT_INSTALLED;
    if (state==FONT_WIFI || state==FONT_SYNC || state==FONT_DOWNLOADING ||
        state==FONT_CANCEL || state==FONT_VERIFY) {
        download(v);
        return;
    }
    heading(v,"阅读字体",-1);
    if (tap(v,28,75,88,85)) {
        back(v);
        return;
    }
    bool local=m->sd_ready && (ready || m->font_present);
    bool room=m->sd_ready && m->sd_free>=17000000;
    if (state==FONT_FAILED || (!room && !local)) {
        bool failed=state==FONT_FAILED;
        icon(v,342,452,84,failed ? "info" : "files");
        label(v,40,551,604,36,C,failed ? "字体安装未完成" :
              m->sd_ready ? "存储空间不足" : "未检测到 TF 卡");
        const char *reason=failed && *str(m->font_error) ? m->font_error :
            !m->sd_ready ? "插卡后可重新检测，也可先使用内置字体。" :
            !room ? "请至少留出 17 MB 可用空间。" : "请检查网络和存储卡后重试。";
        lines(v,60,639,564,27,C|M,reason);
    } else {
        const char *note=ready ? "已下载并校验" : local ? "已在存储卡上找到" : "16.3 MB    ·    存入 TF 卡";
        font_sample(v,note,local);
    }
    if (button(v,40,1126,290,m->onboarding ? "使用内置" : "返回字体册",false)) {
        if (m->onboarding) emit(v,ACT_WELCOME,0,1);
        else back(v);
        return;
    }
    const char *go=local ? "应用并进入" : !room ? "重新检测" :
        state==FONT_FAILED ? "重新下载" : "下载字体";
    if (!button(v,354,1126,290,go,true)) return;
    if (local) emit(v,ACT_DOWNLOAD,0,ready ? 3 : 2);
    else if (!room) emit(v,ACT_STORAGE,0,0);
    else {
        if (!m->net.connected) push(v,UI_WIFI);
        emit(v,ACT_DOWNLOAD,0,1);
    }
}
