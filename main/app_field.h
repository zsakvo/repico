#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Keep short service errors intact. For larger pages retain the first quoted
// key and a bounded window after it. The SDK still validates the scalar and
// rejects credentials before handing any value to a script.
enum { FIELD_WINDOW=16*1024, FIELD_WIRE_LIMIT=4*1024*1024 };

static inline bool field_feed(uint8_t *buf,size_t *used,const char *key,
                              const uint8_t *data,size_t size)
{
    if (memchr(data,0,size)) return false;
    while (size) {
        if (*used==FIELD_WINDOW) {
            buf[*used]=0;
            const char *base=(const char *)buf;
            const char *p=strstr(base,key);
            if (p==base) {
                // A clipped number must never look complete at end of input.
                // Drop an incomplete trailing UTF-8 character before the guard.
                size_t i=*used-1;
                while (i && (buf[i]&0xc0)==0x80) --i;
                memset(buf+i,'!',*used-i);
                return true;
            }
            if (!p) {
                // Keys are quoted ASCII. Only the last quote can start a
                // partial match, even if it is the last byte of the block.
                p=strrchr(base+*used-(strlen(key)-1),'"');
                if (!p) p=base+*used;
            }
            *used-=p-base;
            memmove(buf,p,*used);
        }
        size_t n=FIELD_WINDOW-*used;
        if (n>size) n=size;
        memcpy(buf+*used,data,n);
        *used+=n;
        data+=n;
        size-=n;
    }
    buf[*used]=0;
    return true;
}
