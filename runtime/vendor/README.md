Micro QuickJS from [bellard/mquickjs](https://github.com/bellard/mquickjs/tree/6d4d7eb6b99011d5aab6e88a9b99e8fd4d86c6e9)
at commit `6d4d7eb6b99011d5aab6e88a9b99e8fd4d86c6e9`. MIT license
in LICENSE. Selected source files from the upstream GitHub codeload tarball
(SHA256 93e82d77bf62850023fc0e597827a62d6d0465225cd8731b04359a995187888b).
The files in build/ are upstream host-side table generator inputs.
Run `python3 runtime/generate.py` on a 64-bit host to rebuild mquickjs_atom.h
and stdlib.h.inc. The generator removes shell globals and adds a private C closure type.
Only the firmware bootstrap receives instances of those closures.

Local portability changes in the interpreter sources include adding
stddef.h before the fallback offsetof macro in cutils.h and converting val to
uint32_t before its tag shift in JS_NewShortInt in mquickjs.c. This avoids
undefined behavior for negative integers and null-based field offsets.

On ESP-IDF, uint32_t may be unsigned long. Numeric arguments for the
interpreter debug format strings are cast to their specified printf types in
mquickjs.c and dtoa.c. The uint16_t constant-pool count is checked against
UINT16_MAX before incrementing it. GCC's dangling-pointer diagnostics for
string_buffer_push in js_string_toLowerCase and js_string_repeat were
reviewed. Both registered local roots leave through string_buffer_pop,
which restores the previous root before returning.

The C QR code encoder in qrcodegen.c and qrcodegen.h comes from
[Project Nayuki](https://www.nayuki.io/page/qr-code-generator-library).
Both source files include the MIT license and copyright notice.

The OP_shl integer fast path shifts a uint32_t and then converts the result to int32_t. This matches the general path and avoids undefined signed overflow. The standalone MIT QR generator is from Project Nayuki, with its license in qrcodegen.c and qrcodegen.h.
Conversion of negative doubles modulo 2^32 uses unsigned subtraction to avoid negating INT32_MIN in signed arithmetic.
