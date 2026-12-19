#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { NET_ENABLE, NET_SCAN, NET_CONNECT, NET_DISCONNECT, NET_FORGET, NET_SYNC, NET_AUTO };
enum { NET_REMEMBER = 1, NET_OPEN = 2, NET_SAVED = 4 };
enum { NET_AP_LIMIT = 24 };

typedef struct {
    char ssid[33];
    int rssi;
    bool secured, saved, supported;
} NetAP;

typedef struct {
    bool available, enabled, scanning, connected, connecting, syncing, auto_sync, sync_ok;
    char ssid[33], ip[16], error[96];
    int count, rssi;
    int64_t last_sync; // UTC seconds
    NetAP ap[NET_AP_LIMIT];
} NetView;
