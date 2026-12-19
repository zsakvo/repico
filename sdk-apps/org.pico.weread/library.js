var transport = (function () {
/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-FileCopyrightText: 2025 Dave Allie
 * SPDX-FileCopyrightText: 2026 FreeInk
 * SPDX-FileCopyrightText: 2026 EEGO A4 Template Firmware contributors
 * SPDX-FileCopyrightText: 2025 CrossPoint Reader organization
 * SPDX-License-Identifier: MIT
 *
 * 微信读书协议，移植自 CrossMux/lib/WeReadWebApi/src/WeReadProtocol.cpp 与 WeReadClient.cpp。
 * WeChat Read protocol, adapted from CrossMux/lib/WeReadWebApi/src/WeReadProtocol.cpp and WeReadClient.cpp.
 * 不依赖网络、UI 或原生加密；使用 ES5 与 mquickjs 支持的密集数组。
 * Independent of networking, UI and native crypto; uses ES5 and mquickjs-compatible dense arrays.
 *
 * 上游 MIT 许可原文 / Upstream MIT permission notice:
 * Copyright (c) 2025 Dave Allie
 * Copyright (c) 2026 FreeInk
 * Copyright (c) 2026 EEGO A4 Template Firmware contributors
 * Copyright (c) 2025 CrossPoint Reader organization
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

// Firmware SDK transport subset, compiled to ES5.
var HEX = "0123456789abcdef";
function alnum(code) {
    return (code >= 48 && code <= 57) || (code >= 65 && code <= 90) || (code >= 97 && code <= 122);
}
function trim(value) {
    var start = 0, end = value.length;
    while (start < end && value.charCodeAt(start) <= 32)
        start++;
    while (end > start && value.charCodeAt(end - 1) <= 32)
        end--;
    return value.substring(start, end);
}
function safeToken(value, max) {
    if (!value || value.length > max)
        return false;
    for (var i = 0; i < value.length; i++) {
        var c = value.charCodeAt(i);
        if (!alnum(c) && c !== 45 && c !== 95)
            return false;
    }
    return true;
}
function utf8(value) {
    var bytes = [];
    for (var i = 0; i < value.length; i++) {
        var cp = value.charCodeAt(i);
        if (cp >= 0xd800 && cp <= 0xdbff) {
            var low = i + 1 < value.length ? value.charCodeAt(i + 1) : 0;
            if (low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
                i++;
            }
            else
                cp = 0xfffd;
        }
        else if (cp >= 0xdc00 && cp <= 0xdfff)
            cp = 0xfffd;
        if (cp < 0x80)
            bytes.push(cp);
        else if (cp < 0x800)
            bytes.push(0xc0 | (cp >> 6), 0x80 | (cp & 63));
        else if (cp < 0x10000)
            bytes.push(0xe0 | (cp >> 12), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
        else
            bytes.push(0xf0 | (cp >> 18), 0x80 | ((cp >> 12) & 63), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
    }
    return bytes;
}
function hexByte(value) { return HEX.charAt((value >> 4) & 15) + HEX.charAt(value & 15); }
function hexWord(value) {
    return hexByte(value >>> 24) + hexByte(value >>> 16) + hexByte(value >>> 8) + hexByte(value);
}
var MD5_K = [
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
];
var MD5_S = [7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21];
function md5(value) {
    var bytes = utf8(value), bitLength = bytes.length * 8;
    bytes.push(128);
    while (bytes.length % 64 !== 56)
        bytes.push(0);
    for (var i = 0; i < 8; i++)
        bytes.push(Math.floor(bitLength / Math.pow(256, i)) & 255);
    var a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe, d0 = 0x10325476;
    var words = [];
    for (var i = 0; i < 16; i++)
        words.push(0);
    for (var offset = 0; offset < bytes.length; offset += 64) {
        for (var j = 0; j < 16; j++) {
            var p = offset + j * 4;
            words[j] = bytes[p] | (bytes[p + 1] << 8) | (bytes[p + 2] << 16) | (bytes[p + 3] << 24);
        }
        var a = a0, b = b0, c = c0, d = d0;
        for (var j = 0; j < 64; j++) {
            var f = void 0, g = void 0;
            if (j < 16) {
                f = (b & c) | (~b & d);
                g = j;
            }
            else if (j < 32) {
                f = (d & b) | (~d & c);
                g = (5 * j + 1) % 16;
            }
            else if (j < 48) {
                f = b ^ c ^ d;
                g = (3 * j + 5) % 16;
            }
            else {
                f = c ^ (b | ~d);
                g = (7 * j) % 16;
            }
            var sum = (a + f + MD5_K[j] + words[g]) | 0;
            var shift = MD5_S[Math.floor(j / 16) * 4 + j % 4];
            a = d;
            d = c;
            c = b;
            b = (b + ((sum << shift) | (sum >>> (32 - shift)))) | 0;
        }
        a0 = (a0 + a) | 0;
        b0 = (b0 + b) | 0;
        c0 = (c0 + c) | 0;
        d0 = (d0 + d) | 0;
    }
    var digest = [a0, b0, c0, d0];
    var out = "";
    for (var i = 0; i < digest.length; i++) {
        for (var j = 0; j < 4; j++)
            out += hexByte(digest[i] >>> (j * 8));
    }
    return out;
}
function encodeId(value) {
    if (!value || utf8(value).length >= 64 || value.indexOf("\0") >= 0)
        throw new Error("Invalid WeRead ID");
    var hash = md5(value);
    var numeric = true;
    for (var i = 0; i < value.length; i++) {
        if (value.charCodeAt(i) < 48 || value.charCodeAt(i) > 57)
            numeric = false;
    }
    var out = hash.substring(0, 3) + (numeric ? "3" : "4") + "2" + hash.substring(30);
    if (numeric) {
        for (var i = 0; i < value.length; i += 9) {
            var chunk = Number(value.substring(i, i + 9)).toString(16);
            out += (i ? "g" : "") + hexByte(chunk.length) + chunk;
        }
    }
    else {
        var bytes = utf8(value);
        var encoded = "";
        for (var i = 0; i < bytes.length; i++)
            encoded += bytes[i].toString(16);
        out += hexByte(encoded.length) + encoded;
    }
    if (out.length < 20)
        out += hash.substring(0, 20 - out.length);
    return out + md5(out).substring(0, 3);
}
function signQuery(query) {
    var bytes = utf8(query), length = bytes.length;
    var a = 0x15051505, b = a;
    for (var i = length; i > 1; i -= 2) {
        a = (a ^ (bytes[i - 1] << ((length - i + 1) % 30))) & 0x7fffffff;
        b = (b ^ (bytes[i - 2] << ((i - 1) % 30))) & 0x7fffffff;
    }
    return (a + b).toString(16);
}
function urlEncode(value) {
    var bytes = utf8(value);
    var out = "";
    for (var i = 0; i < bytes.length; i++) {
        var c = bytes[i];
        out += alnum(c) || c === 45 || c === 95 || c === 46 || c === 126 ? String.fromCharCode(c) : "%" + hexByte(c).toUpperCase();
    }
    return out;
}
function seconds(timeMs) {
    var ct = Math.floor(timeMs / 1000);
    if (!isFinite(timeMs) || ct <= 0 || ct >= 4294967295)
        throw new Error("WeRead requires a valid device clock");
    return ct;
}
function randomInt(random, range) {
    var value = random ? random() : Math.random();
    if (!isFinite(value) || value < 0 || value >= 1)
        throw new Error("Invalid WeRead random value");
    return Math.floor(value * range);
}
function contentBody(bookId, chapterUid, psvts, timeMs, random) {
    if (!safeToken(psvts, 127))
        throw new Error("Invalid WeRead reader psvts");
    var ct = seconds(timeMs), pc = encodeId(String(ct));
    if (pc === psvts) {
        ct++;
        pc = encodeId(String(ct));
    }
    var b = encodeId(bookId), c = encodeId(chapterUid), rn = randomInt(random, 10000), r = rn * rn;
    var query = "b=" + b + "&c=" + c + "&ct=" + ct + "&pc=" + pc + "&prevChapter=false&ps=" + urlEncode(psvts) +
        "&r=" + r + "&sc=1&st=0";
    return JSON.stringify({ b: b, c: c, r: r, ct: ct, ps: psvts, pc: pc, sc: 1, prevChapter: "false", st: 0, s: signQuery(query) });
}

return {encodeId:encodeId,contentBody:contentBody,md5:md5};
})();
