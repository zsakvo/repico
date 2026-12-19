#pragma once
#include <stddef.h>
#include <stdint.h>
int web_sha256(const void *data, size_t length, uint8_t *out);
int web_random(uint8_t *out, size_t length);
int web_derive(const uint8_t *digits, const uint8_t *salt, uint8_t *out);
