#pragma once
#include "manifest.h"
#include "cJSON.h"

enum { ACCOUNT_COOKIE=32, ACCOUNT_SECRET=512 };
typedef struct {
    char id_name[ACCOUNT_COOKIE],secret_name[ACCOUNT_COOKIE];
    char id[64],secret[ACCOUNT_SECRET];
} AppCookies;

typedef struct {
    char origin[96];
    uint8_t scope[32],identity[32];
    AppCookies cookies;
} AppAccount;

typedef struct {
    AppCookies cookies;
    char id_field[64],secret_field[64];
    bool invalid;
} AppLogin;

void app_erase(void *p,size_t n);
bool app_same_origin(const char *url,const char *other);
bool app_account_open(AppAccount *a,const Manifest *m,const char *origin);
bool app_account_clear(AppAccount *a);
bool app_login_init(AppLogin *pending,const cJSON *mapping);
void app_login_header(AppLogin *pending,const char *header);
const char *app_account_login(AppAccount *a,AppLogin *pending,const cJSON *body,bool *persisted);
bool app_account_sensitive(const AppAccount *a,const char *text);
