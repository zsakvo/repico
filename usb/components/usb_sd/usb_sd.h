#pragma once
#include <stdbool.h>

typedef enum { USB_OK, USB_CANCELLED, USB_INTERRUPTED, USB_BLOCKED, USB_NO_HOST } UsbResult;
// The UI draws only from resident resources. Return true solely on explicit confirmation.
typedef bool (*UsbConfirm)(void *ctx, bool fault);
bool usb_share_ready(void);
bool usb_recover(UsbConfirm confirm, void *ctx);
UsbResult usb_share(UsbConfirm confirm, void *ctx);
