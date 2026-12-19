var transport = (function () {
/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-FileCopyrightText: 2026 xiixiixixi
 * SPDX-FileCopyrightText: 2025 Dave Allie
 * SPDX-FileCopyrightText: 2026 FreeInk
 * SPDX-FileCopyrightText: 2026 EEGO A4 Template Firmware contributors
 * SPDX-FileCopyrightText: 2025 CrossPoint Reader organization
 * SPDX-License-Identifier: MIT
 *
 * 微信读书协议与分片解码，参考 CrossMux（MIT）与 Glint（Apache-2.0，wr_proto.c / wr_text.c / wr_store.c）。
 * WeChat Read protocol and shard decoding, following CrossMux (MIT) and Glint (Apache-2.0).
 * 不依赖网络、UI 或原生加密；使用 ES5 与 mquickjs 兼容数组。
 * Independent of networking, UI and native crypto; uses ES5 and mquickjs-compatible arrays.
 */

var HEX = "0123456789abcdef";

function alnum(code) {
    return (code >= 48 && code <= 57) || (code >= 65 && code <= 90) || (code >= 97 && code <= 122);
}

function safeToken(value, max) {
    if (typeof value !== "string" || !value || value.length > max)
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
            } else {
                cp = 0xfffd;
            }
        } else if (cp >= 0xdc00 && cp <= 0xdfff) {
            cp = 0xfffd;
        }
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

function hexVal(code) {
    if (code >= 48 && code <= 57) return code - 48;
    if (code >= 97 && code <= 102) return code - 87;
    if (code >= 65 && code <= 70) return code - 55;
    return -1;
}

var MD5_K = typeof Int32Array === "function" ? new Int32Array([
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
]) : [
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
];
var md5Words = typeof Int32Array === "function" ? new Int32Array(16) : [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0];

function md5Block(state, w) {
    var a = state[0], b = state[1], c = state[2], d = state[3], k = MD5_K, t;
    // Round 1 (unrolled by 4, zero branches/modulo/table shift)
    for (var j = 0; j < 16; j += 4) {
        t = (a + ((b & c) | (~b & d)) + k[j] + w[j]) | 0; a = (b + ((t << 7) | (t >>> 25))) | 0;
        t = (d + ((a & b) | (~a & c)) + k[j + 1] + w[j + 1]) | 0; d = (a + ((t << 12) | (t >>> 20))) | 0;
        t = (c + ((d & a) | (~d & b)) + k[j + 2] + w[j + 2]) | 0; c = (d + ((t << 17) | (t >>> 15))) | 0;
        t = (b + ((c & d) | (~c & a)) + k[j + 3] + w[j + 3]) | 0; b = (c + ((t << 22) | (t >>> 10))) | 0;
    }
    // Round 2
    for (var j = 16, g = 1; j < 32; j += 4) {
        t = (a + ((d & b) | (~d & c)) + k[j] + w[g & 15]) | 0; a = (b + ((t << 5) | (t >>> 27))) | 0; g += 5;
        t = (d + ((c & a) | (~c & b)) + k[j + 1] + w[g & 15]) | 0; d = (a + ((t << 9) | (t >>> 23))) | 0; g += 5;
        t = (c + ((b & d) | (~b & a)) + k[j + 2] + w[g & 15]) | 0; c = (d + ((t << 14) | (t >>> 18))) | 0; g += 5;
        t = (b + ((a & c) | (~a & d)) + k[j + 3] + w[g & 15]) | 0; b = (c + ((t << 20) | (t >>> 12))) | 0; g += 5;
    }
    // Round 3
    for (var j = 32, g = 5; j < 48; j += 4) {
        t = (a + (b ^ c ^ d) + k[j] + w[g & 15]) | 0; a = (b + ((t << 4) | (t >>> 28))) | 0; g += 3;
        t = (d + (a ^ b ^ c) + k[j + 1] + w[g & 15]) | 0; d = (a + ((t << 11) | (t >>> 21))) | 0; g += 3;
        t = (c + (d ^ a ^ b) + k[j + 2] + w[g & 15]) | 0; c = (d + ((t << 16) | (t >>> 16))) | 0; g += 3;
        t = (b + (c ^ d ^ a) + k[j + 3] + w[g & 15]) | 0; b = (c + ((t << 23) | (t >>> 9))) | 0; g += 3;
    }
    // Round 4
    for (var j = 48, g = 0; j < 64; j += 4) {
        t = (a + (c ^ (b | ~d)) + k[j] + w[g & 15]) | 0; a = (b + ((t << 6) | (t >>> 26))) | 0; g += 7;
        t = (d + (b ^ (a | ~c)) + k[j + 1] + w[g & 15]) | 0; d = (a + ((t << 10) | (t >>> 22))) | 0; g += 7;
        t = (c + (a ^ (d | ~b)) + k[j + 2] + w[g & 15]) | 0; c = (d + ((t << 15) | (t >>> 17))) | 0; g += 7;
        t = (b + (d ^ (c | ~a)) + k[j + 3] + w[g & 15]) | 0; b = (c + ((t << 21) | (t >>> 11))) | 0; g += 7;
    }
    state[0] = (state[0] + a) | 0;
    state[1] = (state[1] + b) | 0;
    state[2] = (state[2] + c) | 0;
    state[3] = (state[3] + d) | 0;
}

function md5Finish(state) {
    var out = "";
    for (var i = 0; i < 4; i++) {
        var v = state[i];
        out += hexByte(v) + hexByte(v >>> 8) + hexByte(v >>> 16) + hexByte(v >>> 24);
    }
    return out;
}

// Streaming MD5 over ASCII slice [start, start + len) without allocating a byte array.
function md5Ascii(str, start, len) {
    var state = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476];
    var words = md5Words;
    var end = start + len;
    var pos = start;
    while (pos + 64 <= end) {
        for (var j = 0; j < 16; j++) {
            var p = pos + j * 4;
            words[j] = (str.charCodeAt(p) & 255) |
                ((str.charCodeAt(p + 1) & 255) << 8) |
                ((str.charCodeAt(p + 2) & 255) << 16) |
                ((str.charCodeAt(p + 3) & 255) << 24);
        }
        md5Block(state, words);
        pos += 64;
    }
    var rem = end - pos;
    var tail = typeof Uint8Array === "function" ? new Uint8Array(128) : [];
    var tailLen = rem < 56 ? 64 : 128;
    for (var i = 0; i < tailLen; i++) tail[i] = 0;
    for (var i = 0; i < rem; i++) tail[i] = str.charCodeAt(pos + i) & 255;
    tail[rem] = 0x80;
    var bitLo = (len * 8) >>> 0;
    var bitHi = Math.floor(len / 0x20000000) >>> 0;
    var base = tailLen - 8;
    tail[base] = bitLo & 255;
    tail[base + 1] = (bitLo >>> 8) & 255;
    tail[base + 2] = (bitLo >>> 16) & 255;
    tail[base + 3] = (bitLo >>> 24) & 255;
    tail[base + 4] = bitHi & 255;
    tail[base + 5] = (bitHi >>> 8) & 255;
    tail[base + 6] = (bitHi >>> 16) & 255;
    tail[base + 7] = (bitHi >>> 24) & 255;
    for (var off = 0; off < tailLen; off += 64) {
        for (var j = 0; j < 16; j++) {
            var p = off + j * 4;
            words[j] = tail[p] | (tail[p + 1] << 8) | (tail[p + 2] << 16) | (tail[p + 3] << 24);
        }
        md5Block(state, words);
    }
    return md5Finish(state);
}

function md5(value) {
    var ascii = true;
    for (var i = 0; i < value.length; i++) {
        if (value.charCodeAt(i) >= 128) { ascii = false; break; }
    }
    if (ascii) return md5Ascii(value, 0, value.length);
    var bytes = utf8(value), bitLength = bytes.length * 8;
    bytes.push(128);
    while (bytes.length % 64 !== 56) bytes.push(0);
    for (var i = 0; i < 8; i++) bytes.push(Math.floor(bitLength / Math.pow(256, i)) & 255);
    var state = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476];
    var words = md5Words;
    for (var offset = 0; offset < bytes.length; offset += 64) {
        for (var j = 0; j < 16; j++) {
            var p = offset + j * 4;
            words[j] = bytes[p] | (bytes[p + 1] << 8) | (bytes[p + 2] << 16) | (bytes[p + 3] << 24);
        }
        md5Block(state, words);
    }
    return md5Finish(state);
}

function encodeId(value) {
    if (!value || utf8(value).length >= 64 || value.indexOf("\0") >= 0)
        throw new Error("Invalid WeRead ID");
    var hash = md5(value);
    var numeric = true;
    for (var i = 0; i < value.length; i++) {
        if (value.charCodeAt(i) < 48 || value.charCodeAt(i) > 57) numeric = false;
    }
    var out = hash.substring(0, 3) + (numeric ? "3" : "4") + "2" + hash.substring(30);
    if (numeric) {
        for (var i = 0; i < value.length; i += 9) {
            var chunk = Number(value.substring(i, i + 9)).toString(16);
            out += (i ? "g" : "") + hexByte(chunk.length) + chunk;
        }
    } else {
        var bytes = utf8(value);
        var encoded = "";
        for (var i = 0; i < bytes.length; i++) encoded += bytes[i].toString(16);
        out += hexByte(encoded.length) + encoded;
    }
    if (out.length < 20) out += hash.substring(0, 20 - out.length);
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
        out += alnum(c) || c === 45 || c === 95 || c === 46 || c === 126
            ? String.fromCharCode(c) : "%" + hexByte(c).toUpperCase();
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

/* ---- Shard validation and decoding (wr_proto.c) ---- */

function skipLeadingSpace(s) {
    var i = 0, len = s.length;
    while (i < len) {
        var c = s.charCodeAt(i);
        if (c !== 32 && c !== 9 && c !== 13 && c !== 10) break;
        i++;
    }
    return i;
}

function isHexPrefix(s, start, count) {
    if (s.length - start < count) return false;
    for (var i = 0; i < count; i++) {
        if (hexVal(s.charCodeAt(start + i)) < 0) return false;
    }
    return true;
}

function createShardVerifier(shard) {
    var job = { done: false, valid: false, shard: "" };
    if (typeof shard !== "string") { job.done = true; return job; }
    var start = skipLeadingSpace(shard);
    var len = shard.length - start;
    if (len <= 32 || !isHexPrefix(shard, start, 32)) { job.done = true; return job; }
    var state = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476];
    var dataStart = start + 32, dataLen = len - 32, end = start + len, pos = dataStart;
    job.shard = start ? shard.slice(start) : shard;
    job.step = function (budget) {
        if (job.done) return;
        var limit = budget > 0 ? pos + budget : end;
        if (limit > end) limit = end;
        var words = md5Words;
        while (pos + 64 <= limit) {
            for (var j = 0; j < 16; j++) {
                var p = pos + j * 4;
                words[j] = (shard.charCodeAt(p) & 255) |
                    ((shard.charCodeAt(p + 1) & 255) << 8) |
                    ((shard.charCodeAt(p + 2) & 255) << 16) |
                    ((shard.charCodeAt(p + 3) & 255) << 24);
            }
            md5Block(state, words);
            pos += 64;
        }
        if (pos + 64 <= end) return;
        var rem = end - pos;
        var tail = typeof Uint8Array === "function" ? new Uint8Array(128) : [];
        var tailLen = rem < 56 ? 64 : 128;
        for (var i = 0; i < tailLen; i++) tail[i] = 0;
        for (var i = 0; i < rem; i++) tail[i] = shard.charCodeAt(pos + i) & 255;
        tail[rem] = 0x80;
        var bitLo = (dataLen * 8) >>> 0;
        var bitHi = Math.floor(dataLen / 0x20000000) >>> 0;
        var base = tailLen - 8;
        tail[base] = bitLo & 255;
        tail[base + 1] = (bitLo >>> 8) & 255;
        tail[base + 2] = (bitLo >>> 16) & 255;
        tail[base + 3] = (bitLo >>> 24) & 255;
        tail[base + 4] = bitHi & 255;
        tail[base + 5] = (bitHi >>> 8) & 255;
        tail[base + 6] = (bitHi >>> 16) & 255;
        tail[base + 7] = (bitHi >>> 24) & 255;
        for (var off = 0; off < tailLen; off += 64) {
            for (var j = 0; j < 16; j++) {
                var p = off + j * 4;
                words[j] = tail[p] | (tail[p + 1] << 8) | (tail[p + 2] << 16) | (tail[p + 3] << 24);
            }
            md5Block(state, words);
        }
        var actual = md5Finish(state);
        var ok = true;
        for (var i = 0; i < 32; i++) {
            if (hexVal(shard.charCodeAt(start + i)) !== hexVal(actual.charCodeAt(i))) { ok = false; break; }
        }
        job.valid = ok;
        job.done = true;
    };
    return job;
}

function shardValid(shard) {
    var job = createShardVerifier(shard);
    if (!job.done) job.step(0);
    return job.valid;
}

function swapPositions(encodedLength, tail, tailStart, tailLen) {
    if (encodedLength < 4) return null;
    if (encodedLength < 11) return [0, 2];
    var expectedTail = Math.floor((encodedLength + 9) / 10);
    if (expectedTail > 4) expectedTail = 4;
    if (!tail || tailLen !== expectedTail) return null;

    var decimal = "";
    for (var i = tailLen - 1; i >= 0; i--) {
        var value = tail[tailStart + i];
        var transformed = 0;
        for (var bit = 0; bit < 8; bit++) {
            if ((value >> bit) & 1) transformed += 1 << (2 * bit);
        }
        decimal += String(transformed);
    }

    var modulus = encodedLength - expectedTail - 2;
    if (modulus <= 0) return null;
    var step = 1;
    for (var v = modulus; v >= 10; v = Math.floor(v / 10)) step++;
    var out = [];
    for (var i = 0; out.length < 10 && i + step < decimal.length; i += step) {
        var first = 0, second = 0;
        for (var k = 0; k < step; k++) {
            var c1 = decimal.charCodeAt(i + k) - 48;
            var c2 = decimal.charCodeAt(i + 1 + k) - 48;
            if (c1 < 0 || c1 > 9 || c2 < 0 || c2 > 9) return null;
            first = first * 10 + c1;
            second = second * 10 + c2;
        }
        out.push(first % modulus, second % modulus);
    }
    return out.length ? out : null;
}

var B64_MAP = (function () {
    var t = typeof Int8Array === "function" ? new Int8Array(128) : new Array(128);
    for (var i = 0; i < 128; i++) t[i] = -1;
    for (var i = 0; i < 26; i++) { t[65 + i] = i; t[97 + i] = i + 26; }
    for (var i = 0; i < 10; i++) t[48 + i] = i + 52;
    t[45] = 62; t[43] = 62; // '-' '+'
    t[95] = 63; t[47] = 63; // '_' '/'
    return t;
})();

function createShardDecoder(shards, verified) {
    var job = { done: false, result: null };
    if (!shards || !shards.length) { job.done = true; return job; }
    var starts = [], total = 0;
    for (var i = 0; i < shards.length; i++) {
        var s = shards[i];
        if (typeof s !== "string") { job.done = true; return job; }
        var st = skipLeadingSpace(s);
        var len = s.length - st;
        if (len <= 32 || (!verified && !shardValid(s))) { job.done = true; return job; }
        starts.push(st);
        total += len - 32;
    }
    if (total < 2) { job.done = true; return job; }
    var n = total - 1;
    var buf = typeof Uint8Array === "function" ? new Uint8Array(n) : new Array(n);
    var stage = 0; // 0=copy+swap, 1=b64, 2=utf8
    var si = 0, sj = starts[0] + 33, pos = 0;
    var b64i = 0, b64n = 0, q0 = 0, q1 = 0, q2 = 0, ql = 0;
    var uIdx = 0, parts = [], codes = [];

    job.step = function (budget) {
        if (job.done) return;
        var limit = budget > 0 ? budget : 0x7fffffff;
        if (stage === 0) {
            var left = limit;
            while (si < shards.length && left > 0) {
                var s = shards[si], slen = s.length;
                var stop = sj + left < slen ? sj + left : slen;
                for (var j = sj; j < stop; j++) buf[pos++] = s.charCodeAt(j) & 255;
                left -= stop - sj;
                sj = stop;
                if (sj >= slen) {
                    si++;
                    if (si < shards.length) sj = starts[si] + 32;
                }
            }
            if (si < shards.length) return;
            shards = null;
            var tailLen = Math.floor((n + 9) / 10);
            if (tailLen > 4) tailLen = 4;
            var positions = swapPositions(n, buf, n - tailLen, tailLen);
            if (!positions || (positions.length & 1)) { buf = null; job.done = true; return; }
            for (var pair = positions.length; pair >= 2; pair -= 2) {
                for (var delta = 1; delta >= 0; delta--) {
                    var l = positions[pair - 1] + delta, r = positions[pair - 2] + delta;
                    if (l >= n || r >= n) continue;
                    var tmp = buf[l]; buf[l] = buf[r]; buf[r] = tmp;
                }
            }
            stage = 1;
            if (budget > 0) return;
        }
        if (stage === 1) {
            var map = B64_MAP;
            var stop = b64i + limit < n ? b64i + limit : n;
            while (b64i + 3 < stop) {
                if (ql === 0) {
                    var c0 = buf[b64i], c1 = buf[b64i + 1], c2 = buf[b64i + 2], c3 = buf[b64i + 3];
                    var v0 = c0 < 128 ? map[c0] : -1, v1 = c1 < 128 ? map[c1] : -1;
                    var v2 = c2 < 128 ? map[c2] : -1, v3 = c3 < 128 ? map[c3] : -1;
                    if ((v0 | v1 | v2 | v3) >= 0) {
                        buf[b64n++] = (v0 << 2) | (v1 >> 4);
                        buf[b64n++] = ((v1 << 4) | (v2 >> 2)) & 255;
                        buf[b64n++] = ((v2 << 6) | v3) & 255;
                        b64i += 4;
                        continue;
                    }
                }
                var c = buf[b64i++], v = c < 128 ? map[c] : -1;
                if (v < 0) continue;
                if (ql === 0) { q0 = v; ql = 1; }
                else if (ql === 1) { q1 = v; ql = 2; }
                else if (ql === 2) { q2 = v; ql = 3; }
                else {
                    buf[b64n++] = (q0 << 2) | (q1 >> 4);
                    buf[b64n++] = ((q1 << 4) | (q2 >> 2)) & 255;
                    buf[b64n++] = ((q2 << 6) | v) & 255;
                    ql = 0;
                }
            }
            while (b64i < stop) {
                var c = buf[b64i++], v = c < 128 ? map[c] : -1;
                if (v < 0) continue;
                if (ql === 0) { q0 = v; ql = 1; }
                else if (ql === 1) { q1 = v; ql = 2; }
                else if (ql === 2) { q2 = v; ql = 3; }
                else {
                    buf[b64n++] = (q0 << 2) | (q1 >> 4);
                    buf[b64n++] = ((q1 << 4) | (q2 >> 2)) & 255;
                    buf[b64n++] = ((q2 << 6) | v) & 255;
                    ql = 0;
                }
            }
            if (b64i < n) return;
            if (ql === 1) { buf = null; job.done = true; return; }
            if (ql === 2) {
                buf[b64n++] = (q0 << 2) | (q1 >> 4);
            } else if (ql === 3) {
                buf[b64n++] = (q0 << 2) | (q1 >> 4);
                buf[b64n++] = ((q1 << 4) | (q2 >> 2)) & 255;
            }
            stage = 2;
            if (budget > 0) return;
        }
        var uStop = uIdx + limit < b64n ? uIdx + limit : b64n;
        while (uIdx < uStop) {
            var b0 = buf[uIdx], cp = 0xfffd, used = 1;
            if (b0 < 0x80) {
                cp = b0;
            } else if (b0 >= 0xc2 && b0 <= 0xdf && uIdx + 1 < b64n) {
                var b1 = buf[uIdx + 1];
                if ((b1 & 0xc0) === 0x80) { cp = ((b0 & 0x1f) << 6) | (b1 & 0x3f); used = 2; }
            } else if (b0 >= 0xe0 && b0 <= 0xef && uIdx + 2 < b64n) {
                var b1 = buf[uIdx + 1], b2 = buf[uIdx + 2];
                if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80) {
                    var uv = ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f);
                    if (uv >= 0x800 && !(uv >= 0xd800 && uv <= 0xdfff)) { cp = uv; used = 3; }
                }
            } else if (b0 >= 0xf0 && b0 <= 0xf4 && uIdx + 3 < b64n) {
                var b1 = buf[uIdx + 1], b2 = buf[uIdx + 2], b3 = buf[uIdx + 3];
                if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80 && (b3 & 0xc0) === 0x80) {
                    var uv = ((b0 & 0x07) << 18) | ((b1 & 0x3f) << 12) | ((b2 & 0x3f) << 6) | (b3 & 0x3f);
                    if (uv >= 0x10000 && uv <= 0x10ffff) { cp = uv; used = 4; }
                }
            }
            uIdx += used;
            if (cp <= 0xffff) codes.push(cp);
            else {
                var u = cp - 0x10000;
                codes.push(0xd800 + (u >> 10), 0xdc00 + (u & 0x3ff));
            }
            if (codes.length >= 256) {
                parts.push(String.fromCharCode.apply(null, codes));
                codes.length = 0;
            }
        }
        if (uIdx < b64n) return;
        if (codes.length) parts.push(String.fromCharCode.apply(null, codes));
        buf = null;
        job.result = parts.join("");
        parts = null;
        codes = null;
        job.done = true;
    };
    return job;
}

function decodeShards(shards, verified) {
    var job = createShardDecoder(shards, verified);
    if (!job.done) job.step(0);
    return job.result;
}

function classifyResponse(body) {
    if (typeof body !== "string") return { kind: "other" };
    var start = skipLeadingSpace(body);
    var rem = body.length - start;
    if (rem >= 4 && body.charCodeAt(start) === 0x50 && body.charCodeAt(start + 1) === 0x4b &&
        body.charCodeAt(start + 2) === 3 && body.charCodeAt(start + 3) === 4) {
        return { kind: "zip" };
    }
    if (rem > 0 && body.charCodeAt(start) === 123) { // '{'
        try {
            var obj = JSON.parse(start ? body.slice(start) : body);
            if (!obj || typeof obj !== "object" || Array.isArray(obj)) return { kind: "other" };
            var keys = Object.keys(obj);
            if (!keys.length) return { kind: "empty" };
            if (Object.prototype.hasOwnProperty.call(obj, "bookId")) {
                return { kind: "meta", content: typeof obj.content === "string" ? obj.content : "" };
            }
            var rawCode = obj.errCode !== undefined ? obj.errCode :
                obj.errcode !== undefined ? obj.errcode :
                obj.errorCode !== undefined ? obj.errorCode : obj.err_code;
            if (rawCode !== undefined && rawCode !== null) {
                var code = Number(rawCode);
                if (isFinite(code)) return { kind: "error", code: code };
            }
            return { kind: "other" };
        } catch (e) {
            return { kind: "other" };
        }
    }
    if (rem >= 33 && shardValid(body)) {
        return { kind: "shard", shard: start ? body.slice(start) : body };
    }
    return { kind: "other" };
}

/* ---- XHTML and TXT conversion (wr_text.c) ---- */

function isCjk(cp) {
    return (cp >= 0x2e80 && cp <= 0x9fff) || (cp >= 0xac00 && cp <= 0xd7af) ||
        (cp >= 0xf900 && cp <= 0xfaff) || (cp >= 0xfe30 && cp <= 0xfe4f) ||
        (cp >= 0xff00 && cp <= 0xffef) || (cp >= 0x2010 && cp <= 0x2027) ||
        (cp >= 0x2030 && cp <= 0x205e);
}

function isBlank(cp) {
    return cp === 32 || cp === 9 || cp === 10 || cp === 13 || cp === 12 || cp === 11 ||
        cp === 0x3000 || cp === 0xa0 || cp === 0x2028 || cp === 0x2029 || cp === 0xfeff;
}

function cpToStr(cp) {
    if (cp <= 0xffff) return String.fromCharCode(cp);
    var u = cp - 0x10000;
    return String.fromCharCode(0xd800 + (u >> 10), 0xdc00 + (u & 0x3ff));
}

function createTxtNormalizer(input) {
    var job = { done: false, result: "" };
    if (typeof input !== "string" || !input.length) { job.done = true; return job; }
    var i = input.charCodeAt(0) === 0xfeff ? 1 : 0;
    var len = input.length;
    var lines = [];
    job.step = function (budget) {
        if (job.done) return;
        var stopAt = budget > 0 ? i + budget : len;
        if (stopAt > len) stopAt = len;
        while (i < stopAt) {
            var start = i;
            while (i < len) {
                var c = input.charCodeAt(i);
                if (c === 10 || c === 13) break;
                i++;
            }
            var end = i;
            if (i < len && input.charCodeAt(i) === 13 && i + 1 < len && input.charCodeAt(i + 1) === 10) i += 2;
            else if (i < len) i++;
            while (end > start) {
                var tc = input.charCodeAt(end - 1);
                if (tc !== 32 && tc !== 9) break;
                end--;
            }
            if (end === start) continue;
            var hasCtrl = false;
            for (var j = start; j < end; j++) {
                var ch = input.charCodeAt(j);
                if (ch < 32 && ch !== 9) { hasCtrl = true; break; }
            }
            if (!hasCtrl) {
                lines.push(input.slice(start, end));
            } else {
                var segs = [];
                var runStart = start;
                for (var j = start; j < end; j++) {
                    var ch = input.charCodeAt(j);
                    if (ch < 32 && ch !== 9) {
                        if (j > runStart) segs.push(input.slice(runStart, j));
                        runStart = j + 1;
                    }
                }
                if (end > runStart) segs.push(input.slice(runStart, end));
                if (segs.length) lines.push(segs.join(""));
            }
        }
        if (i < len) return;
        job.result = lines.length ? lines.join("\n") + "\n" : "";
        lines = null;
        job.done = true;
    };
    return job;
}

function normalizeTxt(input) {
    var job = createTxtNormalizer(input);
    if (!job.done) job.step(0);
    return job.result;
}

var ENTITIES = {
    amp: 38, lt: 60, gt: 62, quot: 34, apos: 39,
    nbsp: 32, ensp: 32, emsp: 32, thinsp: 32, zwnj: 0, zwj: 0,
    hellip: 0x2026, mdash: 0x2014, ndash: 0x2013, lsquo: 0x2018, rsquo: 0x2019,
    ldquo: 0x201c, rdquo: 0x201d, laquo: 0xab, raquo: 0xbb, copy: 0xa9,
    reg: 0xae, trade: 0x2122, middot: 0xb7, bull: 0x2022, times: 0xd7,
    divide: 0xf7, deg: 0xb0, plusmn: 0xb1, sect: 0xa7, para: 0xb6,
    prime: 0x2032, Prime: 0x2033, dagger: 0x2020, Dagger: 0x2021, permil: 0x2030,
    lsaquo: 0x2039, rsaquo: 0x203a, minus: 0x2212, infin: 0x221e, ne: 0x2260,
    le: 0x2264, ge: 0x2265, larr: 0x2190, uarr: 0x2191, rarr: 0x2192,
    darr: 0x2193, circ: 0x2c6, tilde: 0x2dc
};

var BLOCK_TAGS = {
    p: 1, div: 1, section: 1, article: 1, blockquote: 1, ul: 1, ol: 1, dl: 1, dt: 1, dd: 1,
    table: 1, thead: 1, tbody: 1, tfoot: 1, tr: 1, caption: 1, figure: 1, figcaption: 1,
    pre: 1, hr: 1, body: 1, html: 1, header: 1, footer: 1, aside: 1, nav: 1, address: 1,
    main: 1, center: 1, form: 1, fieldset: 1, details: 1, summary: 1
};

var SKIP_TAGS = {
    head: 1, script: 1, style: 1, rt: 1, rp: 1, title: 1, svg: 1, math: 1, noscript: 1,
    template: 1, iframe: 1, object: 1, embed: 1, select: 1, button: 1, canvas: 1,
    audio: 1, video: 1, map: 1
};

function findCi(hay, from, needle) {
    var nl = needle.length;
    var limit = hay.length - nl;
    for (var i = from; i <= limit; i++) {
        var j = 0;
        while (j < nl) {
            var a = hay.charCodeAt(i + j);
            if (a >= 65 && a <= 90) a += 32;
            if (a !== needle.charCodeAt(j)) break;
            j++;
        }
        if (j === nl) return i;
    }
    return -1;
}

function createXhtmlConverter(input) {
    var job = { done: false, result: "" };
    if (typeof input !== "string" || !input.length) { job.done = true; return job; }
    var len = input.length;
    var parts = [];
    var lineOpen = false;
    var pendingSpace = false;
    var noIndent = false;
    var inLi = false;
    var bulletUsed = false;
    var hasPrev = false;
    var prevCp = 0;

    function endLine() {
        if (lineOpen) parts.push("\n");
        lineOpen = false;
        pendingSpace = false;
        noIndent = false;
    }

    function startLine() {
        if (inLi && !bulletUsed) {
            parts.push("\u3000\u3000\u00b7 ");
            bulletUsed = true;
        } else if (!noIndent) {
            parts.push("\u3000\u3000");
        }
        lineOpen = true;
    }

    function emitRun(firstCp, lastCp, slice) {
        var cont = lineOpen;
        if (!cont) startLine();
        if (cont && pendingSpace) {
            if (!(hasPrev && isCjk(prevCp) && isCjk(firstCp))) parts.push(" ");
            pendingSpace = false;
        }
        parts.push(slice);
        prevCp = lastCp;
        hasPrev = true;
    }

    function emitCp(cp, raw) {
        if (cp < 32 && !isBlank(cp)) return;
        if (isBlank(cp)) {
            pendingSpace = true;
            return;
        }
        emitRun(cp, cp, raw);
    }

    function emitText(str) {
        var slen = str.length;
        var k = 0;
        while (k < slen) {
            var c1 = str.charCodeAt(k);
            if (isBlank(c1)) {
                pendingSpace = true;
                k++;
                continue;
            }
            if (c1 < 32) { k++; continue; }
            var start = k;
            var firstCp = c1;
            var lastCp = c1;
            if (c1 >= 0xd800 && c1 <= 0xdbff && k + 1 < slen) {
                var low0 = str.charCodeAt(k + 1);
                if (low0 >= 0xdc00 && low0 <= 0xdfff) {
                    firstCp = 0x10000 + ((c1 - 0xd800) << 10) + low0 - 0xdc00;
                    lastCp = firstCp;
                    k += 2;
                } else k++;
            } else k++;
            while (k < slen) {
                var cc = str.charCodeAt(k);
                if (cc < 32 || isBlank(cc)) break;
                if (cc >= 0xd800 && cc <= 0xdbff && k + 1 < slen) {
                    var low1 = str.charCodeAt(k + 1);
                    if (low1 >= 0xdc00 && low1 <= 0xdfff) {
                        lastCp = 0x10000 + ((cc - 0xd800) << 10) + low1 - 0xdc00;
                        k += 2;
                        continue;
                    }
                }
                lastCp = cc;
                k++;
            }
            emitRun(firstCp, lastCp, str.slice(start, k));
        }
    }

    var i = 0;
    job.step = function (budget) {
        if (job.done) return;
        var stopAt = budget > 0 ? i + budget : len;
        if (stopAt > len) stopAt = len;
        while (i < stopAt) {
        var c = input.charCodeAt(i);
        if (c === 60) { // '<'
            if (i + 1 < len && input.charCodeAt(i + 1) === 33) { // '!'
                if (input.slice(i, i + 4) === "<!--") {
                    var endComment = input.indexOf("-->", i + 4);
                    i = endComment >= 0 ? endComment + 3 : len;
                } else if (input.slice(i, i + 9) === "<![CDATA[") {
                    var endCdata = input.indexOf("]]>", i + 9);
                    emitText(input.slice(i + 9, endCdata >= 0 ? endCdata : len));
                    i = endCdata >= 0 ? endCdata + 3 : len;
                } else {
                    var endDecl = input.indexOf(">", i + 2);
                    i = endDecl >= 0 ? endDecl + 1 : len;
                }
                continue;
            }
            if (i + 1 < len && input.charCodeAt(i + 1) === 63) { // '?'
                var endPi = input.indexOf("?>", i + 2);
                i = endPi >= 0 ? endPi + 2 : len;
                continue;
            }
            var closing = i + 1 < len && input.charCodeAt(i + 1) === 47; // '/'
            var j = i + (closing ? 2 : 1);
            var nameStart = j;
            while (j < len) {
                var nc = input.charCodeAt(j);
                if (!alnum(nc) && nc !== 45 && nc !== 95 && nc !== 58) break;
                j++;
            }
            var rawName = input.slice(nameStart, j);
            var name = rawName.toLowerCase();
            var quote = 0;
            while (j < len && (quote || input.charCodeAt(j) !== 62)) {
                var qc = input.charCodeAt(j);
                if (quote) {
                    if (qc === quote) quote = 0;
                } else if (qc === 34 || qc === 39) {
                    quote = qc;
                }
                j++;
            }
            var selfClosing = j > nameStart + rawName.length && j > 0 && input.charCodeAt(j - 1) === 47;
            i = j < len ? j + 1 : len;
            if (!name.length) continue;

            if (name === "br") {
                if (lineOpen) parts.push("\n");
                lineOpen = false;
                pendingSpace = false;
                noIndent = true;
                continue;
            }
            if (name === "img") {
                emitRun(0xff3b, 0xff3d, "\uff3b\u56fe\u7247\uff3d"); // ［图片］
                continue;
            }
            if (name.length === 2 && name.charCodeAt(0) === 104 &&
                name.charCodeAt(1) >= 49 && name.charCodeAt(1) <= 54) {
                endLine();
                if (!closing) noIndent = true;
                continue;
            }
            if (name === "li") {
                endLine();
                if (closing) {
                    inLi = false;
                } else {
                    inLi = true;
                    bulletUsed = false;
                }
                continue;
            }
            if (name === "td" || name === "th") {
                pendingSpace = true;
                continue;
            }
            if (!closing && !selfClosing && SKIP_TAGS[name]) {
                var at = findCi(input, i, "</" + name);
                if (at < 0) {
                    i = len;
                } else {
                    var gt = input.indexOf(">", at + 2 + name.length);
                    i = gt >= 0 ? gt + 1 : len;
                }
                if (name !== "rt" && name !== "rp") endLine();
                continue;
            }
            if (BLOCK_TAGS[name]) endLine();
            continue;
        }
        if (c === 38) { // '&'
            var semi = 0;
            while (semi < 12 && i + semi < len && input.charCodeAt(i + semi) !== 59) semi++;
            var done = false;
            if (semi > 1 && semi < 12 && i + semi < len) {
                var ent = input.slice(i + 1, i + semi);
                var cp = -1;
                if (ent.length > 1 && ent.charCodeAt(0) === 35) { // '#'
                    var hex = ent.charCodeAt(1) === 120 || ent.charCodeAt(1) === 88;
                    var num = 0;
                    var ok = ent.length > (hex ? 2 : 1);
                    for (var k = hex ? 2 : 1; ok && k < ent.length; k++) {
                        var d = hex ? hexVal(ent.charCodeAt(k)) : ent.charCodeAt(k) - 48;
                        if (d < 0 || (!hex && d > 9)) ok = false;
                        else num = num * (hex ? 16 : 10) + d;
                    }
                    if (ok && num <= 0x10ffff && !(num >= 0xd800 && num <= 0xdfff)) cp = num;
                } else if (Object.prototype.hasOwnProperty.call(ENTITIES, ent)) {
                    cp = ENTITIES[ent];
                }
                if (cp >= 0) {
                    if (cp > 0) emitCp(cp, cpToStr(cp));
                    i += semi + 1;
                    done = true;
                }
            }
            if (!done) {
                emitRun(38, 38, "&");
                i++;
            }
            continue;
        }
        if (isBlank(c)) {
            pendingSpace = true;
            i++;
            continue;
        }
        if (c < 32) {
            i++;
            continue;
        }
        var runStart = i;
        var firstCp = c;
        var lastCp = c;
        if (c >= 0xd800 && c <= 0xdbff && i + 1 < len) {
            var low = input.charCodeAt(i + 1);
            if (low >= 0xdc00 && low <= 0xdfff) {
                firstCp = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
                lastCp = firstCp;
                i += 2;
            } else i++;
        } else i++;
        while (i < len) {
            var cc = input.charCodeAt(i);
            if (cc === 60 || cc === 38 || cc < 32 || isBlank(cc)) break;
            if (cc >= 0xd800 && cc <= 0xdbff && i + 1 < len) {
                var low2 = input.charCodeAt(i + 1);
                if (low2 >= 0xdc00 && low2 <= 0xdfff) {
                    lastCp = 0x10000 + ((cc - 0xd800) << 10) + low2 - 0xdc00;
                    i += 2;
                    continue;
                }
            }
            lastCp = cc;
            i++;
        }
        emitRun(firstCp, lastCp, input.slice(runStart, i));
        }
        if (i < len) return;
        endLine();
        job.result = parts.join("");
        parts = null;
        job.done = true;
    };
    return job;
}

function xhtmlToText(input) {
    var job = createXhtmlConverter(input);
    if (!job.done) job.step(0);
    return job.result;
}

/* ---- Chapter heading and title dedup (wr_store.c + reader/text.c) ---- */

var CN_NUMS = "\u96f6\u3007\u4e00\u4e8c\u4e09\u56db\u4e94\u516d\u4e03\u516b\u4e5d\u5341\u767e\u5343\u4e07\u842c\u4e24\u5169\u58f9\u8d30\u53c1\u8086\u4f0d\u9646\u67d2\u634c\u7396\u62fe";
var CN_UNITS = "\u7ae0\u8282\u7bc0\u5377\u56de\u96c6\u90e8\u7bc7\u5e55";
var SPECIAL_HEADINGS = [
    "\u5e8f\u8a00", "\u5e8f\u7ae0", "\u5e8f", "\u524d\u8a00", "\u6954\u5b50", "\u5f15\u5b50",
    "\u5c3e\u58f0", "\u5c3e\u8072", "\u540e\u8bb0", "\u5f8c\u8a18", "\u756a\u5916", "\u7ec8\u7ae0", "\u7d42\u7ae0"
];

function trimHeading(s) {
    if (typeof s !== "string") return "";
    var out = s.replace(/[\x00-\x1f\x7f]/g, " ");
    var a = 0, b = out.length;
    while (a < b && (out.charCodeAt(a) === 32 || out.charCodeAt(a) === 9 || out.charCodeAt(a) === 0x3000)) a++;
    while (b > a && (out.charCodeAt(b - 1) === 32 || out.charCodeAt(b - 1) === 9 || out.charCodeAt(b - 1) === 0x3000)) b--;
    return out.slice(a, b);
}

function isStockHeading(title) {
    if (!title) return false;
    var low = title.toLowerCase();
    var eng = ["chapter", "part", "volume", "book"];
    for (var i = 0; i < eng.length; i++) {
        if (low.indexOf(eng[i]) === 0) {
            var rest = low.slice(eng[i].length);
            var k = 0;
            while (k < rest.length && (rest.charCodeAt(k) === 32 || rest.charCodeAt(k) === 9)) k++;
            if (k < rest.length && rest.charCodeAt(k) >= 48 && rest.charCodeAt(k) <= 57) return true;
        }
    }
    var specialEng = ["prologue", "epilogue", "preface"];
    for (var i = 0; i < specialEng.length; i++) {
        var sp = specialEng[i];
        if (low.indexOf(sp) === 0 && (low.length === sp.length || " :.-".indexOf(low.charAt(sp.length)) >= 0)) {
            return true;
        }
    }
    for (var i = 0; i < SPECIAL_HEADINGS.length; i++) {
        var sh = SPECIAL_HEADINGS[i];
        if (title.indexOf(sh) === 0 &&
            (title.length === sh.length || " :.-\u3000\uff1a".indexOf(title.charAt(sh.length)) >= 0)) {
            return true;
        }
    }
    if (title.charAt(0) === "\u7b2c") { // '第'
        var seen = false;
        for (var i = 1; i < title.length; i++) {
            var ch = title.charAt(i);
            var code = title.charCodeAt(i);
            if ((code >= 48 && code <= 57) || CN_NUMS.indexOf(ch) >= 0) {
                seen = true;
            } else if (ch === " ") {
                continue;
            } else {
                return seen && CN_UNITS.indexOf(ch) >= 0;
            }
        }
    }
    return false;
}

function truncateUtf8(str, maxBytes) {
    var bytes = 0;
    for (var i = 0; i < str.length; i++) {
        var c = str.charCodeAt(i);
        var step = 1, width = 1;
        if (c >= 0xd800 && c <= 0xdbff && i + 1 < str.length) {
            var low = str.charCodeAt(i + 1);
            if (low >= 0xdc00 && low <= 0xdfff) { step = 2; width = 4; }
            else width = 3;
        } else if (c >= 0x800) width = 3;
        else if (c >= 0x80) width = 2;
        if (bytes + width > maxBytes) return str.slice(0, i);
        bytes += width;
        if (step === 2) i++;
    }
    return str;
}

function makeHeading(title, idx, sequence) {
    var clean = trimHeading(title);
    var num = typeof idx === "number" && idx > 0 ? idx : sequence;
    var heading = clean && isStockHeading(clean) ? clean :
        clean ? "\u7b2c" + num + "\u7ae0 " + clean : "\u7b2c" + num + "\u7ae0";
    return truncateUtf8(heading, 96);
}

var TITLE_STRIP = "\u3000 \t\uff1a:\u3001\u3002\uff0c,\u201c\u201d\u2018\u2019\u300a\u300b\u3009";

function normalizeTitle(s) {
    var out = "";
    for (var i = 0; i < s.length; i++) {
        var ch = s.charAt(i);
        if (TITLE_STRIP.indexOf(ch) < 0) out += ch;
    }
    return out;
}

function stripRepeatedTitle(title, body) {
    if (!title || !body) return body;
    var nl = body.indexOf("\n");
    var first = nl >= 0 ? body.slice(0, nl) : body;
    if (!first.length || first.length > 80) return body;
    var want = normalizeTitle(title);
    var have = normalizeTitle(first);
    if (!want || want !== have) return body;
    return nl >= 0 ? body.slice(nl + 1) : "";
}

return {
    encodeId: encodeId,
    contentBody: contentBody,
    md5: md5,
    shardValid: shardValid,
    createShardVerifier: createShardVerifier,
    createShardDecoder: createShardDecoder,
    createXhtmlConverter: createXhtmlConverter,
    createTxtNormalizer: createTxtNormalizer,
    swapPositions: swapPositions,
    decodeShards: decodeShards,
    classifyResponse: classifyResponse,
    xhtmlToText: xhtmlToText,
    normalizeTxt: normalizeTxt,
    isStockHeading: isStockHeading,
    makeHeading: makeHeading,
    stripRepeatedTitle: stripRepeatedTitle
};
})();
