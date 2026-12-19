// Synthetic NVS. Never accesses the device or the host's credential store.
#include "lock.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef int nvs_handle_t;
typedef int esp_err_t;
enum {ESP_OK, ESP_ERR_NVS_NOT_FOUND, ESP_ERR_INVALID_SIZE, FAILURE};
enum {NVS_READONLY, NVS_READWRITE};
static int fault, reads, writes;
static bool old_pin, new_pin;
static uint8_t recorded[LOCK_BYTES];

static int nvs_flash_init(void) { return fault==1 ? FAILURE : ESP_OK; }
static int nvs_open(const char *name, int mode, int *handle)
{
    if (!strcmp(name,"pico_lock")) {
        assert(mode==NVS_READONLY);
        *handle=1;
        if (fault==2) return FAILURE;
        return old_pin ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
    }
    assert(!strcmp(name,"pico_next_lock"));
    *handle=2;
    if (mode==NVS_READWRITE) return fault==5 ? FAILURE : ESP_OK;
    return fault==3 ? FAILURE : ESP_OK;
}
static int nvs_get_blob(int handle, const char *key, uint8_t *out, size_t *size)
{
    assert(!strcmp(key,"credential") && *size==LOCK_BYTES);
    ++reads;
    if (fault==4) return FAILURE;
    if (handle==2 && !new_pin) return ESP_ERR_NVS_NOT_FOUND;
    memcpy(out,recorded,LOCK_BYTES);
    if (handle==1) out[0]=0x31;
    if (fault==8) out[4]^=1;
    if (fault==9) --*size;
    return ESP_OK;
}
static void nvs_close(int h) { assert(h==1 || h==2); }
static int nvs_set_blob(int h, const char *key, const uint8_t *blob, size_t size)
{
    assert(h==2 && !strcmp(key,"credential") && size==LOCK_BYTES);
    if (fault==6) return FAILURE;
    memcpy(recorded,blob,size);
    ++writes;
    new_pin=true;
    return ESP_OK;
}
static int nvs_erase_key(int h, const char *key)
{
    assert(h==2 && !strcmp(key,"credential") && new_pin);
    new_pin=false;
    return ESP_OK;
}
static int nvs_commit(int h) { assert(h==2); return fault==7 ? FAILURE : ESP_OK; }
#include "../main/credentials.c"

int main(void)
{
    Lock l;
    for (fault=1; fault<=4; ++fault) {
        board_credential(&l);
        assert(l.blocked && l.locked && !writes);
    }
    fault=0;
    board_credential(&l);
    assert(!l.locked && l.store && !l.readonly);
    uint8_t blob[LOCK_BYTES] = {0x32,0x4e,0x49,0x50,0x10,0x27};
    for (fault=5; fault<=9; ++fault) assert(!l.store(blob,sizeof(blob)));
    fault=0;
    assert(l.store(blob,sizeof(blob)));
    board_credential(&l);
    assert(!l.blocked && l.locked && !l.readonly);
    old_pin=true;
    board_credential(&l);
    assert(!l.blocked && l.locked && l.readonly && !l.store);
    fault=9;
    board_credential(&l);
    assert(l.blocked && l.locked);
    puts("Synthetic NVS OK: legacy read-only guard, fresh namespace and nine storage faults");
    return 0;
}
