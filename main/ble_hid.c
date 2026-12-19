// HID over GATT. Input bit offsets are independent for each Report ID.
#include "ble_hid.h"
#include <stdio.h>
#include <string.h>

typedef struct { unsigned page, bits, count, id, minimum; } Global;

static int report(HidMap *m, unsigned id)
{
    for (unsigned i=0; i<m->count; ++i)
        if (m->reports[i].id==id) return i;
    if (m->count==HID_REPORTS) return -1;
    m->reports[m->count].id=id;
    return m->count++;
}

static bool relevant(unsigned page, unsigned usage)
{
    return page==7 || page==9 || page==12 ||
           (page==1 && (usage==0x39 || (usage>=0x90 && usage<=0x93)));
}

bool hid_parse(HidMap *m, const uint8_t *data, size_t n)
{
    memset(m,0,sizeof(*m));
    Global g={0}, stack[4];
    unsigned depth=0, low=0, usages[HID_FIELDS], num=0;
    for (size_t i=0; i<n;) {
        uint8_t tag=data[i++];
        unsigned bytes=tag&3, v=0;
        if (bytes==3) bytes=4;
        if (tag==254 || bytes>n-i) return false;
        for (unsigned j=0; j<bytes; ++j) v|=(uint32_t)data[i++]<<(8*j);
        switch (tag & 0xfc) {
        case 0x04: g.page=v; break;
        case 0x14: g.minimum=v; break;
        case 0x74: g.bits=v; break;
        case 0x84:
            if (!v || v>255) return false;
            g.id=v;
            break;
        case 0x94: g.count=v; break;
        case 0xa4:
            if (depth==4) return false;
            stack[depth++]=g;
            break;
        case 0xb4:
            if (!depth) return false;
            g=stack[--depth];
            break;
        case 0x08:
            if (num==HID_FIELDS) return false;
            usages[num++]=v;
            break;
        case 0x18: low=v; break;
        case 0x80: {
            int r=report(m,g.id);
            if (r<0 || !g.count || g.count>255 || !g.bits || g.bits>32) return false;
            unsigned base=m->reports[r].bits, end=base+g.count*g.bits;
            if (end>HID_BYTES*8) return false;
            m->reports[r].bits=end;
            if ((v&1) || g.bits>16 || g.page>65535) break;
            bool variable=v&2;
            for (unsigned j=0; j<(variable && num ? g.count : 1); ++j) {
                unsigned u=num ? usages[j<num ? j : num-1] : low;
                unsigned page=u>>16 ? u>>16 : g.page;
                u&=65535;
                if (!relevant(page,u)) continue;
                if (m->used==HID_FIELDS) return false;
                m->fields[m->used++]=(HidField){base+j*g.bits,u,page,r,g.bits,
                    variable && num ? 1 : g.count,variable,g.minimum};
            }
            break;
        }
        }
        if (!(tag&12)) low=num=0;
    }
    return m->used && !depth;
}

// Reject chords and incomplete packets. A key must be released before another turn.
uint32_t hid_press(HidMap *m, uint8_t id, const uint8_t *data, size_t n, int64_t now)
{
    unsigned r=0;
    while (r<m->count && m->reports[r].id!=id) ++r;
    if (r==m->count || n!=(m->reports[r].bits+7u)/8) return 0;
    uint32_t code=0;
    for (unsigned i=0; i<m->used; ++i) {
        const HidField *f=&m->fields[i];
        if (f->report!=r) continue;
        for (unsigned j=0; j<f->count; ++j) {
            unsigned start=f->offset+j*f->bits, value=0;
            for (unsigned bit=0; bit<f->bits; ++bit) {
                unsigned p=start+bit;
                value|=((data[p>>3]>>(p&7))&1u)<<bit;
            }
            unsigned u=f->variable ? f->low+j : value;
            if (f->page==1 && u==0x39) {
                unsigned dir=value-f->minimum;
                if (dir>7 || dir%2) continue;
                u=0x90+dir/2;
            } else if (!value || !u || u>65535) continue;
            if (f->page==7 && (u<4 || (u>=224 && u<=231))) continue;
            uint32_t k=((uint32_t)f->page<<16)|u;
            code=code && code!=k ? UINT32_MAX : k;
        }
    }
    bool down=m->reports[r].down;
    m->reports[r].down=code!=0;
    if (!code || code==UINT32_MAX || down || now<m->next) return 0;
    m->next=now+100;
    return code;
}

static const struct {
    uint32_t code[2];
    const char *label[2];
} pairs[]={
    {{0x7004b,0x7004e},{"上翻页","下翻页"}},
    {{0x70050,0x7004f},{"左方向键","右方向键"}},
    {{0x70052,0x70051},{"上方向键","下方向键"}},
    {{0xc00b6,0xc00b5},{"上一曲","下一曲"}},
    {{0xc00e9,0xc00ea},{"音量加","音量减"}},
    {{0x90001,0x90002},{"手柄按键 1","手柄按键 2"}},
    {{0x10090,0x10092},{"手柄上","手柄下"}},
    {{0x10093,0x10091},{"手柄左","手柄右"}},
    {{0x7004b,0x7002c},{"上翻页","空格键"}}
};

static int binding(uint32_t code,uint32_t *opposite,const char **name)
{
    for (unsigned i=0; i<sizeof(pairs)/sizeof(*pairs); ++i)
        for (unsigned j=0; j<2; ++j)
            if (pairs[i].code[j]==code) {
                if (opposite) *opposite=pairs[i].code[1-j];
                if (name) *name=pairs[i].label[j];
                return j+1;
            }
    return 0;
}

int hid_direction(const uint32_t keys[2], uint32_t code)
{
    if (!code) return 0;
    if (keys[0]==code) return 1;
    if (keys[1]==code) return 2;
    int dir=binding(code,NULL,NULL);
    return dir && !keys[dir-1] ? dir : 0;
}

void hid_label(char label[24], uint32_t code)
{
    const char *name=NULL;
    if (!code) name="默认";
    else binding(code,NULL,&name);
    if (name) snprintf(label,24,"%s",name);
    else {
        unsigned page=code>>16;
        snprintf(label,24,"%s %04X",page==7 ? "键盘" : page==12 ? "媒体" :
                 page==9 ? "按键" : "手柄",(unsigned)(code&65535));
    }
}

int hid_command(BleView *v, uint32_t keys[2], int command, int value)
{
    switch (command) {
    case BLE_LEAVE: break;
    case BLE_LEARN:
        if (value<0 || value>2 || (value && !v->connected)) return -1;
        break;
    case BLE_TEST:
        if (value && !v->connected) return -1;
        break;
    case BLE_RESET: keys[0]=keys[1]=0; break;
    case BLE_SWAP: {
        if (!v->conflict || !v->learning || !v->connected || !v->pending_key) return -1;
        int dest=v->learning-1;
        uint32_t previous=keys[dest];
        if (!previous) binding(v->pending_key,&previous,NULL);
        keys[dest]=v->pending_key;
        keys[1-dest]=previous;
        break;
    }
    default: return -1;
    }
    v->conflict=false;
    v->pending_key=0;
    v->learning=command==BLE_LEARN ? value : 0;
    v->testing=command==BLE_TEST && value;
    v->last=0;
    v->key[0]=0;
    return command==BLE_RESET || command==BLE_SWAP;
}

int hid_accept(BleView *v, uint32_t keys[2], uint32_t code)
{
    if (!v->connected || !code || v->conflict) return 0;
    int dir=hid_direction(keys,code);
    if (!v->learning && !v->testing) return dir;
    hid_label(v->key,code);
    if (v->testing) {
        v->last=dir;
        return 0;
    }
    if (dir && dir!=v->learning) {
        v->pending_key=code;
        v->conflict=true;
        return 0;
    }
    keys[v->learning-1]=code;
    v->learning=0;
    return -1;
}
