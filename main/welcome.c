#include <stdbool.h>
#include "nvs.h"

// A marker in this firmware's own namespace, independent of removable media and PIN.
bool board_welcome(bool complete)
{
    nvs_handle_t h;
    if (nvs_open("pn_setup",complete ? NVS_READWRITE : NVS_READONLY,&h)!=ESP_OK) return false;
    uint8_t version = 0;
    bool ok = !complete || (nvs_set_u8(h,"done",1)==ESP_OK && nvs_commit(h)==ESP_OK);
    if (ok) ok = nvs_get_u8(h,"done",&version)==ESP_OK && version==1;
    nvs_close(h);
    return ok;
}
