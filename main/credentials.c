#include "lock.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>

#define PIN_NAMESPACE "pico_next_lock"
#define PIN_KEY "credential"

// NVS errors never mean "no PIN". 只有明确缺少键或命名空间时允许无密码启动。
static esp_err_t read_pin(const char *space, uint8_t data[LOCK_BYTES])
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(space,NVS_READONLY,&h);
    if (err != ESP_OK) return err;
    size_t size = LOCK_BYTES;
    err = nvs_get_blob(h,PIN_KEY,data,&size);
    nvs_close(h);
    return err == ESP_OK && size != LOCK_BYTES ? ESP_ERR_INVALID_SIZE : err;
}

static bool store_pin(const uint8_t *data, size_t size)
{
    if (size != (data ? LOCK_BYTES : 0)) return false;
    nvs_handle_t h;
    if (nvs_open(PIN_NAMESPACE,NVS_READWRITE,&h) != ESP_OK) return false;
    esp_err_t err = data ? nvs_set_blob(h,PIN_KEY,data,size) : nvs_erase_key(h,PIN_KEY);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    uint8_t verify[LOCK_BYTES] = {0};
    err = read_pin(PIN_NAMESPACE,verify);
    bool ok = data ? err == ESP_OK && !memcmp(data,verify,size) : err == ESP_ERR_NVS_NOT_FOUND;
    memset(verify,0,sizeof(verify));
    return ok;
}

void board_credential(Lock *lock)
{
    lock_init(lock,false,NULL,0,NULL);
    if (nvs_flash_init() != ESP_OK) return;
    uint8_t data[LOCK_BYTES] = {0};
    esp_err_t err = read_pin("pico_lock",data);
    if (err == ESP_OK) lock_init(lock,true,data,sizeof(data),NULL);
    else if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = read_pin(PIN_NAMESPACE,data);
        if (err == ESP_ERR_NVS_NOT_FOUND) lock_init(lock,true,NULL,0,store_pin);
        else if (err == ESP_OK) lock_init(lock,true,data,sizeof(data),store_pin);
    }
    memset(data,0,sizeof(data));
}
