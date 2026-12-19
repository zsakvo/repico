// Standard HID short items, real Report IDs and packed inputs. No BLE host required.
#include "ble_hid.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t keyboard[]={
    5,1,9,6,0xa1,1,0x85,1,5,7,0x19,0xe0,0x29,0xe7,0x75,1,0x95,8,0x81,2,
    0x95,1,0x75,8,0x81,1,0x95,6,0x75,8,0x19,0,0x29,0x65,0x81,0,0xc0,
    5,12,9,1,0xa1,1,0x85,2,0x75,16,0x95,1,0x19,0,0x2a,0xff,3,0x81,0,0xc0
};
static const uint8_t pad[]={
    5,1,9,5,0xa1,1,0x85,3,9,0x30,9,0x31,0x75,8,0x95,2,0x81,2,
    9,0x39,0x75,4,0x95,1,0x15,1,0x25,8,0x81,0x42,0x15,0,5,9,0x19,1,
    0x29,12,0x95,12,0x75,1,0x81,2,0xc0,
    5,12,9,1,0xa1,1,0x85,4,9,0xb5,9,0xb6,0x95,2,0x75,1,0x81,2,0xc0
};
static uint32_t seed=17;
static unsigned random_byte(void)
{
    seed=seed*1664525+1013904223;
    return seed>>24;
}

int main(void)
{
    HidMap map;
    assert(hid_parse(&map,keyboard,sizeof(keyboard)));
    uint8_t key[8]={0,0,0x4e}, released[8]={0}, media[]={0xea,0};
    assert(hid_press(&map,1,key,sizeof(key),200)==0x7004e);
    for (int i=0; i<90; ++i) assert(!hid_press(&map,1,key,8,220+i*4));
    assert(!hid_press(&map,1,released,8,620));
    assert(hid_press(&map,2,media,2,750)==0xc00ea);
    assert(!hid_press(&map,2,released,2,755));
    assert(!hid_press(&map,1,key,8,761));
    assert(!hid_press(&map,1,released,8,780));
    key[3]=0x4b;
    assert(!hid_press(&map,1,key,8,999));
    key[3]=0;
    assert(!hid_press(&map,1,key,8,1200));
    assert(!hid_press(&map,1,released,8,1250));
    for (unsigned n=0;n<8;++n) assert(!hid_press(&map,1,key,n,1300));
    assert(hid_press(&map,1,key,8,1301)==0x7004e);

    assert(hid_parse(&map,pad,sizeof(pad)));
    uint8_t button[]={127,192,0x10,0}, hat[]={128,129,7,0}, pair[]={2};
    assert(hid_press(&map,3,button,4,10)==0x90001);
    assert(!hid_press(&map,3,released,4,50));
    assert(hid_press(&map,3,hat,4,120)==0x10093);
    assert(!hid_press(&map,3,released,4,180));
    assert(hid_press(&map,4,pair,1,250)==0xc00b6);
    BleView v={.connected=true};
    uint32_t keys[2]={0};
    assert(hid_direction(keys,0x70050)==1 && hid_direction(keys,0xc00ea)==2);
    assert(hid_direction(keys,0x90002)==2 && !hid_direction(keys,0x90009));
    assert(!hid_command(&v,keys,BLE_LEARN,1));
    assert(hid_accept(&v,keys,0x90009)==-1 && !v.learning && keys[0]==0x90009);
    assert(!hid_command(&v,keys,BLE_LEARN,2));
    assert(!hid_accept(&v,keys,0x90009) && v.conflict);
    assert(!hid_accept(&v,keys,0x90001) && keys[1]==0);
    assert(!hid_command(&v,keys,BLE_LEARN,0) && !v.conflict);
    assert(hid_command(&v,keys,BLE_SWAP,0)<0);
    assert(!hid_command(&v,keys,BLE_LEARN,2));
    assert(hid_accept(&v,keys,0x90008)==-1);
    assert(!hid_command(&v,keys,BLE_LEARN,1));
    assert(!hid_accept(&v,keys,0x90008) && v.conflict);
    assert(hid_command(&v,keys,BLE_SWAP,1)==1 && keys[0]==0x90008 && keys[1]==0x90009);
    assert(!hid_command(&v,keys,BLE_TEST,1) && v.testing);
    assert(!hid_accept(&v,keys,0x90009) && v.last==2 && v.key[0]);
    assert(!hid_command(&v,keys,BLE_LEAVE,0) && !v.testing && !v.learning);
    assert(hid_accept(&v,keys,0x90009)==2 && !hid_accept(&v,keys,0x7004e));
    assert(hid_command(&v,keys,BLE_RESET,1)==1 && !keys[0] && !keys[1]);
    const uint32_t defaults[][2]={{0x70050,0x7004f},{0x7004b,0x7004e},{0xc00e9,0xc00ea},
                                  {0x90001,0x90002},{0x10090,0x10092},{0xc00b6,0xc00b5}};
    for (unsigned i=0; i<sizeof(defaults)/sizeof(*defaults); ++i)
        for (int j=0;j<2;++j) {
            assert(!hid_command(&v,keys,BLE_LEARN,1+j));
            assert(!hid_accept(&v,keys,defaults[i][1-j]) && v.conflict);
            assert(!keys[0] && !keys[1]);
            assert(hid_command(&v,keys,BLE_SWAP,1)==1);
            assert(hid_direction(keys,defaults[i][0])==2 && hid_direction(keys,defaults[i][1])==1);
            assert(hid_command(&v,keys,BLE_RESET,1)==1);
        }
    char label[24];
    hid_label(label,0x7002c);
    assert(!strcmp(label,"空格键"));
    v.connected=false;
    assert(!hid_accept(&v,keys,0x7004e) && hid_command(&v,keys,BLE_LEARN,1)<0);
    for (unsigned i=0; i<100000; ++i) {
        uint8_t data[256];
        unsigned n=random_byte();
        for (unsigned j=0;j<n;++j) data[j]=random_byte();
        if (hid_parse(&map,data,n))
            for (unsigned r=0; r<map.count; ++r)
                hid_press(&map,map.reports[r].id,data,(map.reports[r].bits+7)/8,i);
    }
    puts("HID: keyboard/media/pad, press/release, chords, learn, conflict, cancel, swap, test, reset, 100000 bad maps OK");
}
