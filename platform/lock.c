#include "lock.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "psa/crypto.h"
#ifndef PSA_WANT_ALG_PBKDF2_HMAC
#error "PIN operations require PBKDF2-HMAC"
#endif
#elif defined(__EMSCRIPTEN__)
#include "../web/crypto.h"
#elif defined(__APPLE__)
#include <CommonCrypto/CommonKeyDerivation.h>
#include <stdlib.h>
#else
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

static const uint8_t header[] = {0x32,0x4e,0x49,0x50,0x10,0x27,0,0};

static void wipe(void *p, size_t size)
{
    volatile uint8_t *a = p;
    while (size--) *a++ = 0;
}

static void reset_digits(Lock *l)
{
    wipe(l->digits,sizeof(l->digits));
    l->n = 0;
}

void lock_arm(Lock *l)
{
    reset_digits(l);
    wipe(l->pending,sizeof(l->pending));
    l->saved = l->mismatch = false;
    l->step = PIN_UNLOCK;
    l->locked = l->required;
}

void lock_init(Lock *l, bool readable, const uint8_t *credential, size_t size, StorePin store)
{
    *l = (Lock){.store=store,.readonly=!store};
    if (readable && !credential && !size) return;
    l->required = l->locked = true;
    if (!readable || !credential || size != LOCK_BYTES ||
        credential[0] != (store ? header[0] : 0x31) || memcmp(credential+1,header+1,7)) {
        l->blocked = true;
        return;
    }
    memcpy(l->salt,credential+8,16);
    memcpy(l->expected,credential+24,32);
}

bool lock_begin(Lock *l, bool remove_pin)
{
    if (l->locked || l->readonly || !l->store || (!l->required && remove_pin)) return false;
    lock_arm(l);
    l->locked = true;
    l->step = remove_pin ? PIN_REMOVE : l->required ? PIN_CHANGE : PIN_NEW;
    return true;
}

static bool random_salt(uint8_t *out)
{
#ifdef ESP_PLATFORM
    return !psa_crypto_init() && !psa_generate_random(out,16);
#elif defined(__EMSCRIPTEN__)
    return web_random(out,16);
#elif defined(__APPLE__)
    arc4random_buf(out,16);
    return true;
#else
    return RAND_bytes(out,16) == 1;
#endif
}

static bool derive(const uint8_t *digits, const uint8_t *salt, uint8_t *out)
{
#ifdef ESP_PLATFORM
    psa_key_derivation_operation_t op = PSA_KEY_DERIVATION_OPERATION_INIT;
    bool ok = !psa_crypto_init() &&
              !psa_key_derivation_setup(&op,PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256)) &&
              !psa_key_derivation_input_integer(&op,PSA_KEY_DERIVATION_INPUT_COST,10000) &&
              !psa_key_derivation_input_bytes(&op,PSA_KEY_DERIVATION_INPUT_SALT,salt,16) &&
              !psa_key_derivation_input_bytes(&op,PSA_KEY_DERIVATION_INPUT_PASSWORD,digits,4) &&
              !psa_key_derivation_output_bytes(&op,out,32);
    psa_key_derivation_abort(&op);
    return ok;
#elif defined(__EMSCRIPTEN__)
    return web_derive(digits,salt,out);
#elif defined(__APPLE__)
    return !CCKeyDerivationPBKDF(kCCPBKDF2,(const char *)digits,4,salt,16,
                                 kCCPRFHmacAlgSHA256,10000,out,32);
#else
    return PKCS5_PBKDF2_HMAC((const char *)digits,4,salt,16,10000,EVP_sha256(),32,out) == 1;
#endif
}

static bool authorize(const Lock *l, const uint8_t *salt, const uint8_t *expected)
{
    uint8_t out[32] = {0};
    bool ok = derive(l->digits,salt,out);
    volatile uint8_t difference = 0;
    for (size_t i = 0; i < sizeof(out); ++i) difference |= expected[i] ^ out[i];
    wipe(out,sizeof(out));
    return ok && !difference;
}

static void block(Lock *l)
{
    lock_arm(l);
    l->blocked = l->required = l->locked = true;
}

static void persist(Lock *l, bool clear)
{
    // Commit and read back before switching. 写入状态不明时禁止继续操作。
    if (!l->store || !l->store(clear ? NULL : l->pending, clear ? 0 : LOCK_BYTES)) {
        block(l);
        return;
    }
    if (clear) {
        wipe(l->salt,sizeof(l->salt));
        wipe(l->expected,sizeof(l->expected));
    } else {
        memcpy(l->salt,l->pending+8,16);
        memcpy(l->expected,l->pending+24,32);
    }
    l->required = !clear;
    lock_arm(l);
    l->locked = false;
    l->saved = true;
}

static void submit(Lock *l, int64_t now)
{
    if (l->step == PIN_NEW) {
        memcpy(l->pending,header,sizeof(header));
        if (!random_salt(l->pending+8) || !derive(l->digits,l->pending+8,l->pending+24)) block(l);
        else l->step = PIN_CONFIRM;
    } else if (l->step == PIN_CONFIRM) {
        if (authorize(l,l->pending+8,l->pending+24)) persist(l,false);
        else {
            wipe(l->pending,sizeof(l->pending));
            l->mismatch = true;
            l->step = PIN_NEW;
        }
    } else if (authorize(l,l->salt,l->expected)) {
        l->retry = l->failures = 0;
        if (l->step == PIN_REMOVE) l->step = PIN_CLEAR;
        else if (l->step == PIN_CHANGE) l->step = PIN_NEW;
        else l->locked = false;
    } else {
        if (l->failures < 6) ++l->failures;
        l->retry = now + (500 << l->failures);
    }
    reset_digits(l);
}

static const char *const keys[] = {"1","2","3","4","5","6","7","8","9","","0","删除"};

void lock_draw(const Lock *l, const UiCanvas *c, int64_t now)
{
    c->fill(c->ctx,0,0,UI_WIDTH,UI_HEIGHT,15);
    const char *title = l->blocked ? "无法验证锁屏信息" :
                        l->retry > now ? "密码错误，请稍后再试" :
                        l->step == PIN_NEW ? "设置四位新密码" :
                        l->step == PIN_CONFIRM ? "再次输入新密码" :
                        l->step == PIN_CLEAR ? "确认移除锁屏密码？" :
                        l->step == PIN_UNLOCK ? "输入锁屏密码" : "输入当前密码";
    c->text(c->ctx,42,260,600,40,UI_CENTER,title);
    if (l->blocked) return;
    if (l->mismatch) c->text(c->ctx,42,330,600,26,UI_CENTER,"两次输入不一致，请重新设置");
    if (l->step == PIN_CLEAR) {
        c->text(c->ctx,72,520,270,36,UI_CENTER,"取消");
        c->text(c->ctx,342,520,270,36,UI_CENTER,"移除");
        return;
    }
    for (unsigned i = 0; i < 4; ++i)
        c->fill(c->ctx,217+70*i,405,40,8,i<l->n ? 0 : 12);
    for (int i = 0; i < 12; ++i)
        c->text(c->ctx,72+180*(i%3),510+130*(i/3),180,40,UI_CENTER,
                i == 9 && l->step != PIN_UNLOCK ? "取消" : keys[i]);
}

bool lock_input(Lock *l, SharedEvent e, int64_t now)
{
    if (l->blocked || !l->locked) return false;
    bool tap = e.type == EV_TAP && e.x >= 72 && e.x < 612 && e.y >= 465 && e.y < 985;
    int i = tap ? (e.y-465)/130*3 + (e.x-72)/180 : -1;
    if (l->step != PIN_UNLOCK && (e.type == EV_BACK || e.type == EV_HOME ||
        e.type == EV_PREV || e.type == EV_NEXT ||
        (l->step == PIN_CLEAR ? tap && e.y < 595 && e.x < 342 : i == 9))) {
        lock_arm(l);
        l->locked = false;
        return true;
    }
    if (!tap || now < l->retry || i == 9) return false;
    if (l->step == PIN_CLEAR) {
        if (e.y >= 595 || e.x < 342) return false;
        persist(l,true);
        return true;
    }
    if (i == 11) {
        if (l->n) l->digits[--l->n] = 0;
        return true;
    }
    l->mismatch = false;
    l->digits[l->n++] = keys[i][0];
    if (l->n == 4) submit(l,now);
    return true;
}
