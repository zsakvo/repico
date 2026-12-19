#pragma once
#include "ui.h"

enum { LOCK_BYTES = 56 };
typedef bool (*StorePin)(const uint8_t *data, size_t size);
typedef enum { PIN_UNLOCK, PIN_CHANGE, PIN_REMOVE, PIN_NEW, PIN_CONFIRM, PIN_CLEAR } PinStep;
typedef struct {
    bool required, blocked, locked, readonly, mismatch, saved;
    uint8_t salt[16], expected[32], digits[4], pending[LOCK_BYTES];
    unsigned n, failures;
    int64_t retry;
    StorePin store;
    PinStep step;
} Lock;

void lock_init(Lock *lock, bool readable, const uint8_t *credential, size_t size, StorePin store);
void lock_arm(Lock *lock);
bool lock_begin(Lock *lock, bool remove_pin);
void lock_draw(const Lock *lock, const UiCanvas *canvas, int64_t now);
bool lock_input(Lock *lock, SharedEvent event, int64_t now);
