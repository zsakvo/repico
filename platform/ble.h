#pragma once
#include <stdbool.h>

// Shared UI snapshot. Device addresses and bond keys never leave the adapter.
enum { PAGER_DEVICES = 8 };
typedef struct {
    bool available, enabled, connected, scanning, connecting, paused, paired, testing, conflict;
    unsigned pending_key; // pending swap only
    int count, learning, last; // 0=none, 1=previous, 2=next
    char peer[40], devices[PAGER_DEVICES][40], keys[2][24], key[24], status[64];
} BleView;

enum {
    BLE_ENABLE, BLE_SCAN, BLE_PAIR, BLE_CONNECT, BLE_DISCONNECT, BLE_FORGET,
    BLE_LEARN, BLE_SWAP, BLE_TEST, BLE_RESET, BLE_LEAVE
};

int pager_action(int command, int value);
bool pager_pause(bool paused);
int pager_poll(BleView *out, bool reading); // -1 previous, 0 idle, +1 next
