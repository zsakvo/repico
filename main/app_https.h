#pragma once
#include "app_account.h"

enum {
    WEB_NETWORK=-1, WEB_CLOCK=-2, WEB_TLS=-3, WEB_STATUS=-4, WEB_FORMAT=-5,
    WEB_LIMIT=-6, WEB_MEMORY=-7, WEB_STORAGE=-8, WEB_TIMEOUT=-9,
    WEB_DENIED=-10, WEB_SPACE=-11, WEB_BUSY=-12
};
enum { WEB_SESSION_LIMIT=768*1024, WEB_JSON_LIMIT=96*1024, WEB_TEXT_LIMIT=160*1024, WEB_STREAM_LIMIT=32*1024*1024 };

bool app_https_online(void);
typedef bool (*AppClockSync)(void *context, bool request);
void app_https_clock(AppClockSync sync, void *context);
// Only host-generated, exclusive staging paths. The worker borrows account
// and login until release. It copies request strings before dispatch.
typedef struct {
    const char *body,*referer;
    const AppAccount *account;
    AppLogin *login;
    const char *field; // quoted ASCII key borrowed until release
    bool json,propfind;
} AppRequest;
int app_https_request(const Manifest *manifest,const char *url,const char *output,const AppRequest *options);
int app_https_start(const Manifest *manifest, const char *url, const char *output);
int app_https_poll(const uint8_t **data, size_t *length, int *status);
size_t app_https_progress(size_t *total);
void app_https_release(void);
