#pragma once
#include <stdint.h>
#include "host/ble_hs.h"

void pager_discover(uint16_t handle);
void pager_subscribe(uint16_t handle);
void pager_gatt_clear(void);
uint32_t pager_notify(uint16_t handle,uint16_t attribute,struct os_mbuf *data,int64_t now);
void pager_secure(uint16_t handle);
void pager_ready(uint16_t handle,bool success);
