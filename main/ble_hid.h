#pragma once
#include "ble.h"
#include <stddef.h>
#include <stdint.h>

enum { HID_REPORTS=12, HID_FIELDS=80, HID_BYTES=128 };
typedef struct {
    uint16_t offset, low, page;
    uint8_t report, bits, count, variable, minimum;
} HidField;
typedef struct {
    struct { uint16_t bits; uint8_t id; bool down; } reports[HID_REPORTS];
    HidField fields[HID_FIELDS];
    unsigned count, used;
    int64_t next;
} HidMap;

bool hid_parse(HidMap *m, const uint8_t *bytes, size_t n);
uint32_t hid_press(HidMap *m, uint8_t id, const uint8_t *data, size_t n, int64_t now);
int hid_direction(const uint32_t keys[2], uint32_t code);
void hid_label(char label[24], uint32_t code);

// Host-task owned state machine. -1 invalid, 0 transient, 1 save new mappings.
int hid_command(BleView *v, uint32_t keys[2], int command, int value);
int hid_accept(BleView *v, uint32_t keys[2], uint32_t code); // -1 save, 0 ignore, 1/2 turn
