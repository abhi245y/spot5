#include "playplay_leaves.h"

namespace playplay {

static void math_cbb870(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x ^ (y >> (int32_t)(32LL)));
        b = (kTable[(int32_t)(((a & 255LL) + 337LL))] + y);
        c = (x >> (int32_t)(32LL));
        d = (y & 0xffffffffLL);
        d = ((a - 22445LL) ^ (((d >> (int32_t)(8LL)) | (d << (int32_t)(24LL))) - 10761LL));
        e = ((b + 0x54033704LL) ^ (c - d));
        a = (((a - c) + d) & 0xffffffffLL);
        b = ((b & 0xffffffffLL) ^ a);
        *out0 = ((x & 0xffffffffLL) | (e << (int32_t)(32LL)));
        *out1 = (b | (((e + b) ^ a) << (int32_t)(32LL)));
}

static void math_cbb8e4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (y >> (int32_t)(32LL));
        b = ((a + 0x9daaf57eLL) ^ y);
        c = (x >> (int32_t)(32LL));
        d = (x - (((x >> (int32_t)(55LL)) & 511LL) | (c << (int32_t)(9LL))));
        e = (d & 0xffffffffLL);
        f = (-((e >> (int32_t)(14LL)) | (e << (int32_t)(18LL))));
        g = ((a + f) & 0xffffffffLL);
        h = (b ^ ((g >> (int32_t)(22LL)) | (g << (int32_t)(10LL))));
        i = (h + a);
        d = ((((((y + i) - b) + c) + 0x7b3e8cd5LL) ^ ((((d - (a * 2LL)) - (y * 2LL)) - (c * 2LL)) + b)) & 0xffffffffLL);
        e = (((((y - e) + g) + c) + a) & 0xffffffffLL);
        e = ((e >> (int32_t)(15LL)) | (e << (int32_t)(17LL)));
        a = (((((y - b) + (h * 2LL)) + c) + a) + e);
        b = (((((i + f) + 0x97b7a1ccLL) ^ (h + e)) & 0xffffffffLL) | ((((((((d >> (int32_t)(19LL)) | (d << (int32_t)(13LL))) - 27957LL) ^ (a + 0x97b74153LL)) + i) + f) - 0x68485e34LL) << (int32_t)(32LL)));
        *out0 = (d | ((a + 0x97b7a1ccLL) << (int32_t)(32LL)));
        *out1 = b;
}

static void math_cbb984(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = kTable[(int32_t)(((y & 255LL) + 276LL))];
        c = (x >> (int32_t)(32LL));
        d = ((y >> (int32_t)(32LL)) ^ a);
        e = (((d * 0x7185b5c4LL) ^ y) & 0xffffffffLL);
        f = ((b + c) ^ e);
        b = ((d - b) - c);
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = (((b & 0xffffffffLL) ^ e) | ((b - f) << (int32_t)(32LL)));
}

static void math_cbb9e0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        a = (y >> (int32_t)(32LL));
        b = (y * 417463390LL);
        c = (x >> (int32_t)(32LL));
        d = (((((a * 417463389LL) + b) + c) + 0x63146ff5LL) & 0xffffffffLL);
        e = ((d >> (int32_t)(23LL)) | (d << (int32_t)(9LL)));
        f = ((((x - (y * 2LL)) - a) + 0x9ceb900bLL) & 0xffffffffLL);
        g = (((((-x) - c) + a) - 768755204LL) & 0xffffffffLL);
        h = ((((f >> (int32_t)(19LL)) | (f << (int32_t)(13LL))) + ((g >> (int32_t)(16LL)) | (g << (int32_t)(16LL)))) ^ (a + y));
        d = ((h + d) & 0xffffffffLL);
        i = ((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL)));
        j = (-((f >> (int32_t)(8LL)) | (f << (int32_t)(24LL))));
        d = (((d + f) + e) ^ (g - j));
        *out0 = ((((f - i) + e) & 0xffffffffLL) | (((((((((h * 2LL) + (a * 417463388LL)) + b) + (c * 2LL)) + j) + x) + d) + 0x90e6b5f9LL) << (int32_t)(32LL)));
        *out1 = (((((h - d) - g) + j) & 0xffffffffLL) | ((((d - f) + i) - e) << (int32_t)(32LL)));
}

static void math_cbba78(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (y >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 502LL))] ^ y);
        c = (x >> (int32_t)(32LL));
        d = (c - y);
        e = (kTable[(int32_t)(((b & 255LL) + 288LL))] ^ d);
        c = (-(((x >> (int32_t)(44LL)) & 0xfffffLL) | (c << (int32_t)(20LL))));
        a = ((((d + a) + x) + c) & 0xffffffffLL);
        c = (((x + c) - d) & 0xffffffffLL);
        b = (b ^ (((a >> (int32_t)(16LL)) | (a << (int32_t)(16LL))) + ((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL)))));
        d = (((e + b) & 0xffffffffLL) ^ c);
        a = ((c + e) ^ a);
        b = ((a + b) & 0xffffffffLL);
        c = (b ^ e);
        *out0 = (d | (c << (int32_t)(32LL)));
        *out1 = (b | (((a + d) + c) << (int32_t)(32LL)));
}

static void math_cbbaf0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        c = (kTable[(int32_t)((((x - a) & 255LL) + 401LL))] + b);
        d = kTable[(int32_t)(((c & 255LL) + 418LL))];
        e = (y & 0xffffffffLL);
        f = ((((((e >> (int32_t)(22LL)) | (e << (int32_t)(10LL))) - 7958LL) ^ (b - 27841LL)) & 0xffffffffLL) ^ a);
        b = (b ^ e);
        e = ((b >> (int32_t)(16LL)) | (b << (int32_t)(16LL)));
        g = ((f >> (int32_t)(27LL)) | (f << (int32_t)(5LL)));
        h = (((((((x - (f * 378959407LL)) - (d * 378959408LL)) + e) + g) - a) - b) & 0xffffffffLL);
        a = ((((e + x) - a) + g) & 0xffffffffLL);
        c = (c ^ ((a >> (int32_t)(27LL)) | (a << (int32_t)(5LL))));
        e = (((d + b) - c) & 0xffffffffLL);
        a = (((a + f) + c) - b);
        c = (((f - ((((e >> (int32_t)(14LL)) | (e << (int32_t)(18LL))) - 28086LL) ^ (a - 26723LL))) + d) & 0xffffffffLL);
        *out0 = (h | (c << (int32_t)(32LL)));
        *out1 = ((((((h * 2LL) + d) + ((f + d) * 378959408LL)) + b) & 0xffffffffLL) | (((a - ((h >> (int32_t)(23LL)) | (h << (int32_t)(9LL)))) - ((c >> (int32_t)(7LL)) | (c << (int32_t)(25LL)))) << (int32_t)(32LL)));
}

static void math_cbbbc0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = ((x >> (int32_t)(32LL)) - y);
        d = (((y - b) + 0x731ad17cLL) ^ c);
        c = kTable[(int32_t)(((c & 255LL) + 201LL))];
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((((c + ((c + b) * 0x576d3044LL)) + y) + 0x731ad17cLL) & 0xffffffffLL) | (((c + b) + d) << (int32_t)(32LL)));
}

static void math_cbbc28(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (((b * (-0x3e442f89LL)) ^ y) & 0xffffffffLL);
        d = (((y + 0x402b951dLL) ^ (x >> (int32_t)(32LL))) & 0xffffffffLL);
        e = (c - kTable[(int32_t)((((b - d) & 255LL) + 142LL))]);
        c = (c ^ d);
        f = (kTable[(int32_t)(((e & 255LL) + 232LL))] ^ c);
        b = ((c + b) - d);
        c = ((e ^ b) & 0xffffffffLL);
        d = (f ^ c);
        e = ((d >> (int32_t)(25LL)) | (d << (int32_t)(7LL)));
        f = (-((((f >> (int32_t)(13LL)) | (f << (int32_t)(19LL))) + 18932LL) ^ (c - 16634LL)));
        g = (-kTable[(int32_t)((((b + f) & 255LL) + 240LL))]);
        h = ((c + g) & 0xffffffffLL);
        i = ((h >> (int32_t)(31LL)) | (h << (int32_t)(1LL)));
        c = ((((((b + e) + f) + i) * 56905101LL) + c) + g);
        d = ((h + d) & 0xffffffffLL);
        g = ((c & 0xffffffffLL) ^ d);
        b = ((((b + f) + e) + i) ^ ((d >> (int32_t)(26LL)) | (d << (int32_t)(6LL))));
        *out0 = (a | (g << (int32_t)(32LL)));
        *out1 = (((c - kTable[(int32_t)(((b & 255LL) + 2LL))]) & 0xffffffffLL) | ((b ^ ((g >> (int32_t)(10LL)) | (g << (int32_t)(22LL)))) << (int32_t)(32LL)));
}

static void math_cbbd04(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = ((x ^ (((x >> (int32_t)(34LL)) & 0x3fffffffLL) | (a << (int32_t)(30LL)))) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        *out0 = (b | ((a + y) << (int32_t)(32LL)));
        *out1 = ((((c * 798456251LL) ^ y) & 0xffffffffLL) | ((b + c) << (int32_t)(32LL)));
}

static void math_cbbd34(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        a = (x >> (int32_t)(32LL));
        b = (a * 0x571862ddLL);
        c = (y * (-0x571862ddLL));
        d = (y >> (int32_t)(32LL));
        e = kTable[(int32_t)(((a & 255LL) + 505LL))];
        f = (((d - e) - x) & 0xffffffffLL);
        a = (a - y);
        e = ((e + x) ^ (a - 535091863LL));
        g = ((((f >> (int32_t)(13LL)) | (f << (int32_t)(19LL))) + 24965LL) ^ (e - 31614LL));
        f = (f ^ e);
        h = (f * 0x571862ddLL);
        a = (a - g);
        e = (a ^ e);
        d = (d ^ y);
        i = ((a + f) ^ ((d - g) - f));
        j = (((((a * 0x571862ddLL) + h) + e) ^ (i - 0xc5d1060LL)) & 0xffffffffLL);
        k = kTable[(int32_t)(((e & 255LL) + 488LL))];
        f = ((f + k) & 0xffffffffLL);
        l = ((f >> (int32_t)(16LL)) | (f << (int32_t)(16LL)));
        *out0 = (j | (((((((((i - d) - (g * 0x571862dcLL)) + h) - k) + b) + c) + e) - l) << (int32_t)(32LL)));
        *out1 = ((((((((((d + (g * 0x571862dcLL)) - h) + k) - b) - c) - e) + l) + j) & 0xffffffffLL) | (((((f - (a * 0x571862ddLL)) - h) - e) ^ j) << (int32_t)(32LL)));
}

static void math_cbbdfc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) - (y * 2LL));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (c * 0x6558cc86LL);
        c = (kTable[(int32_t)(((((y + b) - 52LL) & 255LL) + 264LL))] ^ c);
        e = (((d + y) - kTable[(int32_t)(((c & 255LL) + 383LL))]) & 0xffffffffLL);
        c = (c - kTable[(int32_t)((((((d * 127LL) + b) - 97LL) & 255LL) + 322LL))]);
        b = ((b - d) - ((((e >> (int32_t)(7LL)) | (e << (int32_t)(25LL))) - 2703LL) ^ (c + 28095LL)));
        d = ((e - c) & 0xffffffffLL);
        e = ((d >> (int32_t)(9LL)) | (d << (int32_t)(23LL)));
        f = (b + e);
        b = ((b + 0x41b8759fLL) & 0xffffffffLL);
        b = (((((b >> (int32_t)(26LL)) | (b << (int32_t)(6LL))) + e) ^ c) & 0xffffffffLL);
        c = ((((f + 0x41b8b5beLL) & 0xffffffffLL) ^ d) ^ ((((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL))) + 4311LL) & 0xffffffffLL));
        b = (b ^ ((f + 0x41b8759fLL) & 0xffffffffLL));
        *out0 = (a | (((f - c) + 0x41b8759fLL) << (int32_t)(32LL)));
        *out1 = ((c ^ b) | ((((c - f) + b) + 0x4d1c629eLL) << (int32_t)(32LL)));
}

static void math_cbbee8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (kTable[(int32_t)(((((a - b) - y) & 255LL) + 55LL))] ^ ((x - a) & 0xffffffffLL));
        d = (kTable[(int32_t)(((b & 255LL) + 19LL))] ^ (y & 0xffffffffLL));
        a = (((d + a) - b) - y);
        b = (c ^ (a & 0xffffffffLL));
        e = ((x - y) & 0xffffffffLL);
        d = (d ^ (((e >> (int32_t)(19LL)) | (e << (int32_t)(13LL))) & 0xffffffffLL));
        f = ((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL)));
        g = (f * 2LL);
        c = (((c + 0x9f41087fLL) & 0xffffffffLL) ^ e);
        e = ((c >> (int32_t)(15LL)) | (c << (int32_t)(17LL)));
        h = (e * 2LL);
        i = ((b >> (int32_t)(26LL)) | (b << (int32_t)(6LL)));
        j = ((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL)));
        k = ((c >> (int32_t)(5LL)) | (c << (int32_t)(27LL)));
        l = (((((((d + c) - k) - j) + i) * 46113590LL) - 477444786LL) ^ (((((a - f) - e) - d) + j) + k));
        e = kTable[(int32_t)((((((((((-d) - a) + e) + f) + b) + k) + j) & 255LL) + 393LL))];
        *out0 = (((((h - (a * 2LL)) + g) + b) & 0xffffffffLL) | (l << (int32_t)(32LL)));
        *out1 = (((((((((c * 2LL) + (i * 2LL)) + d) - j) - k) + e) + 0x809059e5LL) & 0xffffffffLL) | ((((((((l - (a * 2LL)) + e) + c) + h) + g) + b) + i) << (int32_t)(32LL)));
}

static void math_cbbfbc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (((y + 0x6ba2d8e6LL) & 0xffffffffLL) ^ a);
        c = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        a = (kTable[(int32_t)(((a & 255LL) + 40LL))] ^ (x & 0xffffffffLL));
        d = (((((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL))) + ((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL)))) & 0xffffffffLL) ^ c);
        e = ((c + y) & 0xffffffffLL);
        f = (d ^ e);
        g = (((b + e) + f) & 0xffffffffLL);
        a = (((a - ((e >> (int32_t)(4LL)) | (e << (int32_t)(28LL)))) - b) & 0xffffffffLL);
        b = (((((b + c) + y) - f) * 8697063LL) + (g ^ a));
        c = (b & 0xffffffffLL);
        a = (a ^ e);
        e = (((g - (f * 2LL)) ^ ((a >> (int32_t)(13LL)) | (a << (int32_t)(19LL)))) & 0xffffffffLL);
        f = (c ^ (((e >> (int32_t)(30LL)) | (e << (int32_t)(2LL))) & 0xffffffffLL));
        d = (g ^ d);
        a = ((((((d >> (int32_t)(24LL)) | (d << (int32_t)(8LL))) + 9896LL) ^ (b - 2401LL)) & 0xffffffffLL) ^ a);
        b = (e ^ ((a >> (int32_t)(21LL)) | (a << (int32_t)(11LL))));
        c = (d - ((((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL))) - 3404LL) ^ (e + 25042LL)));
        *out0 = (f | (b << (int32_t)(32LL)));
        *out1 = ((((c + f) & 0xffffffffLL) ^ a) | (((c - f) - b) << (int32_t)(32LL)));
}

static void math_cbc218(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) - y) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((c + y) & 0xffffffffLL) | ((c - ((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL)))) << (int32_t)(32LL)));
}

static void math_cbc244(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x >> (int32_t)(32LL));
        b = (x - a);
        c = ((((a + y) * 0x5e9343b1LL) ^ b) & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        a = (((c - (d * 0x666c9530LL)) - (y * 0x666c952fLL)) + a);
        e = ((((x - (y * 0x71baef5eLL)) + (b * 94959796LL)) - (d * 0x6c11f6aaLL)) & 0xffffffffLL);
        e = ((e >> (int32_t)(19LL)) | (e << (int32_t)(13LL)));
        f = ((c >> (int32_t)(30LL)) | (c << (int32_t)(2LL)));
        g = (((b + d) - f) & 0xffffffffLL);
        h = ((((g >> (int32_t)(6LL)) | (g << (int32_t)(26LL))) - 9699LL) ^ (a + 13031LL));
        *out0 = (((a - e) & 0xffffffffLL) | ((((((((x * 2LL) + (y * 668498802LL)) + (b * 0xb302f0dLL)) + (d * 856205951LL)) + h) + f) + c) << (int32_t)(32LL)));
        *out1 = (((((((y - a) - h) - (g * 92747354LL)) - (f * 92747355LL)) + d) & 0xffffffffLL) | (((g - (a * 0x4c061b58LL)) + (e * 0x4c061b57LL)) << (int32_t)(32LL)));
}

static void math_cbc370(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (y & 0xffffffffLL);
        c = ((b - 13367LL) ^ (((c >> (int32_t)(25LL)) | (c << (int32_t)(7LL))) + 26566LL));
        d = (x >> (int32_t)(32LL));
        e = ((b - kTable[(int32_t)((((c + d) & 255LL) + 29LL))]) & 0xffffffffLL);
        f = ((e >> (int32_t)(18LL)) | (e << (int32_t)(14LL)));
        e = (((((f + (b * 2LL)) + (y * 2LL)) + c) + d) ^ e);
        f = ((f + b) + y);
        g = (f & 0xffffffffLL);
        b = ((((((g >> (int32_t)(21LL)) | (g << (int32_t)(11LL))) + c) + d) + b) + y);
        c = ((f - e) & 0xffffffffLL);
        d = (e + kTable[(int32_t)(((b & 255LL) + 433LL))]);
        e = (-((((c >> (int32_t)(5LL)) | (c << (int32_t)(27LL))) + 2570LL) ^ (d + 28513LL)));
        f = (((b + c) - d) + e);
        b = ((b + e) & 0xffffffffLL);
        b = ((d - ((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL)))) & 0xffffffffLL);
        c = ((c - ((((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL))) + 16498LL) ^ (f - 302789436LL))) - d);
        d = kTable[(int32_t)(((c & 255LL) + 49LL))];
        *out0 = (a | (((f + d) - 302807892LL) << (int32_t)(32LL)));
        *out1 = (((c + kTable[(int32_t)(((((b - f) + 84LL) & 255LL) + 22LL))]) & 0xffffffffLL) | ((((b - (f * 2LL)) - d) + 605615784LL) << (int32_t)(32LL)));
}

static void math_cbc47c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (y >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = ((((((y >> (int32_t)(62LL)) & 3LL) | (a << (int32_t)(2LL))) + ((b >> (int32_t)(20LL)) | (b << (int32_t)(12LL)))) & 0xffffffffLL) ^ c);
        d = ((y - (((((y >> (int32_t)(61LL)) & 7LL) | (a << (int32_t)(3LL))) - 8847LL) ^ (((x - y) - c) - 17170LL))) & 0xffffffffLL);
        e = ((((((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL))) + x) - y) - c) + ((d >> (int32_t)(8LL)) | (d << (int32_t)(24LL))));
        a = (((((y - x) + c) * 361911188LL) + a) & 0xffffffffLL);
        c = (kTable[(int32_t)(((e & 255LL) + 53LL))] ^ a);
        a = ((((e - 3021LL) ^ (((a >> (int32_t)(28LL)) | (a << (int32_t)(4LL))) + 26465LL)) + d) & 0xffffffffLL);
        f = (kTable[(int32_t)(((c & 255LL) + 123LL))] ^ a);
        b = ((b - ((d >> (int32_t)(1LL)) | (d << (int32_t)(31LL)))) & 0xffffffffLL);
        d = (b ^ ((a >> (int32_t)(18LL)) | (a << (int32_t)(14LL))));
        a = (((((b >> (int32_t)(9LL)) | (b << (int32_t)(23LL))) + 17034LL) ^ e) ^ (a - 9656LL));
        b = (kTable[(int32_t)(((a & 255LL) + 508LL))] ^ c);
        c = (((f + d) + b) & 0xffffffffLL);
        e = (c ^ (((d * 0x6edf652bLL) + a) & 0xffffffffLL));
        f = (f - b);
        g = (c ^ kTable[(int32_t)(((f & 255LL) + 369LL))]);
        a = ((((a + c) + (d * 0x6edf652bLL)) & 0xffffffffLL) ^ b);
        *out0 = (e | (g << (int32_t)(32LL)));
        *out1 = (((f ^ ((a >> (int32_t)(13LL)) | (a << (int32_t)(19LL)))) & 0xffffffffLL) | ((a - ((((e >> (int32_t)(11LL)) | (e << (int32_t)(21LL))) + 28341LL) ^ (g - 12867LL))) << (int32_t)(32LL)));
}

static void math_cbc5b8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x ^ (y >> (int32_t)(32LL)));
        b = (y - kTable[(int32_t)(((a & 255LL) + 28LL))]);
        c = (((y * 0x7d36d5daLL) ^ (x >> (int32_t)(32LL))) & 0xffffffffLL);
        a = ((((-c) - b) + a) & 0xffffffffLL);
        d = (b ^ ((a >> (int32_t)(19LL)) | (a << (int32_t)(13LL))));
        b = (kTable[(int32_t)(((b & 255LL) + 53LL))] ^ c);
        c = ((d + 0x5ce390adLL) ^ b);
        a = (a ^ b);
        b = ((a - c) & 0xffffffffLL);
        e = ((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL)));
        a = ((((c - 5765LL) ^ (((a >> (int32_t)(3LL)) | (a << (int32_t)(29LL))) + 3744LL)) + d) & 0xffffffffLL);
        d = ((a >> (int32_t)(13LL)) | (a << (int32_t)(19LL)));
        *out0 = ((x & 0xffffffffLL) | (((c - e) - d) << (int32_t)(32LL)));
        *out1 = ((a ^ (((b >> (int32_t)(9LL)) | (b << (int32_t)(23LL))) & 0xffffffffLL)) | (((((c - e) - d) * 60078933LL) ^ b) << (int32_t)(32LL)));
}

static void math_cbc670(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (y - b);
        d = (y & 0xffffffffLL);
        d = (((x >> (int32_t)(32LL)) - ((d >> (int32_t)(30LL)) | (d << (int32_t)(2LL)))) & 0xffffffffLL);
        b = ((((d >> (int32_t)(23LL)) | (d << (int32_t)(9LL))) + 6264LL) ^ ((c - 1341LL) ^ b));
        e = (-kTable[(int32_t)(((b & 255LL) + 138LL))]);
        d = (((c * 341757537LL) & 0xffffffffLL) ^ d);
        f = (((c + e) & 0xffffffffLL) ^ d);
        b = (b ^ d);
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = ((((c + e) - (b * 830537040LL)) & 0xffffffffLL) | ((((f >> (int32_t)(16LL)) | (f << (int32_t)(16LL))) + b) << (int32_t)(32LL)));
}

static void math_cbc700(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (y & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        a = ((x - ((a >> (int32_t)(23LL)) | (a << (int32_t)(9LL)))) - (((x >> (int32_t)(40LL)) & 0xffffffLL) | (b << (int32_t)(24LL))));
        c = (y >> (int32_t)(32LL));
        *out0 = ((a & 0xffffffffLL) | ((b - kTable[(int32_t)(((y & 255LL) + 226LL))]) << (int32_t)(32LL)));
        *out1 = (((c + y) & 0xffffffffLL) | ((a + c) << (int32_t)(32LL)));
}

static void math_cbc748(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y ^ ((b >> (int32_t)(23LL)) | (b << (int32_t)(9LL))));
        d = (-c);
        e = (x >> (int32_t)(32LL));
        f = (e * (-2LL));
        g = (y * 2LL);
        e = ((((((d - b) + f) + g) + 0x9aec5c59LL) ^ ((c + e) - y)) & 0xffffffffLL);
        b = ((((d - ((((e >> (int32_t)(1LL)) | (e << (int32_t)(31LL))) - 4150LL) ^ (c - 21937LL))) - b) + f) + g);
        c = (((-(b * 2LL)) - d) & 0xffffffffLL);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((((b - ((((c >> (int32_t)(20LL)) | (c << (int32_t)(12LL))) + 2531LL) ^ (b + 15459LL))) - e) - d) & 0xffffffffLL) | (((-(b * 3LL)) - d) << (int32_t)(32LL)));
}

static void math_cbc7d4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = (a ^ y);
        c = (y >> (int32_t)(32LL));
        a = (((((x - (((x >> (int32_t)(55LL)) & 511LL) | (a << (int32_t)(9LL)))) + b) + c) + y) & 0xffffffffLL);
        *out0 = (a | (((b - c) - y) << (int32_t)(32LL)));
        *out1 = (((a - c) & 0xffffffffLL) | ((((y - a) + (c * 2LL)) ^ a) << (int32_t)(32LL)));
}

static void math_cbc810(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = ((x - kTable[(int32_t)(((a & 255LL) + 21LL))]) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        a = (((c + y) & 0xffffffffLL) ^ a);
        d = (b ^ ((a >> (int32_t)(17LL)) | (a << (int32_t)(15LL))));
        e = ((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL)));
        b = (-((b - 14836LL) ^ ((((y >> (int32_t)(52LL)) & 4095LL) | (c << (int32_t)(12LL))) - 15212LL)));
        f = (((y + b) + (((-e) - c) * 710334018LL)) & 0xffffffffLL);
        c = (((e + c) - d) & 0xffffffffLL);
        e = (f ^ c);
        g = (-((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL))));
        h = (-((f >> (int32_t)(28LL)) | (f << (int32_t)(4LL))));
        i = (((d + e) + g) + h);
        a = ((y + b) ^ a);
        b = kTable[(int32_t)((((d - a) & 255LL) + 104LL))];
        c = (c ^ b);
        a = (((a + g) + h) ^ (e + c));
        d = (i + a);
        b = (f ^ b);
        e = kTable[(int32_t)(((i & 255LL) + 430LL))];
        *out0 = ((d & 0xffffffffLL) | ((a ^ ((b >> (int32_t)(20LL)) | (b << (int32_t)(12LL)))) << (int32_t)(32LL)));
        *out1 = (((((e - c) * 0x4dbd6ff9LL) & 0xffffffffLL) ^ b) | (((d + c) - e) << (int32_t)(32LL)));
}

static void math_cbc8ec(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (x - a);
        c = (y & 0xffffffffLL);
        a = (a - ((c >> (int32_t)(19LL)) | (c << (int32_t)(13LL))));
        d = (y >> (int32_t)(32LL));
        *out0 = ((b & 0xffffffffLL) | (a << (int32_t)(32LL)));
        *out1 = ((((d + 0x7d9e587LL) & 0xffffffffLL) ^ c) | ((((a + 15319LL) ^ d) ^ (b + 2882LL)) << (int32_t)(32LL)));
}

static void math_cbcabc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = ((kTable[(int32_t)((((b + y) & 255LL) + 473LL))] + (y * 433106463LL)) + c);
        c = (((b + (y * 433106464LL)) + c) ^ b);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((((kTable[(int32_t)(((c & 255LL) + 136LL))] + b) + y) & 0xffffffffLL) | ((d + c) << (int32_t)(32LL)));
}

static void math_cbcb28(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((y ^ (x >> (int32_t)(32LL))) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (c + y);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | ((((((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL))) + 13139LL) ^ (d + 8119LL)) + c) << (int32_t)(32LL)));
}

static void math_cbcb64(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = ((a + x) & 0xffffffffLL);
        a = (a - y);
        c = (y >> (int32_t)(32LL));
        *out0 = (b | (a << (int32_t)(32LL)));
        *out1 = (((y - (((y >> (int32_t)(35LL)) & 536870911LL) | (c << (int32_t)(29LL)))) & 0xffffffffLL) | ((((((b >> (int32_t)(23LL)) | (b << (int32_t)(9LL))) + 14721LL) ^ (a - 651LL)) + c) << (int32_t)(32LL)));
}

static void math_cbcba0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = y;
        c = (a ^ b);
        a = (((x - y) - a) & 0xffffffffLL);
        d = (kTable[(int32_t)(((c & 255LL) + 11LL))] ^ a);
        e = (y >> (int32_t)(32LL));
        f = (a + e);
        a = ((((a >> (int32_t)(3LL)) | (a << (int32_t)(29LL))) + (((y >> (int32_t)(50LL)) & 16383LL) | (e << (int32_t)(14LL)))) ^ b);
        b = (a ^ (f + 44579393LL));
        e = (((((a - d) + f) - c) - 893238740LL) ^ b);
        a = (((c - a) + b) - e);
        c = ((((d + e) + 716936927LL) ^ (a + 0x62a18ef4LL)) & 0xffffffffLL);
        g = (e ^ kTable[(int32_t)((((((f - (d * 2LL)) + b) + 65LL) & 255LL) + 211LL))]);
        h = kTable[(int32_t)(((g & 255LL) + 277LL))];
        i = ((((a + c) + h) + 0x62a18ef4LL) & 0xffffffffLL);
        a = (a + h);
        b = (((((f - (d * 3LL)) + b) - e) + 420088476LL) & 0xffffffffLL);
        d = (g - ((b >> (int32_t)(8LL)) | (b << (int32_t)(24LL))));
        e = (((a - kTable[(int32_t)(((d & 255LL) + 504LL))]) + 0x62a18ef4LL) & 0xffffffffLL);
        a = (-((((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL))) - 27490LL) ^ (a + 0x62a1c926LL)));
        *out0 = (i | (e << (int32_t)(32LL)));
        *out1 = (((((b + d) + a) + 35429099LL) & 0xffffffffLL) | ((((((i >> (int32_t)(10LL)) | (i << (int32_t)(22LL))) + ((e >> (int32_t)(12LL)) | (e << (int32_t)(20LL)))) + b) + a) << (int32_t)(32LL)));
}

static void math_cbccd0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (y >> (int32_t)(32LL));
        b = (y ^ (((y >> (int32_t)(46LL)) & 262143LL) | (a << (int32_t)(18LL))));
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (((b + a) - c) - x);
        e = (((y * 0x403dd1b5LL) & 0xffffffffLL) ^ c);
        f = ((((e >> (int32_t)(25LL)) | (e << (int32_t)(7LL))) + 32632LL) ^ (b - 32766LL));
        c = (((a - (c * 2LL)) - (x * 2LL)) - f);
        g = (-kTable[(int32_t)(((c & 255LL) + 386LL))]);
        h = (d + g);
        b = (((b + e) ^ d) & 0xffffffffLL);
        d = ((h & 0xffffffffLL) ^ b);
        a = ((((f + b) - e) + g) + a);
        b = (((a - h) ^ c) & 0xffffffffLL);
        c = (h - ((a + 22053LL) ^ (((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL))) + 18957LL)));
        e = ((((((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL))) - 15364LL) ^ a) ^ (c - 12962LL)) & 0xffffffffLL);
        f = (c & 0xffffffffLL);
        a = ((-(a * 0xa365e71LL)) ^ b);
        b = ((((f >> (int32_t)(21LL)) | (f << (int32_t)(11LL))) - 8747LL) ^ (a - 17002LL));
        *out0 = (e | ((b + d) << (int32_t)(32LL)));
        *out1 = (((c - a) & 0xffffffffLL) | ((((a - e) - b) - d) << (int32_t)(32LL)));
}

static void math_cbcdc0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        a = ((y >> (int32_t)(32LL)) ^ x);
        b = (((a * 0x5726da80LL) + (y * 960238320LL)) ^ (x >> (int32_t)(32LL)));
        c = (kTable[(int32_t)(((b & 255LL) + 439LL))] + x);
        d = (c & 0xffffffffLL);
        e = ((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL)));
        f = (e + a);
        g = (f & 0xffffffffLL);
        h = ((g >> (int32_t)(31LL)) | (g << (int32_t)(1LL)));
        c = (c - (h * 2LL));
        i = (y * (-2LL));
        j = kTable[(int32_t)((((((c + (a * 80LL)) + i) - b) & 255LL) + 352LL))];
        k = (j * (-0x78835e58LL));
        e = (((((y + k) + (g * 0x61a49480LL)) + h) + (e * 634916136LL)) & 0xffffffffLL);
        l = (-((e >> (int32_t)(26LL)) | (e << (int32_t)(6LL))));
        h = kTable[(int32_t)(((((((h - (a * 40LL)) + y) + b) + l) & 255LL) + 21LL))];
        a = ((((c + (a * 0x4bb01a50LL)) + i) - b) + h);
        b = (a ^ (f + j));
        c = (((((((k - (g * 0x78835e58LL)) + h) + d) + b) + l) - 0x5d6b4a31LL) & 0xffffffffLL);
        d = (a ^ ((c >> (int32_t)(28LL)) | (c << (int32_t)(4LL))));
        f = ((b - d) & 0xffffffffLL);
        a = ((((a + e) + b) - ((f >> (int32_t)(23LL)) | (f << (int32_t)(9LL)))) & 0xffffffffLL);
        b = (((((a >> (int32_t)(9LL)) | (a << (int32_t)(23LL))) + ((f >> (int32_t)(12LL)) | (f << (int32_t)(20LL)))) & 0xffffffffLL) ^ c);
        c = ((d - ((a >> (int32_t)(16LL)) | (a << (int32_t)(16LL)))) - ((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL))));
        d = ((c * 869855497LL) ^ f);
        a = (((a + c) + d) & 0xffffffffLL);
        b = (a ^ b);
        *out0 = (((c - b) & 0xffffffffLL) | (b << (int32_t)(32LL)));
        *out1 = (a | (d << (int32_t)(32LL)));
}

static void math_cbced4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (y >> (int32_t)(32LL));
        b = (a ^ y);
        c = (x >> (int32_t)(32LL));
        d = (c + y);
        c = (d + (c ^ x));
        a = (c + a);
        e = (b - kTable[(int32_t)(((a & 255LL) + 426LL))]);
        f = kTable[(int32_t)(((e & 255LL) + 309LL))];
        g = (c & 0xffffffffLL);
        a = (((((d - b) + 30541LL) ^ a) ^ (((g >> (int32_t)(16LL)) | (g << (int32_t)(16LL))) - 20031LL)) & 0xffffffffLL);
        e = (e - ((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL))));
        g = ((((f - b) + d) & 0xffffffffLL) ^ kTable[(int32_t)(((e & 255LL) + 310LL))]);
        a = (a ^ (((c - b) + d) & 0xffffffffLL));
        b = ((a >> (int32_t)(4LL)) | (a << (int32_t)(28LL)));
        c = ((c - f) & 0xffffffffLL);
        d = ((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL)));
        f = ((g >> (int32_t)(27LL)) | (g << (int32_t)(5LL)));
        *out0 = (((c + g) & 0xffffffffLL) | (((e + g) + b) << (int32_t)(32LL)));
        *out1 = ((((((e + b) - a) + d) + f) & 0xffffffffLL) | ((((a - d) - f) ^ (((-c) - g) * 0x6a2c336bLL)) << (int32_t)(32LL)));
}

static void math_cbcfa4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (a + y);
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (((((x >> (int32_t)(62LL)) & 3LL) | (c << (int32_t)(2LL))) + x) & 0xffffffffLL);
        c = (((y * 603504426LL) & 0xffffffffLL) ^ c);
        e = ((((b - 1549LL) & 0xffffffffLL) ^ d) ^ ((((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL))) - 4722LL) & 0xffffffffLL));
        a = (d ^ a);
        *out0 = (e | ((c + b) << (int32_t)(32LL)));
        *out1 = ((a ^ (b & 0xffffffffLL)) | ((kTable[(int32_t)(((e & 255LL) + 325LL))] + a) << (int32_t)(32LL)));
}

static void math_cbd018(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (a - kTable[(int32_t)(((y & 255LL) + 102LL))]);
        a = (((a * (-924335779LL)) ^ x) & 0xffffffffLL);
        c = ((b & 0xffffffffLL) ^ a);
        d = (y >> (int32_t)(32LL));
        e = kTable[(int32_t)(((d & 255LL) + 75LL))];
        a = ((a + 0xa00f0eLL) ^ d);
        *out0 = (c | (((b - y) + e) << (int32_t)(32LL)));
        *out1 = (((((y - e) - a) + 993413803LL) & 0xffffffffLL) | ((c + a) << (int32_t)(32LL)));
}

static void math_cbd08c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = ((((((x >> (int32_t)(42LL)) & 4194303LL) | (a << (int32_t)(22LL))) + x) ^ (y >> (int32_t)(32LL))) & 0xffffffffLL);
        c = ((y ^ ((b >> (int32_t)(14LL)) | (b << (int32_t)(18LL)))) & 0xffffffffLL);
        a = (a ^ ((c >> (int32_t)(9LL)) | (c << (int32_t)(23LL))));
        d = (a ^ x);
        b = (b - kTable[(int32_t)(((d & 255LL) + 178LL))]);
        e = ((((b + c) - a) + d) ^ b);
        f = (e ^ (b + c));
        d = ((e + ((((b + c) - a) - f) * 0x4b26b12fLL)) - d);
        g = (d & 0xffffffffLL);
        a = (((((-((g >> (int32_t)(23LL)) | (g << (int32_t)(9LL)))) - b) - c) + a) + f);
        b = ((((e - g) + f) & 0xffffffffLL) ^ kTable[(int32_t)(((a & 255LL) + 197LL))]);
        c = (((g - ((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL)))) - f) & 0xffffffffLL);
        d = ((d - ((c >> (int32_t)(28LL)) | (c << (int32_t)(4LL)))) & 0xffffffffLL);
        e = ((d >> (int32_t)(2LL)) | (d << (int32_t)(30LL)));
        *out0 = (((((a - e) * 814336005LL) + b) & 0xffffffffLL) | ((a - e) << (int32_t)(32LL)));
        *out1 = (d | (c << (int32_t)(32LL)));
}

static void math_cbd144(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = ((((y - 18032LL) ^ x) ^ ((((x >> (int32_t)(61LL)) & 7LL) | (a << (int32_t)(3LL))) - 9443LL)) & 0xffffffffLL);
        c = (b ^ (((y - a) * 0x565701f6LL) + 0x7622bb7aLL));
        d = (y >> (int32_t)(32LL));
        e = (y - d);
        f = (e & 0xffffffffLL);
        f = ((f >> (int32_t)(5LL)) | (f << (int32_t)(27LL)));
        b = (d - ((b >> (int32_t)(22LL)) | (b << (int32_t)(10LL))));
        d = (b & 0xffffffffLL);
        d = ((d >> (int32_t)(21LL)) | (d << (int32_t)(11LL)));
        g = ((((c - a) + y) + f) + d);
        e = ((e - kTable[(int32_t)(((b & 255LL) + 474LL))]) & 0xffffffffLL);
        b = (((b - c) + 0xd3f61154LL) & 0xffffffffLL);
        *out0 = (((g - 916484441LL) & 0xffffffffLL) | ((e ^ ((((a - y) - f) - d) + 916484441LL)) << (int32_t)(32LL)));
        *out1 = ((e ^ b) | ((kTable[(int32_t)((((g - 89LL) & 255LL) + 190LL))] ^ b) << (int32_t)(32LL)));
}

static void math_cbd1fc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = ((((x + y) - (a * 2LL)) - 808657780LL) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        d = ((c + y) & 0xffffffffLL);
        e = (((a - y) + 0xdaaa3481LL) & 0xffffffffLL);
        a = (((x - a) + 0xaa77110dLL) & 0xffffffffLL);
        a = ((((e >> (int32_t)(9LL)) | (e << (int32_t)(23LL))) + ((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL)))) ^ c);
        *out0 = (b | ((((d >> (int32_t)(11LL)) | (d << (int32_t)(21LL))) + e) << (int32_t)(32LL)));
        *out1 = (((a + d) & 0xffffffffLL) | ((a + ((b >> (int32_t)(23LL)) | (b << (int32_t)(9LL)))) << (int32_t)(32LL)));
}

static void math_cbd2dc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = (b ^ ((b - y) - ((y >> (int32_t)(32LL)) ^ a)));
        d = ((c + b) - y);
        b = ((((b * 2LL) - y) - 428390508LL) & 0xffffffffLL);
        c = ((((b >> (int32_t)(26LL)) | (b << (int32_t)(6LL))) + c) & 0xffffffffLL);
        b = ((d & 0xffffffffLL) ^ b);
        e = (-((((c >> (int32_t)(30LL)) | (c << (int32_t)(2LL))) + 8830LL) ^ (b - 28343LL)));
        f = (((d + e) & 0xffffffffLL) ^ b);
        b = (c ^ b);
        c = (((((((f >> (int32_t)(19LL)) | (f << (int32_t)(13LL))) + d) + e) - b) + 0x95d43006LL) ^ b);
        b = ((((((-d) - e) + f) + b) + 0x6a2bcffaLL) & 0xffffffffLL);
        d = ((b >> (int32_t)(9LL)) | (b << (int32_t)(23LL)));
        *out0 = (a | ((c + d) << (int32_t)(32LL)));
        *out1 = ((((b + c) + f) & 0xffffffffLL) | ((((c * 2LL) + f) + d) << (int32_t)(32LL)));
}

static void math_cbd384(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (y >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 200LL))] ^ (y & 0xffffffffLL));
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (((y * 67953449LL) & 0xffffffffLL) ^ c);
        e = ((b + d) & 0xffffffffLL);
        c = (((c + y) ^ x) & 0xffffffffLL);
        f = (e ^ c);
        a = ((a - ((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL)))) - ((d >> (int32_t)(17LL)) | (d << (int32_t)(15LL))));
        *out0 = (f | (e << (int32_t)(32LL)));
        *out1 = ((b ^ (a & 0xffffffffLL)) | ((a - f) << (int32_t)(32LL)));
}

static void math_cbd3dc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) - y);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = (((b + c) ^ y) & 0xffffffffLL);
        b = (b & 0xffffffffLL);
        e = (d ^ b);
        b = (c ^ (((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL))) & 0xffffffffLL));
        c = (d ^ b);
        d = ((e - ((c >> (int32_t)(4LL)) | (c << (int32_t)(28LL)))) & 0xffffffffLL);
        b = ((b - e) & 0xffffffffLL);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((((((b >> (int32_t)(8LL)) | (b << (int32_t)(24LL))) + c) + ((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL)))) & 0xffffffffLL) | ((((d >> (int32_t)(16LL)) | (d << (int32_t)(16LL))) + b) << (int32_t)(32LL)));
}

static void math_cbd434(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (y >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = (x >> (int32_t)(32LL));
        b = (((((y >> (int32_t)(61LL)) & 7LL) | (a << (int32_t)(3LL))) + ((b >> (int32_t)(22LL)) | (b << (int32_t)(10LL)))) ^ c);
        c = (c + x);
        d = ((b ^ c) & 0xffffffffLL);
        e = (y - (((y >> (int32_t)(35LL)) & 536870911LL) | (a << (int32_t)(29LL))));
        *out0 = (d | ((b ^ e) << (int32_t)(32LL)));
        *out1 = ((((e + c) + a) & 0xffffffffLL) | (((c + a) - d) << (int32_t)(32LL)));
}

static void math_cbd478(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (kTable[(int32_t)(((y & 255LL) + 497LL))] ^ (x >> (int32_t)(32LL)));
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = (c ^ y);
        c = (((b * (-322597551LL)) & 0xffffffffLL) ^ c);
        b = ((b + d) + c);
        d = ((((b - 2785LL) ^ (((c >> (int32_t)(23LL)) | (c << (int32_t)(9LL))) - 8138LL)) + d) & 0xffffffffLL);
        c = ((b & 0xffffffffLL) ^ c);
        e = (d ^ c);
        b = (((b - ((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL)))) - ((d >> (int32_t)(22LL)) | (d << (int32_t)(10LL)))) & 0xffffffffLL);
        c = (((b >> (int32_t)(14LL)) | (b << (int32_t)(18LL))) + c);
        d = ((((b + c) + e) - 0x5c10ced3LL) & 0xffffffffLL);
        c = ((e - kTable[(int32_t)(((c & 255LL) + 70LL))]) & 0xffffffffLL);
        b = (((((d >> (int32_t)(19LL)) | (d << (int32_t)(13LL))) + ((c >> (int32_t)(21LL)) | (c << (int32_t)(11LL)))) + b) + e);
        c = (c ^ (((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL))) & 0xffffffffLL));
        d = (((b + 0xa3ef312dLL) & 0xffffffffLL) ^ d);
        *out0 = (a | (((b + c) + 0xa3ef312dLL) << (int32_t)(32LL)));
        *out1 = ((d ^ c) | ((((b + d) + c) + 0xa3ef312dLL) << (int32_t)(32LL)));
}

static void math_cbd550(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x >> (int32_t)(32LL));
        b = ((y * 0x6944f4e5LL) ^ a);
        c = (y >> (int32_t)(32LL));
        d = ((b + y) - c);
        a = kTable[(int32_t)(((a & 255LL) + 435LL))];
        b = ((((y - c) - x) + a) ^ b);
        e = (d - b);
        f = (x * (-2LL));
        g = (a * 2LL);
        b = (b ^ ((y + f) + g));
        h = (e + b);
        d = (d & 0xffffffffLL);
        a = ((((c - x) + a) ^ ((d >> (int32_t)(9LL)) | (d << (int32_t)(23LL)))) & 0xffffffffLL);
        c = (((((a >> (int32_t)(4LL)) | (a << (int32_t)(28LL))) + y) + f) + g);
        a = (a ^ e);
        *out0 = ((h & 0xffffffffLL) | (((c + a) ^ b) << (int32_t)(32LL)));
        *out1 = (((c - a) & 0xffffffffLL) | ((a ^ (h + 0xbeec91fbLL)) << (int32_t)(32LL)));
}

static void math_cbd5e8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (y & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((x - ((a >> (int32_t)(11LL)) | (a << (int32_t)(21LL)))) - (((x >> (int32_t)(59LL)) & 31LL) | (b << (int32_t)(5LL))));
        d = (y >> (int32_t)(32LL));
        *out0 = ((c & 0xffffffffLL) | (((b - ((a >> (int32_t)(25LL)) | (a << (int32_t)(7LL)))) - d) << (int32_t)(32LL)));
        *out1 = (((y - (d * 0x6147ab45LL)) & 0xffffffffLL) | ((c + d) << (int32_t)(32LL)));
}

static void math_cbd624(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (kTable[(int32_t)(((a & 255LL) + 376LL))] ^ x);
        c = (y & 0xffffffffLL);
        a = (a ^ (((c >> (int32_t)(8LL)) | (c << (int32_t)(24LL))) & 0xffffffffLL));
        c = (y >> (int32_t)(32LL));
        d = (c + y);
        e = (d & 0xffffffffLL);
        f = (b ^ (((a >> (int32_t)(10LL)) | (a << (int32_t)(22LL))) + ((e >> (int32_t)(27LL)) | (e << (int32_t)(5LL)))));
        a = (a ^ e);
        e = ((f + a) & 0xffffffffLL);
        b = (b ^ c);
        c = (d - b);
        a = (kTable[(int32_t)(((c & 255LL) + 75LL))] + a);
        d = (e ^ (a & 0xffffffffLL));
        b = ((f * 0x5aea52e5LL) ^ b);
        c = (b ^ c);
        e = ((e >> (int32_t)(26LL)) | (e << (int32_t)(6LL)));
        *out0 = (d | ((a - kTable[(int32_t)(((c & 255LL) + 25LL))]) << (int32_t)(32LL)));
        *out1 = (((((c - b) + e) - d) & 0xffffffffLL) | (((b - e) - kTable[(int32_t)(((d & 255LL) + 309LL))]) << (int32_t)(32LL)));
}

static void math_cbd6d4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (x ^ (((x >> (int32_t)(61LL)) & 7LL) | (a << (int32_t)(3LL))));
        c = (y >> (int32_t)(32LL));
        d = ((b + c) ^ (y - c));
        e = (((kTable[(int32_t)(((((((y * 11LL) - (a * 12LL)) + (b * 2LL)) + (c * 2LL)) & 255LL) + 117LL))] + d) & 0xffffffffLL) | ((((((a * 2LL) - (y * 4LL)) + b) + (c * 3LL)) + d) << (int32_t)(32LL)));
        *out0 = ((((((a + ((a - y) * 0x569dd8f1LL)) + b) - c) - d) & 0xffffffffLL) | ((d ^ ((a - (y * 2LL)) + c)) << (int32_t)(32LL)));
        *out1 = e;
}

static void math_cbd744(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = (a ^ ((b >> (int32_t)(11LL)) | (b << (int32_t)(21LL))));
        d = ((((c + a) + x) + 0xa22aa618LL) & 0xffffffffLL);
        a = ((a + x) & 0xffffffffLL);
        e = (y >> (int32_t)(32LL));
        b = ((((a >> (int32_t)(3LL)) | (a << (int32_t)(29LL))) + (((y >> (int32_t)(39LL)) & 33554431LL) | (e << (int32_t)(25LL)))) ^ b);
        a = (a ^ e);
        *out0 = (d | (((b + 0x418cabc5LL) ^ c) << (int32_t)(32LL)));
        *out1 = (((b + a) & 0xffffffffLL) | ((a - ((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL)))) << (int32_t)(32LL)));
}

static void math_cbd7a0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (((x >> (int32_t)(32LL)) - y) & 0xffffffffLL);
        b = (x ^ (y >> (int32_t)(32LL)));
        c = (kTable[(int32_t)(((b & 255LL) + 370LL))] ^ (y & 0xffffffffLL));
        b = (((((a >> (int32_t)(28LL)) | (a << (int32_t)(4LL))) + b) + ((c >> (int32_t)(3LL)) | (c << (int32_t)(29LL)))) & 0xffffffffLL);
        d = ((b >> (int32_t)(28LL)) | (b << (int32_t)(4LL)));
        e = kTable[(int32_t)(((c & 255LL) + 160LL))];
        f = (((d + c) ^ (e + a)) & 0xffffffffLL);
        a = ((b - e) - a);
        b = (a - ((f >> (int32_t)(17LL)) | (f << (int32_t)(15LL))));
        e = (b & 0xffffffffLL);
        a = (((f + d) + c) + kTable[(int32_t)(((a & 255LL) + 241LL))]);
        c = ((((e >> (int32_t)(22LL)) | (e << (int32_t)(10LL))) + 9284LL) ^ (a + 13767LL));
        a = (a & 0xffffffffLL);
        b = ((b + ((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL)))) & 0xffffffffLL);
        *out0 = ((x & 0xffffffffLL) | ((f - c) << (int32_t)(32LL)));
        *out1 = (((((c + a) - f) ^ ((b >> (int32_t)(25LL)) | (b << (int32_t)(7LL)))) & 0xffffffffLL) | ((b + ((c - f) * 0x70266231LL)) << (int32_t)(32LL)));
}

static void math_cbd860(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) + y) & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((y - ((c >> (int32_t)(14LL)) | (c << (int32_t)(18LL)))) - ((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL))));
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | ((((((b >> (int32_t)(6LL)) | (b << (int32_t)(26LL))) - 31052LL) ^ c) ^ (d - 2985LL)) << (int32_t)(32LL)));
}

static void math_cbd8e8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = (a ^ b);
        d = (y >> (int32_t)(32LL));
        b = ((b >> (int32_t)(8LL)) | (b << (int32_t)(24LL)));
        a = (((x >> (int32_t)(60LL)) & 15LL) | (a << (int32_t)(4LL)));
        e = (-(((y >> (int32_t)(51LL)) & 8191LL) | (d << (int32_t)(13LL))));
        f = ((y + e) + c);
        g = ((((f + b) + x) + a) & 0xffffffffLL);
        f = (((((-((((g >> (int32_t)(2LL)) | (g << (int32_t)(30LL))) + 6474LL) ^ (f - 28645LL))) - y) + g) - e) + d);
        g = (f ^ ((g + (((y - g) + e) * 439153684LL)) - (d * 439153683LL)));
        c = (((((g * 0x7b58ce70LL) + c) + (((((c + d) + b) + x) + a) * 474994629LL)) + (y * 758444090LL)) + (e * 758444090LL));
        a = (((b + x) + a) & 0xffffffffLL);
        b = (((c - (g * 0x7b58ce70LL)) + 16655LL) ^ ((((a >> (int32_t)(2LL)) | (a << (int32_t)(30LL))) - 23045LL) ^ f));
        d = (kTable[(int32_t)(((b & 255LL) + 101LL))] ^ g);
        e = (c - d);
        a = (kTable[(int32_t)((((c - (g * 112LL)) & 255LL) + 145LL))] ^ a);
        f = ((e ^ (a - c)) & 0xffffffffLL);
        c = (((c + b) + a) & 0xffffffffLL);
        c = (d ^ ((c >> (int32_t)(4LL)) | (c << (int32_t)(28LL))));
        a = ((e + b) + (a * 2LL));
        *out0 = (f | ((e - kTable[(int32_t)(((c & 255LL) + 129LL))]) << (int32_t)(32LL)));
        *out1 = (((a + c) & 0xffffffffLL) | ((a ^ (f * (-0x7692b55LL))) << (int32_t)(32LL)));
}

static void math_cbd9fc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = (((a + 531353778LL) ^ x) & 0xffffffffLL);
        a = (kTable[(int32_t)(((y & 255LL) + 60LL))] ^ a);
        c = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        *out0 = (b | (a << (int32_t)(32LL)));
        *out1 = (((y & 0xffffffffLL) ^ c) | ((((a - 5120LL) ^ (((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL))) + 16906LL)) + c) << (int32_t)(32LL)));
}

static void math_cbdab8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        b = ((b >> (int32_t)(20LL)) | (b << (int32_t)(12LL)));
        c = (x >> (int32_t)(32LL));
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        e = ((d >> (int32_t)(11LL)) | (d << (int32_t)(21LL)));
        f = ((((((d + y) * 0x6d6e34f4LL) + b) + c) + e) & 0xffffffffLL);
        d = ((((y * 0x5f027074LL) - (f * 0x6c01f861LL)) + (d * 0x5f027075LL)) ^ f);
        b = (y + (((b + c) + e) * 0x6c01f861LL));
        c = ((b & 0xffffffffLL) ^ f);
        e = (d - c);
        f = ((e - 0xb9a9cbfLL) ^ ((b - d) - c));
        b = (kTable[(int32_t)(((((b - d) - c) & 255LL) + 2LL))] ^ c);
        c = ((((e + (f * 2LL)) + b) + 0x8fc38305LL) & 0xffffffffLL);
        d = (c ^ b);
        b = ((((e + f) + b) - ((c >> (int32_t)(22LL)) | (c << (int32_t)(10LL)))) - ((d >> (int32_t)(30LL)) | (d << (int32_t)(2LL))));
        d = (d - ((b + 0x8fc36e8fLL) ^ (((c >> (int32_t)(23LL)) | (c << (int32_t)(9LL))) - 24050LL)));
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((c ^ kTable[(int32_t)((((b + 5LL) & 255LL) + 505LL))]) | ((d ^ (b + 0x8fc38305LL)) << (int32_t)(32LL)));
}

static void math_cbdbac(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((y & 255LL) + 215LL))] ^ a);
        a = ((x ^ (((x >> (int32_t)(58LL)) & 63LL) | (a << (int32_t)(6LL)))) + b);
        c = (y >> (int32_t)(32LL));
        d = (y - c);
        b = (b ^ kTable[(int32_t)(((d & 255LL) + 228LL))]);
        e = (a - b);
        c = ((c - a) & 0xffffffffLL);
        d = (d - ((((c >> (int32_t)(4LL)) | (c << (int32_t)(28LL))) + 24666LL) ^ (a - 29040LL)));
        a = (c ^ a);
        *out0 = ((e & 0xffffffffLL) | ((d ^ b) << (int32_t)(32LL)));
        *out1 = (((d - a) & 0xffffffffLL) | (((e + a) + 0x8b0d5e8eLL) << (int32_t)(32LL)));
}

static void math_cbdc38(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (y >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 286LL))] ^ (y & 0xffffffffLL));
        c = (x >> (int32_t)(32LL));
        d = (c ^ x);
        e = ((((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL))) + 8105LL) ^ ((a - d) - 32545LL));
        f = ((e + d) & 0xffffffffLL);
        b = (b ^ (((d - a) * 464892719LL) & 0xffffffffLL));
        *out0 = (f | ((((kTable[(int32_t)(((y & 255LL) + 258LL))] ^ c) - b) - a) << (int32_t)(32LL)));
        *out1 = ((((((-e) - a) * 0x9f87d00LL) & 0xffffffffLL) ^ b) | (((((f >> (int32_t)(8LL)) | (f << (int32_t)(24LL))) + e) + a) << (int32_t)(32LL)));
}

static void math_cbdcd4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) + y);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((y ^ ((c >> (int32_t)(19LL)) | (c << (int32_t)(13LL)))) & 0xffffffffLL) | (((b + c) + 0x945313e1LL) << (int32_t)(32LL)));
}

static void math_cbdd08(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (y & 0xffffffffLL);
        b = (x ^ (y >> (int32_t)(32LL)));
        a = ((((((a >> (int32_t)(29LL)) | (a << (int32_t)(3LL))) - 20029LL) ^ (x >> (int32_t)(32LL))) ^ (b + 9582LL)) & 0xffffffffLL);
        c = kTable[(int32_t)(((b & 255LL) + 61LL))];
        d = ((a - y) + c);
        a = ((((((a >> (int32_t)(15LL)) | (a << (int32_t)(17LL))) + 31122LL) ^ ((y - c) + 30535LL)) ^ b) & 0xffffffffLL);
        b = ((a + y) - c);
        c = ((d - kTable[(int32_t)(((b & 255LL) + 101LL))]) & 0xffffffffLL);
        a = (a ^ kTable[(int32_t)(((d & 255LL) + 142LL))]);
        *out0 = ((x & 0xffffffffLL) | (c << (int32_t)(32LL)));
        *out1 = (((b - ((a >> (int32_t)(31LL)) | (a << (int32_t)(1LL)))) & 0xffffffffLL) | ((a - ((c >> (int32_t)(27LL)) | (c << (int32_t)(5LL)))) << (int32_t)(32LL)));
}

static void math_cbddb0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (x >> (int32_t)(32LL));
        b = (((y >> (int32_t)(32LL)) - ((b >> (int32_t)(30LL)) | (b << (int32_t)(2LL)))) - (((x >> (int32_t)(36LL)) & 0xfffffffLL) | (c << (int32_t)(28LL))));
        d = ((b + y) & 0xffffffffLL);
        b = (b & 0xffffffffLL);
        c = ((((d >> (int32_t)(16LL)) | (d << (int32_t)(16LL))) + ((b >> (int32_t)(8LL)) | (b << (int32_t)(24LL)))) ^ c);
        d = (((y + (b * 2LL)) - c) & 0xffffffffLL);
        *out0 = (a | ((c - ((d >> (int32_t)(8LL)) | (d << (int32_t)(24LL)))) << (int32_t)(32LL)));
        *out1 = (d | (((b - c) ^ a) << (int32_t)(32LL)));
}

static void math_cbde04(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = ((c + b) ^ c);
        c = ((b - (y * 2LL)) - c);
        e = (((((y - b) - d) * 297119187LL) ^ c) & 0xffffffffLL);
        c = (((c + d) + 0xb19a49e3LL) & 0xffffffffLL);
        b = (((b - y) + d) ^ c);
        d = (e - kTable[(int32_t)(((b & 255LL) + 204LL))]);
        c = ((((b + 10152LL) & 0xffffffffLL) ^ c) ^ ((((e >> (int32_t)(11LL)) | (e << (int32_t)(21LL))) - 30101LL) & 0xffffffffLL));
        e = ((d & 0xffffffffLL) ^ c);
        d = ((d - kTable[(int32_t)((((c + b) & 255LL) + 430LL))]) & 0xffffffffLL);
        f = (e ^ d);
        b = (((kTable[(int32_t)(((e & 255LL) + 194LL))] + c) + b) & 0xffffffffLL);
        c = ((((f - 7266LL) & 0xffffffffLL) ^ d) ^ ((((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL))) + 16319LL) & 0xffffffffLL));
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (((((c + 31878LL) ^ (((f >> (int32_t)(8LL)) | (f << (int32_t)(24LL))) + 13926LL)) + b) & 0xffffffffLL) | ((f - ((c >> (int32_t)(12LL)) | (c << (int32_t)(20LL)))) << (int32_t)(32LL)));
}

static void math_cbdf08(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (x ^ a);
        a = (a ^ y);
        c = (y >> (int32_t)(32LL));
        d = (((((y >> (int32_t)(51LL)) & 8191LL) | (c << (int32_t)(13LL))) + 5666LL) ^ (b - 19594LL));
        e = (((b - (a * 2LL)) - d) - y);
        c = (kTable[(int32_t)(((b & 255LL) + 497LL))] ^ c);
        *out0 = ((e & 0xffffffffLL) | ((a - (c * 2LL)) << (int32_t)(32LL)));
        *out1 = (((((d + y) + (c * 2LL)) + 0x8a0b58c8LL) & 0xffffffffLL) | ((((c - b) + a) ^ kTable[(int32_t)(((e & 255LL) + 331LL))]) << (int32_t)(32LL)));
}

static void math_cbdf98(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = (y ^ (x >> (int32_t)(32LL)));
        c = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((((c * (-0x4044e6edLL)) ^ y) & 0xffffffffLL) | (((b + 281575501LL) ^ c) << (int32_t)(32LL)));
}

static void math_cbdfd4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (kTable[(int32_t)(((y & 255LL) + 90LL))] ^ (x >> (int32_t)(32LL)));
        b = (x ^ (y >> (int32_t)(32LL)));
        c = (b ^ y);
        d = ((a + kTable[(int32_t)(((c & 255LL) + 376LL))]) & 0xffffffffLL);
        a = (((a * 0x631c838LL) ^ b) & 0xffffffffLL);
        b = (kTable[(int32_t)(((a & 255LL) + 317LL))] ^ (c & 0xffffffffLL));
        c = (d ^ ((b >> (int32_t)(12LL)) | (b << (int32_t)(20LL))));
        a = ((((((d >> (int32_t)(12LL)) | (d << (int32_t)(20LL))) - 18111LL) & 0xffffffffLL) ^ a) ^ ((b + 13198LL) & 0xffffffffLL));
        b = ((((c - 2286LL) & 0xffffffffLL) ^ b) ^ ((((a >> (int32_t)(31LL)) | (a << (int32_t)(1LL))) - 16371LL) & 0xffffffffLL));
        *out0 = ((x & 0xffffffffLL) | (c << (int32_t)(32LL)));
        *out1 = (b | ((a - ((b - 23472LL) ^ (c + 30114LL))) << (int32_t)(32LL)));
}

static void math_cbe07c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = ((x ^ (((x >> (int32_t)(42LL)) & 4194303LL) | (a << (int32_t)(22LL)))) & 0xffffffffLL);
        a = ((a + y) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        d = (y ^ (((y >> (int32_t)(34LL)) & 0x3fffffffLL) | (c << (int32_t)(30LL))));
        e = ((b - ((((a >> (int32_t)(29LL)) | (a << (int32_t)(3LL))) - 20801LL) ^ (d - 23043LL))) & 0xffffffffLL);
        f = (-((a >> (int32_t)(23LL)) | (a << (int32_t)(9LL))));
        b = (-((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL))));
        *out0 = (e | ((d ^ a) << (int32_t)(32LL)));
        *out1 = (((d - kTable[(int32_t)(((((c + f) + b) & 255LL) + 341LL))]) & 0xffffffffLL) | ((((kTable[(int32_t)(((e & 255LL) + 335LL))] + c) + f) + b) << (int32_t)(32LL)));
}

static void math_cbe0fc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (y >> (int32_t)(32LL));
        b = (x >> (int32_t)(32LL));
        c = ((a + y) ^ b);
        d = ((c + b) + x);
        e = (d & 0xffffffffLL);
        a = ((b + x) + a);
        b = ((y - a) & 0xffffffffLL);
        *out0 = (e | ((((a + 11736LL) ^ c) ^ (((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL))) - 10746LL)) << (int32_t)(32LL)));
        *out1 = (((d + y) & 0xffffffffLL) | ((a ^ ((e >> (int32_t)(1LL)) | (e << (int32_t)(31LL)))) << (int32_t)(32LL)));
}

static void math_cbe14c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = (x - a);
        c = (b & 0xffffffffLL);
        a = (((y + a) + 0x6b99666bLL) & 0xffffffffLL);
        d = (c ^ (((a >> (int32_t)(3LL)) | (a << (int32_t)(29LL))) & 0xffffffffLL));
        e = (y >> (int32_t)(32LL));
        c = (((((c >> (int32_t)(8LL)) | (c << (int32_t)(24LL))) + (((y >> (int32_t)(61LL)) & 7LL) | (e << (int32_t)(3LL)))) ^ y) & 0xffffffffLL);
        b = (b + e);
        e = (c ^ (b & 0xffffffffLL));
        a = ((a - kTable[(int32_t)(((c & 255LL) + 242LL))]) & 0xffffffffLL);
        c = ((d - ((e >> (int32_t)(16LL)) | (e << (int32_t)(16LL)))) - ((a >> (int32_t)(4LL)) | (a << (int32_t)(28LL))));
        f = ((e >> (int32_t)(28LL)) | (e << (int32_t)(4LL)));
        b = ((b - ((a + 2462LL) ^ (((d >> (int32_t)(15LL)) | (d << (int32_t)(17LL))) + 16455LL))) & 0xffffffffLL);
        d = ((b >> (int32_t)(13LL)) | (b << (int32_t)(19LL)));
        e = (b ^ e);
        b = (b ^ c);
        *out0 = (((((c - a) - d) - f) & 0xffffffffLL) | ((((a + d) + f) ^ (e * 560290945LL)) << (int32_t)(32LL)));
        *out1 = ((((b - 0xc41700aLL) & 0xffffffffLL) ^ e) | (((((a - c) + b) + d) + f) << (int32_t)(32LL)));
}

static void math_cbe218(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        a = (y >> (int32_t)(32LL));
        b = ((kTable[(int32_t)(((a & 255LL) + 327LL))] + y) & 0xffffffffLL);
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (y & 0xffffffffLL);
        d = ((((a - 22855LL) & 0xffffffffLL) ^ c) ^ ((((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL))) + 22826LL) & 0xffffffffLL));
        c = (c ^ (x & 0xffffffffLL));
        a = (((d - 17015LL) ^ (((c >> (int32_t)(25LL)) | (c << (int32_t)(7LL))) - 7816LL)) + a);
        e = (a & 0xffffffffLL);
        f = (((((b >> (int32_t)(14LL)) | (b << (int32_t)(18LL))) + ((e >> (int32_t)(31LL)) | (e << (int32_t)(1LL)))) & 0xffffffffLL) ^ d);
        b = (b ^ e);
        e = (f ^ kTable[(int32_t)(((b & 255LL) + 7LL))]);
        c = ((c - ((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL)))) & 0xffffffffLL);
        d = (kTable[(int32_t)(((f & 255LL) + 64LL))] ^ c);
        a = ((a - ((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL)))) - ((f >> (int32_t)(24LL)) | (f << (int32_t)(8LL))));
        c = kTable[(int32_t)(((a & 255LL) + 106LL))];
        f = (((e + d) ^ ((e + c) + b)) & 0xffffffffLL);
        g = (c * (-751333365LL));
        h = (b * (-751333365LL));
        a = (a ^ d);
        i = kTable[(int32_t)(((a & 255LL) + 40LL))];
        j = (i * 751333366LL);
        k = (f ^ ((((g + h) + j) + e) & 0xffffffffLL));
        a = (a ^ ((((e * 2LL) + d) + c) + b));
        b = (((a + c) + b) - i);
        c = (b & 0xffffffffLL);
        a = (a - f);
        *out0 = (k | (((((((((c >> (int32_t)(5LL)) | (c << (int32_t)(27LL))) + 16528LL) ^ (a - 24275LL)) + g) + j) + e) + h) << (int32_t)(32LL)));
        *out1 = (((b - kTable[(int32_t)(((a & 255LL) + 247LL))]) & 0xffffffffLL) | ((a - k) << (int32_t)(32LL)));
}

static void math_cbe350(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (y & 0xffffffffLL);
        a = (-((a >> (int32_t)(7LL)) | (a << (int32_t)(25LL))));
        b = (x >> (int32_t)(32LL));
        c = (-(((x >> (int32_t)(34LL)) & 0x3fffffffLL) | (b << (int32_t)(30LL))));
        d = ((((x + a) + c) ^ ((b - y) + 0xb66844c8LL)) & 0xffffffffLL);
        e = (y >> (int32_t)(32LL));
        f = ((((d - b) - e) + 0x4997bb38LL) & 0xffffffffLL);
        a = ((((e + x) + a) + c) + 0x49b9d7e5LL);
        c = (a ^ (e + y));
        b = (((b + e) + 0xb66844c8LL) & 0xffffffffLL);
        a = ((((d >> (int32_t)(12LL)) | (d << (int32_t)(20LL))) + ((b >> (int32_t)(20LL)) | (b << (int32_t)(12LL)))) ^ a);
        *out0 = (f | ((b + c) << (int32_t)(32LL)));
        *out1 = (((c - a) & 0xffffffffLL) | ((a ^ ((f >> (int32_t)(15LL)) | (f << (int32_t)(17LL)))) << (int32_t)(32LL)));
}

static void math_cbe500(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((b - y) + c);
        c = (y ^ ((c >> (int32_t)(25LL)) | (c << (int32_t)(7LL))));
        e = (kTable[(int32_t)(((d & 255LL) + 136LL))] ^ c);
        f = kTable[(int32_t)(((e & 255LL) + 126LL))];
        g = ((((((y + (d * 647451223LL)) - b) + ((e - f) * 647451225LL)) - c) + 0xaba74672LL) & 0xffffffffLL);
        b = ((((((y - (d * 2LL)) - b) - c) + 0xaba74672LL) ^ ((((c - y) + d) + f) + b)) & 0xffffffffLL);
        c = (b ^ (((d + e) - f) & 0xffffffffLL));
        d = (g ^ (((c >> (int32_t)(5LL)) | (c << (int32_t)(27LL))) & 0xffffffffLL));
        b = (b ^ (((g >> (int32_t)(11LL)) | (g << (int32_t)(21LL))) & 0xffffffffLL));
        e = ((d * (-0x4092c61eLL)) ^ b);
        b = ((b >> (int32_t)(25LL)) | (b << (int32_t)(7LL)));
        f = ((d >> (int32_t)(12LL)) | (d << (int32_t)(20LL)));
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = (((((d - c) + b) + f) & 0xffffffffLL) | ((((c - b) - f) - e) << (int32_t)(32LL)));
}

static void math_cbe5b4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (b + y);
        d = (c & 0xffffffffLL);
        e = (((x >> (int32_t)(32LL)) - (y * 679533843LL)) & 0xffffffffLL);
        b = (((((d >> (int32_t)(12LL)) | (d << (int32_t)(20LL))) + ((e >> (int32_t)(6LL)) | (e << (int32_t)(26LL)))) & 0xffffffffLL) ^ b);
        c = (c - kTable[(int32_t)(((b & 255LL) + 279LL))]);
        d = ((d + e) & 0xffffffffLL);
        e = (kTable[(int32_t)(((c & 255LL) + 460LL))] ^ d);
        b = (b ^ (((d >> (int32_t)(24LL)) | (d << (int32_t)(8LL))) & 0xffffffffLL));
        c = ((((((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL))) + 24336LL) ^ c) ^ (e + 30818LL)) & 0xffffffffLL);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = (c | ((((((e >> (int32_t)(29LL)) | (e << (int32_t)(3LL))) + 27563LL) ^ (c + 12553LL)) ^ b) << (int32_t)(32LL)));
}

static void math_cbe664(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (a ^ b);
        d = (y >> (int32_t)(32LL));
        b = (d ^ b);
        a = (a ^ (x & 0xffffffffLL));
        d = (d ^ ((a >> (int32_t)(19LL)) | (a << (int32_t)(13LL))));
        a = (a ^ c);
        e = ((((((-c) - b) - d) * 0x443791c2LL) & 0xffffffffLL) ^ a);
        f = ((c + (d * 2LL)) + a);
        g = (e ^ (f & 0xffffffffLL));
        h = (a * 0x551fd469LL);
        i = ((h + d) & 0xffffffffLL);
        b = ((((e >> (int32_t)(11LL)) | (e << (int32_t)(21LL))) + ((i >> (int32_t)(5LL)) | (i << (int32_t)(27LL)))) ^ ((b - a) - d));
        f = ((f - b) & 0xffffffffLL);
        j = (e * 989857078LL);
        k = (((b + j) + (i * 989857078LL)) & 0xffffffffLL);
        l = ((g - ((f >> (int32_t)(24LL)) | (f << (int32_t)(8LL)))) - ((k >> (int32_t)(3LL)) | (k << (int32_t)(29LL))));
        a = (((((l + j) - (a * 958604505LL)) + (d * 989857080LL)) + c) & 0xffffffffLL);
        g = ((g >> (int32_t)(3LL)) | (g << (int32_t)(29LL)));
        j = kTable[(int32_t)(((((e + i) + g) & 255LL) + 141LL))];
        f = ((((k * 2LL) + f) + j) & 0xffffffffLL);
        b = ((((((((((a + e) + j) - d) + g) - c) - (h * 745733080LL)) + b) + 429408374LL) & 0xffffffffLL) | ((((((((a >> (int32_t)(19LL)) | (a << (int32_t)(13LL))) + ((f >> (int32_t)(1LL)) | (f << (int32_t)(31LL)))) + e) + l) + i) + g) << (int32_t)(32LL)));
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = b;
}

static void math_cbe740(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        b = ((((b >> (int32_t)(31LL)) | (b << (int32_t)(1LL))) + (x >> (int32_t)(32LL))) + ((c >> (int32_t)(23LL)) | (c << (int32_t)(9LL))));
        d = kTable[(int32_t)(((b & 255LL) + 5LL))];
        *out0 = (a | ((((b - (c * 2LL)) - y) + d) << (int32_t)(32LL)));
        *out1 = (((((y * 2LL) - b) + (c * 2LL)) & 0xffffffffLL) | ((((y - b) - (d * 2LL)) + (c * 3LL)) << (int32_t)(32LL)));
}

static void math_cbe988(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y - b);
        d = kTable[(int32_t)(((c & 255LL) + 470LL))];
        e = (((x >> (int32_t)(32LL)) ^ y) & 0xffffffffLL);
        b = (b ^ e);
        *out0 = (a | ((d + e) << (int32_t)(32LL)));
        *out1 = (((c & 0xffffffffLL) ^ b) | (((b - d) - e) << (int32_t)(32LL)));
}

static void math_cbe9e0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        b = ((((b >> (int32_t)(11LL)) | (b << (int32_t)(21LL))) + (x >> (int32_t)(32LL))) & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((((b >> (int32_t)(31LL)) | (b << (int32_t)(1LL))) + y) + ((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL))));
        e = (d ^ b);
        b = (((-d) - b) + c);
        c = (-kTable[(int32_t)((((b - e) & 255LL) + 310LL))]);
        d = ((b * 0x40073b50LL) ^ d);
        f = ((d + c) ^ kTable[(int32_t)((((b - d) & 255LL) + 461LL))]);
        g = (((e + c) + f) & 0xffffffffLL);
        b = (((f - b) + d) + ((c + e) * 84804955LL));
        *out0 = (a | (g << (int32_t)(32LL)));
        *out1 = (((b + 588658100LL) & 0xffffffffLL) | (((((g >> (int32_t)(17LL)) | (g << (int32_t)(15LL))) + 14475LL) ^ ((b + 588669695LL) ^ (f - b))) << (int32_t)(32LL)));
}

static void math_cbeab4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = ((x >> (int32_t)(32LL)) ^ ((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL))));
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        b = (d ^ b);
        e = ((((b >> (int32_t)(17LL)) | (b << (int32_t)(15LL))) + 3749LL) ^ ((d - c) + 22407LL));
        *out0 = (a | ((c - e) << (int32_t)(32LL)));
        *out1 = ((((b + e) - d) & 0xffffffffLL) | (((d - (c * 2LL)) + e) << (int32_t)(32LL)));
}

static void math_cbeb00(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (b + y);
        d = (x >> (int32_t)(32LL));
        e = (y & 0xffffffffLL);
        e = ((e >> (int32_t)(17LL)) | (e << (int32_t)(15LL)));
        b = (((c + (d * 2LL)) - (e * 2LL)) ^ b);
        f = ((((b * (-0x74b2131LL)) + c) + d) - e);
        c = (((c + d) - e) & 0xffffffffLL);
        c = ((b - 25438LL) ^ (((c >> (int32_t)(30LL)) | (c << (int32_t)(2LL))) - 12731LL));
        b = ((((b - d) + e) + c) & 0xffffffffLL);
        g = (f & 0xffffffffLL);
        c = ((((d - e) - c) ^ ((g >> (int32_t)(15LL)) | (g << (int32_t)(17LL)))) & 0xffffffffLL);
        d = ((f - ((b >> (int32_t)(25LL)) | (b << (int32_t)(7LL)))) - ((c >> (int32_t)(11LL)) | (c << (int32_t)(21LL))));
        b = (((c * 0x711f2c40LL) & 0xffffffffLL) ^ b);
        e = ((d & 0xffffffffLL) ^ b);
        f = ((e >> (int32_t)(8LL)) | (e << (int32_t)(24LL)));
        c = ((d + c) & 0xffffffffLL);
        b = ((b - ((c >> (int32_t)(23LL)) | (c << (int32_t)(9LL)))) - ((e >> (int32_t)(23LL)) | (e << (int32_t)(9LL))));
        d = (((b + 0x627549b6LL) & 0xffffffffLL) ^ e);
        *out0 = (a | ((c + f) << (int32_t)(32LL)));
        *out1 = (d | ((((c + d) + f) ^ b) << (int32_t)(32LL)));
}

static void math_cbebbc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (y + (x >> (int32_t)(32LL)));
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = (((b - 0x6ee09feLL) & 0xffffffffLL) ^ c);
        c = ((((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL))) + y) & 0xffffffffLL);
        b = ((((b - ((d >> (int32_t)(8LL)) | (d << (int32_t)(24LL)))) - ((c >> (int32_t)(7LL)) | (c << (int32_t)(25LL)))) + 0xf911f602LL) & 0xffffffffLL);
        e = ((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL)));
        f = (((((d * 2LL) + c) + e) - 959493488LL) & 0xffffffffLL);
        c = (((d + c) - 959493488LL) & 0xffffffffLL);
        b = ((((f >> (int32_t)(10LL)) | (f << (int32_t)(22LL))) + ((c >> (int32_t)(12LL)) | (c << (int32_t)(20LL)))) ^ b);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((((c * 2LL) + d) + e) & 0xffffffffLL) | ((f + b) << (int32_t)(32LL)));
}

static void math_cbec38(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (y >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 306LL))] ^ y);
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (((a + y) & 0xffffffffLL) ^ c);
        e = (((b + 317499725LL) & 0xffffffffLL) ^ d);
        c = (((x >> (int32_t)(61LL)) & 7LL) | (c << (int32_t)(3LL)));
        f = (e ^ (((c + x) - d) & 0xffffffffLL));
        a = ((((c + x) * 0x551cb6e9LL) + a) & 0xffffffffLL);
        g = ((a >> (int32_t)(26LL)) | (a << (int32_t)(6LL)));
        a = ((((a - x) - e) - c) + d);
        *out0 = (f | (((e - b) - g) << (int32_t)(32LL)));
        *out1 = ((((a + f) ^ (b + g)) & 0xffffffffLL) | (((f + 0xa13a0748LL) ^ a) << (int32_t)(32LL)));
}

static void math_cbecc8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (y >> (int32_t)(32LL));
        b = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        c = (((a + y) & 0xffffffffLL) ^ b);
        d = (a ^ y);
        b = (b ^ (x & 0xffffffffLL));
        e = (-((((b >> (int32_t)(26LL)) | (b << (int32_t)(6LL))) + 10030LL) ^ (c + 29527LL)));
        f = (((c + d) + a) + e);
        c = ((c >> (int32_t)(20LL)) | (c << (int32_t)(12LL)));
        a = ((a + e) & 0xffffffffLL);
        e = (a ^ (c + b));
        a = (d - ((a >> (int32_t)(29LL)) | (a << (int32_t)(3LL))));
        d = (a & 0xffffffffLL);
        g = (((e + 27414LL) ^ f) ^ (((d >> (int32_t)(30LL)) | (d << (int32_t)(2LL))) - 31366LL));
        h = (((f + c) + b) - g);
        *out0 = ((h & 0xffffffffLL) | ((((g - d) + e) - 0x4d3c3801LL) << (int32_t)(32LL)));
        *out1 = ((((((h + g) - e) * 879032851LL) ^ (a - e)) & 0xffffffffLL) | (((h + 0x4c84056aLL) ^ (((e - f) - b) - c)) << (int32_t)(32LL)));
}

static void math_cbed80(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (((((((x >> (int32_t)(49LL)) & 32767LL) | (a << (int32_t)(15LL))) + 10976LL) ^ (y - 448LL)) + x) & 0xffffffffLL);
        c = (y & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        *out0 = (b | ((((((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL))) + 31072LL) ^ (d + 24374LL)) + a) << (int32_t)(32LL)));
        *out1 = ((((b + d) & 0xffffffffLL) ^ c) | ((d - kTable[(int32_t)(((b & 255LL) + 214LL))]) << (int32_t)(32LL)));
}

static void math_cbedf0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (y >> (int32_t)(32LL));
        c = (((b + y) & 0xffffffffLL) ^ a);
        d = ((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL)));
        e = (-(((y >> (int32_t)(49LL)) & 32767LL) | (b << (int32_t)(15LL))));
        b = ((((y + e) - kTable[(int32_t)((((((a - x) + b) - 9LL) & 255LL) + 231LL))]) & 0xffffffffLL) | ((((((x - a) * 0x3c01eb09LL) - (d * 0x3c01eb0aLL)) + b) + 0x5e6319f7LL) << (int32_t)(32LL)));
        *out0 = ((((x - a) - d) & 0xffffffffLL) | (((c + y) + e) << (int32_t)(32LL)));
        *out1 = b;
}

static void math_cbee50(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (((y >> (int32_t)(52LL)) & 4095LL) | (b << (int32_t)(12LL)));
        d = ((x - (((x >> (int32_t)(41LL)) & 8388607LL) | (a << (int32_t)(23LL)))) & 0xffffffffLL);
        e = ((d >> (int32_t)(24LL)) | (d << (int32_t)(8LL)));
        a = (((y * 850925706LL) + a) & 0xffffffffLL);
        b = (((b - ((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL)))) - e) & 0xffffffffLL);
        d = (d ^ (((a >> (int32_t)(28LL)) | (a << (int32_t)(4LL))) & 0xffffffffLL));
        f = (((((b >> (int32_t)(28LL)) | (b << (int32_t)(4LL))) + ((d >> (int32_t)(17LL)) | (d << (int32_t)(15LL)))) ^ ((y - c) - e)) & 0xffffffffLL);
        g = (-((f >> (int32_t)(10LL)) | (f << (int32_t)(22LL))));
        h = (kTable[(int32_t)(((((((((-y) - b) + c) + g) + e) + a) & 255LL) + 426LL))] ^ ((((((d - y) - b) + c) + a) + e) + 0x46c9dc64LL));
        i = (((((((((-f) - y) - (b * 2LL)) - (d * 502034873LL)) + c) + g) + a) + e) & 0xffffffffLL);
        i = ((i >> (int32_t)(11LL)) | (i << (int32_t)(21LL)));
        *out0 = (((h - i) & 0xffffffffLL) | ((((((((((-h) - (y * 2LL)) - (d * 502034872LL)) - (b * 3LL)) + (c * 2LL)) + (e * 2LL)) + g) + (a * 2LL)) + 939929255LL) << (int32_t)(32LL)));
        *out1 = ((((((((h - f) - d) + g) * 0x48f84e6bLL) - 0x769461cdLL) ^ (((((((((-h) - y) + f) + d) - b) + c) + a) + e) + 939929255LL)) & 0xffffffffLL) | ((((((h - f) - d) + ((h - i) * 0x617ece52LL)) + g) - 939929255LL) << (int32_t)(32LL)));
}

static void math_cbef30(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (((b >> (int32_t)(10LL)) | (b << (int32_t)(22LL))) + (x >> (int32_t)(32LL)));
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        b = (((c + d) & 0xffffffffLL) ^ b);
        e = (c & 0xffffffffLL);
        d = (((((b >> (int32_t)(25LL)) | (b << (int32_t)(7LL))) + ((e >> (int32_t)(23LL)) | (e << (int32_t)(9LL)))) & 0xffffffffLL) ^ d);
        c = ((((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL))) + ((d >> (int32_t)(22LL)) | (d << (int32_t)(10LL)))) + c);
        e = (c ^ (((-d) - b) * 0x74401debLL));
        c = (((c + d) + b) ^ d);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = (((((c * 352211913LL) + d) + b) & 0xffffffffLL) | ((c + e) << (int32_t)(32LL)));
}

static void math_cbeff0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) + y) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (((c * 0x5d8357a4LL) ^ y) & 0xffffffffLL);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (d | (((((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL))) + c) + ((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL)))) << (int32_t)(32LL)));
}

static void math_cbf02c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (-(y ^ ((b >> (int32_t)(28LL)) | (b << (int32_t)(4LL)))));
        d = (b + c);
        e = (kTable[(int32_t)(((y & 255LL) + 433LL))] ^ (x >> (int32_t)(32LL)));
        c = ((e + c) & 0xffffffffLL);
        c = (-((c >> (int32_t)(16LL)) | (c << (int32_t)(16LL))));
        f = (((((d * 2LL) - e) + c) + 0xa2dcab41LL) & 0xffffffffLL);
        g = ((f >> (int32_t)(10LL)) | (f << (int32_t)(22LL)));
        c = ((d - e) + c);
        h = (c & 0xffffffffLL);
        b = ((((b - e) + 0xa2dcab41LL) ^ ((h >> (int32_t)(11LL)) | (h << (int32_t)(21LL)))) & 0xffffffffLL);
        e = ((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL)));
        b = (b ^ f);
        d = ((((d - g) - e) + 0xa2dcab41LL) ^ kTable[(int32_t)(((b & 255LL) + 307LL))]);
        c = ((c + g) + e);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((b - kTable[(int32_t)(((c & 255LL) + 390LL))]) & 0xffffffffLL) | ((c ^ d) << (int32_t)(32LL)));
}

static void math_cbf1e8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (y ^ (x >> (int32_t)(32LL)));
        c = (b & 0xffffffffLL);
        d = ((y >> (int32_t)(32LL)) ^ a);
        b = (((d + b) ^ y) & 0xffffffffLL);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (b | (((((c >> (int32_t)(17LL)) | (c << (int32_t)(15LL))) + d) + ((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL)))) << (int32_t)(32LL)));
}

static void math_cbf21c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) + y) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (y - c);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((d + 0x954a5575LL) & 0xffffffffLL) | ((c - ((((b >> (int32_t)(10LL)) | (b << (int32_t)(22LL))) + 14118LL) ^ (d + 0x954aa816LL))) << (int32_t)(32LL)));
}

static void math_cbf26c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        a = (x & 0xffffffffLL);
        b = ((y - 361479757LL) ^ (x >> (int32_t)(32LL)));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = ((b + c) ^ y);
        e = kTable[(int32_t)(((b & 255LL) + 40LL))];
        f = (-kTable[(int32_t)((((c - e) & 255LL) + 267LL))]);
        g = (d + f);
        h = (g & 0xffffffffLL);
        i = ((b - d) & 0xffffffffLL);
        i = ((i >> (int32_t)(10LL)) | (i << (int32_t)(22LL)));
        j = ((h >> (int32_t)(25LL)) | (h << (int32_t)(7LL)));
        b = (((h >> (int32_t)(27LL)) | (h << (int32_t)(5LL))) + b);
        d = (b - d);
        k = (((((d + (c * 2LL)) - (e * 2LL)) - (i * 2LL)) - (j * 2LL)) & 0xffffffffLL);
        c = (((((g - c) + e) + i) + j) & 0xffffffffLL);
        e = ((((k >> (int32_t)(23LL)) | (k << (int32_t)(9LL))) + ((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL)))) ^ ((b - c) + f));
        d = (((e - (c * 3LL)) + (d * 2LL)) + (h * 4LL));
        b = ((((b - c) + h) + f) & 0xffffffffLL);
        b = (-((d - 14110LL) ^ (((b >> (int32_t)(31LL)) | (b << (int32_t)(1LL))) - 17639LL)));
        c = (((b - k) ^ d) & 0xffffffffLL);
        d = (((-k) - e) & 0xffffffffLL);
        b = ((((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL))) + ((d >> (int32_t)(28LL)) | (d << (int32_t)(4LL)))) ^ (e + b));
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((d + (c * 0x6ba61d4eLL)) & 0xffffffffLL) | ((b + c) << (int32_t)(32LL)));
}

static void math_cbf350(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) - y);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((((b + 8086LL) ^ y) ^ (((c >> (int32_t)(5LL)) | (c << (int32_t)(27LL))) + 5907LL)) & 0xffffffffLL);
        e = ((d + 485851411LL) ^ b);
        b = (kTable[(int32_t)(((b & 255LL) + 23LL))] + c);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = ((kTable[(int32_t)(((b & 255LL) + 20LL))] ^ d) | ((b ^ e) << (int32_t)(32LL)));
}

static void math_cbf3d4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        a = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (kTable[(int32_t)(((a & 255LL) + 327LL))] ^ y);
        c = (x >> (int32_t)(32LL));
        a = ((((x - y) - c) & 0xffffffffLL) ^ a);
        d = (y * 0x669790deLL);
        e = (c * (-2LL));
        f = ((x + d) + e);
        g = ((((a >> (int32_t)(5LL)) | (a << (int32_t)(27LL))) + 4044LL) ^ (f - 12011LL));
        h = (((x - g) + b) - a);
        i = (-kTable[(int32_t)(((b & 255LL) + 26LL))]);
        j = (((y * (-0x669790dfLL)) + c) + i);
        k = ((j ^ f) & 0xffffffffLL);
        f = (k ^ ((a - f) & 0xffffffffLL));
        a = (((((((((-x) - y) + (h * 2LL)) - k) + a) + i) - c) & 0xffffffffLL) ^ k);
        c = (((((h + d) + e) - k) - ((f >> (int32_t)(26LL)) | (f << (int32_t)(6LL)))) - ((a >> (int32_t)(15LL)) | (a << (int32_t)(17LL))));
        b = (((j + b) - g) ^ kTable[(int32_t)((((((h + d) + e) - k) & 255LL) + 247LL))]);
        d = (((c + b) & 0xffffffffLL) ^ a);
        e = (c & 0xffffffffLL);
        a = (((a * 0x755a5cdfLL) + f) & 0xffffffffLL);
        *out0 = (d | (((b - ((e >> (int32_t)(30LL)) | (e << (int32_t)(2LL)))) - ((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL)))) << (int32_t)(32LL)));
        *out1 = (((c + kTable[(int32_t)(((a & 255LL) + 370LL))]) & 0xffffffffLL) | ((d ^ a) << (int32_t)(32LL)));
}

static void math_cbf4c0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) ^ y) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = ((((((-b) - y) - c) * 0x6f8e05c0LL) & 0xffffffffLL) ^ b);
        e = (b + y);
        b = (((e + c) - 22776LL) ^ (((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL))) - 25032LL));
        c = (((b + c) - ((d >> (int32_t)(11LL)) | (d << (int32_t)(21LL)))) & 0xffffffffLL);
        f = ((c >> (int32_t)(19LL)) | (c << (int32_t)(13LL)));
        c = ((((c + (b * 3LL)) + (d * 5LL)) - (e * 3LL)) + f);
        *out0 = (a | (((((b * 2LL) + (d * 3LL)) - (e * 2LL)) + f) << (int32_t)(32LL)));
        *out1 = (((c ^ (((e - b) - d) - f)) & 0xffffffffLL) | ((c + 0x6b590600LL) << (int32_t)(32LL)));
}

static void math_cbf59c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = ((x - (((x >> (int32_t)(55LL)) & 511LL) | (a << (int32_t)(9LL)))) & 0xffffffffLL);
        a = ((a ^ y) & 0xffffffffLL);
        c = (((a >> (int32_t)(28LL)) | (a << (int32_t)(4LL))) & 0xffffffffLL);
        d = (b ^ c);
        e = (y >> (int32_t)(32LL));
        f = (kTable[(int32_t)(((e & 255LL) + 476LL))] + y);
        *out0 = (d | ((f ^ a) << (int32_t)(32LL)));
        *out1 = ((((f - (b ^ e)) - d) & 0xffffffffLL) | ((e ^ c) << (int32_t)(32LL)));
}

static void math_cbf73c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = ((x >> (int32_t)(32LL)) + y);
        b = (a ^ x);
        c = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (kTable[(int32_t)(((b & 255LL) + 412LL))] ^ c);
        *out0 = ((((b + a) - 0xadd7fccLL) & 0xffffffffLL) | (((((y + d) + b) + a) + c) << (int32_t)(32LL)));
        *out1 = (((((c + y) + b) - ((d >> (int32_t)(17LL)) | (d << (int32_t)(15LL)))) & 0xffffffffLL) | (((((((y + d) + (b * 2LL)) + (a * 2LL)) + c) - 0xadd7fccLL) ^ d) << (int32_t)(32LL)));
}

static void math_cbf7a8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = ((y ^ ((b >> (int32_t)(5LL)) | (b << (int32_t)(27LL)))) & 0xffffffffLL);
        d = (((x >> (int32_t)(32LL)) - kTable[(int32_t)(((y & 255LL) + 480LL))]) & 0xffffffffLL);
        b = ((b - ((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL)))) - ((d >> (int32_t)(8LL)) | (d << (int32_t)(24LL))));
        d = (((b + (c * 2LL)) ^ (((-b) - (c * 2LL)) + d)) & 0xffffffffLL);
        b = (b + c);
        e = (d - kTable[(int32_t)(((b & 255LL) + 376LL))]);
        c = ((-c) ^ ((d >> (int32_t)(17LL)) | (d << (int32_t)(15LL))));
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = ((((c + 413084238LL) ^ b) & 0xffffffffLL) | ((c ^ e) << (int32_t)(32LL)));
}

static void math_cbf828(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = kTable[(int32_t)((((c + y) & 255LL) + 447LL))];
        e = ((((b - (y * 757237768LL)) + ((b - c) * 378618884LL)) - d) + ((b - d) ^ (y - b)));
        f = ((((y * 0x5a451012LL) - (b * 757237771LL)) + (c * 757237769LL)) + (d * 2LL));
        g = (f & 0xffffffffLL);
        h = (e & 0xffffffffLL);
        b = ((((b - (y * 757237770LL)) + ((b - c) * 378618885LL)) - d) ^ ((h >> (int32_t)(24LL)) | (h << (int32_t)(8LL))));
        c = (e - ((((g >> (int32_t)(11LL)) | (g << (int32_t)(21LL))) + 6098LL) ^ (b + 11551LL)));
        d = (f - b);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | ((((d - 12171LL) ^ b) ^ (c - 18095LL)) << (int32_t)(32LL)));
}

static void math_cbfa20(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = ((b >> (int32_t)(30LL)) | (b << (int32_t)(2LL)));
        d = (a ^ (x & 0xffffffffLL));
        e = ((((a - c) + 0x52973518LL) & 0xffffffffLL) ^ d);
        d = (d + (y >> (int32_t)(32LL)));
        b = (d ^ b);
        *out0 = (e | ((((d + (a * 2LL)) - (c * 2LL)) + b) << (int32_t)(32LL)));
        *out1 = (((((b - d) + c) - a) & 0xffffffffLL) | ((((c - a) - e) - b) << (int32_t)(32LL)));
}

static void math_cbfa70(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 7LL))] ^ x);
        c = (y >> (int32_t)(32LL));
        d = (b + c);
        e = kTable[(int32_t)(((d & 255LL) + 338LL))];
        c = (-(((y >> (int32_t)(45LL)) & 524287LL) | (c << (int32_t)(19LL))));
        f = (((y + c) ^ (a + y)) & 0xffffffffLL);
        g = ((((e + y) + c) & 0xffffffffLL) ^ f);
        d = (d ^ kTable[(int32_t)((((((a * 17LL) + (y * 17LL)) + b) & 255LL) + 366LL))]);
        a = (a * 0x496df211LL);
        f = kTable[(int32_t)(((f & 255LL) + 448LL))];
        c = (((((((d + e) + (y * 0x496df212LL)) + c) + a) + b) - f) & 0xffffffffLL);
        e = (g ^ (((c >> (int32_t)(26LL)) | (c << (int32_t)(6LL))) & 0xffffffffLL));
        g = (((((a + (y * 0x496df211LL)) + b) - f) ^ (g * (-501667575LL))) & 0xffffffffLL);
        h = (e ^ g);
        a = (((((d - a) - (y * 0x496df211LL)) - b) + f) & 0xffffffffLL);
        b = (((((g >> (int32_t)(14LL)) | (g << (int32_t)(18LL))) - 25581LL) & 0xffffffffLL) ^ (((e - 31563LL) & 0xffffffffLL) ^ a));
        a = ((((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL))) + ((g >> (int32_t)(28LL)) | (g << (int32_t)(4LL)))) ^ c);
        c = (h + kTable[(int32_t)(((((b + a) + e) & 255LL) + 484LL))]);
        d = (b ^ h);
        *out0 = ((c & 0xffffffffLL) | (((a * 2LL) + e) << (int32_t)(32LL)));
        *out1 = ((((a - b) + ((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL)))) & 0xffffffffLL) | ((d ^ kTable[(int32_t)(((c & 255LL) + 316LL))]) << (int32_t)(32LL)));
}

static void math_cbfb80(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = ((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL)));
        d = (y >> (int32_t)(32LL));
        b = (d ^ b);
        e = ((a - c) ^ b);
        a = ((((a * 2LL) + x) - c) ^ d);
        d = kTable[(int32_t)(((((e - a) - b) & 255LL) + 42LL))];
        f = kTable[(int32_t)(((((x + c) - b) & 255LL) + 19LL))];
        g = (((((((f + a) + e) + x) + c) - b) + 0x87d799b5LL) ^ (a + b));
        h = (g * 0x4f831f8fLL);
        i = ((((((d + (e * 2LL)) + x) + c) - (b * 2LL)) + h) - a);
        f = (((((f + (a * 2LL)) - (e * 2LL)) + (b * 2LL)) - x) - c);
        g = (g ^ kTable[(int32_t)((((f + 75LL) & 255LL) + 415LL))]);
        a = ((((h + e) - a) - b) ^ kTable[(int32_t)(((g & 255LL) + 238LL))]);
        h = (((kTable[(int32_t)(((a & 255LL) + 100LL))] + i) - 746763283LL) & 0xffffffffLL);
        b = (((((((d + e) + x) + c) - b) + 0x4f0d4d22LL) ^ (f + 0x7828664bLL)) & 0xffffffffLL);
        c = (((i - 746763283LL) & 0xffffffffLL) ^ b);
        *out0 = (h | (((((c + b) + g) + 0xa0896692LL) ^ a) << (int32_t)(32LL)));
        *out1 = ((c ^ (((b + g) + 0xa0896692LL) & 0xffffffffLL)) | ((c ^ h) << (int32_t)(32LL)));
}

static void math_cbfc90(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((a & 255LL) + 68LL))] ^ x);
        c = (y & 0xffffffffLL);
        c = ((c >> (int32_t)(25LL)) | (c << (int32_t)(7LL)));
        d = (y >> (int32_t)(32LL));
        e = (b ^ d);
        *out0 = ((((b + a) - c) & 0xffffffffLL) | (((((a - c) - e) - y) + d) << (int32_t)(32LL)));
        *out1 = (((((((e + y) - d) + b) + a) - c) & 0xffffffffLL) | (((((((e * 2LL) - b) - (a * 2LL)) + (c * 2LL)) + y) - d) << (int32_t)(32LL)));
}

static void math_cbfce8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = (x ^ a);
        c = (y >> (int32_t)(32LL));
        *out0 = ((b & 0xffffffffLL) | (((y * 0x5e2e179eLL) ^ a) << (int32_t)(32LL)));
        *out1 = (((y - c) & 0xffffffffLL) | ((c - b) << (int32_t)(32LL)));
}

static void math_cbfd18(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((b + y) & 0xffffffffLL);
        d = ((c >> (int32_t)(22LL)) | (c << (int32_t)(10LL)));
        e = ((y >> (int32_t)(32LL)) ^ a);
        f = (y * 2LL);
        c = (kTable[(int32_t)(((((e + f) + b) & 255LL) + 158LL))] ^ c);
        g = ((c >> (int32_t)(12LL)) | (c << (int32_t)(20LL)));
        h = ((((e + ((d + e) * 0x86c45ddLL)) + f) + b) - g);
        b = ((((((d * 469398682LL) - (e * 553731299LL)) + (f * 0x43044683LL)) - (b * 0x3cfbb97dLL)) + c) & 0xffffffffLL);
        c = (((h + 0x65395eccLL) & 0xffffffffLL) ^ b);
        b = ((((g + d) + e) ^ ((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL)))) & 0xffffffffLL);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((((((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL))) - 15853LL) ^ ((c + 30538LL) ^ h)) & 0xffffffffLL) | ((b ^ ((c >> (int32_t)(1LL)) | (c << (int32_t)(31LL)))) << (int32_t)(32LL)));
}

static void math_cbfdc4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = ((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL)));
        d = (x >> (int32_t)(32LL));
        e = ((y >> (int32_t)(32LL)) ^ a);
        f = ((((-c) - d) * 0x772b450fLL) ^ e);
        b = (((e - 497023739LL) & 0xffffffffLL) ^ b);
        e = ((kTable[(int32_t)(((f & 255LL) + 47LL))] + b) & 0xffffffffLL);
        b = ((c + d) ^ ((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL))));
        c = (f - b);
        b = (((((e >> (int32_t)(20LL)) | (e << (int32_t)(12LL))) + 19204LL) ^ (c + 14122LL)) + b);
        d = (e ^ c);
        e = kTable[(int32_t)(((d & 255LL) + 460LL))];
        f = (b & 0xffffffffLL);
        c = (c ^ ((f >> (int32_t)(20LL)) | (f << (int32_t)(12LL))));
        *out0 = (a | ((b + e) << (int32_t)(32LL)));
        *out1 = ((((d - c) + 976531470LL) & 0xffffffffLL) | ((((((c * 2LL) - f) - e) - d) - 976531470LL) << (int32_t)(32LL)));
}

static void math_cbfe80(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x ^ (y >> (int32_t)(32LL)));
        b = kTable[(int32_t)(((a & 255LL) + 454LL))];
        c = ((y - b) & 0xffffffffLL);
        d = (y & 0xffffffffLL);
        d = ((d >> (int32_t)(9LL)) | (d << (int32_t)(23LL)));
        e = (x >> (int32_t)(32LL));
        f = (a & 0xffffffffLL);
        f = ((f >> (int32_t)(29LL)) | (f << (int32_t)(3LL)));
        a = ((a - kTable[(int32_t)(((((d + e) + f) & 255LL) + 260LL))]) & 0xffffffffLL);
        d = (((((((c >> (int32_t)(20LL)) | (c << (int32_t)(12LL))) + d) + e) + f) + ((a >> (int32_t)(27LL)) | (a << (int32_t)(5LL)))) & 0xffffffffLL);
        e = ((d >> (int32_t)(30LL)) | (d << (int32_t)(2LL)));
        f = ((a + e) & 0xffffffffLL);
        f = ((((f >> (int32_t)(23LL)) | (f << (int32_t)(9LL))) + a) + c);
        a = (((((y + d) + a) - b) + kTable[(int32_t)(((f & 255LL) + 363LL))]) & 0xffffffffLL);
        b = (((-d) - c) + e);
        c = (b & 0xffffffffLL);
        *out0 = ((x & 0xffffffffLL) | (a << (int32_t)(32LL)));
        *out1 = (((f ^ ((c >> (int32_t)(14LL)) | (c << (int32_t)(18LL)))) & 0xffffffffLL) | ((b + ((a >> (int32_t)(9LL)) | (a << (int32_t)(23LL)))) << (int32_t)(32LL)));
}

static void math_cbfff4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        a = (y >> (int32_t)(32LL));
        b = (y - kTable[(int32_t)(((a & 255LL) + 289LL))]);
        c = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (c ^ (x & 0xffffffffLL));
        e = (y & 0xffffffffLL);
        c = ((((a + 17777LL) & 0xffffffffLL) ^ c) ^ ((((e >> (int32_t)(26LL)) | (e << (int32_t)(6LL))) - 18895LL) & 0xffffffffLL));
        a = (((a - ((d >> (int32_t)(22LL)) | (d << (int32_t)(10LL)))) - ((c >> (int32_t)(12LL)) | (c << (int32_t)(20LL)))) & 0xffffffffLL);
        d = (((b + c) & 0xffffffffLL) ^ d);
        e = ((b - ((a >> (int32_t)(9LL)) | (a << (int32_t)(23LL)))) - ((d >> (int32_t)(6LL)) | (d << (int32_t)(26LL))));
        a = (((d >> (int32_t)(27LL)) | (d << (int32_t)(5LL))) + a);
        f = ((e + kTable[(int32_t)(((a & 255LL) + 444LL))]) & 0xffffffffLL);
        g = ((f >> (int32_t)(17LL)) | (f << (int32_t)(15LL)));
        e = (-kTable[(int32_t)(((e & 255LL) + 56LL))]);
        b = ((c + (b * 0x7e7f6eedLL)) & 0xffffffffLL);
        c = ((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL)));
        a = ((((a - c) - d) - 658322603LL) & 0xffffffffLL);
        h = ((a >> (int32_t)(18LL)) | (a << (int32_t)(14LL)));
        c = ((c + d) ^ kTable[(int32_t)((((b + e) & 255LL) + 31LL))]);
        d = (a ^ kTable[(int32_t)(((c & 255LL) + 87LL))]);
        i = (((a + f) + d) & 0xffffffffLL);
        j = ((((b + e) + h) + g) ^ i);
        a = (((((((a + b) + f) + e) + h) + g) ^ c) + j);
        b = ((i >> (int32_t)(30LL)) | (i << (int32_t)(2LL)));
        c = (a ^ d);
        *out0 = (((i + a) & 0xffffffffLL) | ((j - b) << (int32_t)(32LL)));
        *out1 = ((((-a) - c) & 0xffffffffLL) | ((((((-i) - a) - j) + c) + b) << (int32_t)(32LL)));
}

static void math_cc0120(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x >> (int32_t)(32LL));
        b = ((y * 903520235LL) ^ a);
        c = (y >> (int32_t)(32LL));
        a = (x - a);
        d = (a & 0xffffffffLL);
        e = (((y - (((y >> (int32_t)(48LL)) & 65535LL) | (c << (int32_t)(16LL)))) - ((d >> (int32_t)(30LL)) | (d << (int32_t)(2LL)))) & 0xffffffffLL);
        c = (d ^ c);
        d = (e ^ c);
        e = (((b - ((e >> (int32_t)(18LL)) | (e << (int32_t)(14LL)))) + d) & 0xffffffffLL);
        a = (a - b);
        b = (e ^ ((a - 846859022LL) & 0xffffffffLL));
        a = (a + c);
        *out0 = (b | (e << (int32_t)(32LL)));
        *out1 = (((kTable[(int32_t)((((a - 14LL) & 255LL) + 15LL))] + d) & 0xffffffffLL) | (((a - b) - 846859022LL) << (int32_t)(32LL)));
}

static void math_cc02c0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (y >> (int32_t)(32LL));
        b = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        c = (kTable[(int32_t)(((y & 255LL) + 493LL))] ^ b);
        d = (-((((c >> (int32_t)(18LL)) | (c << (int32_t)(14LL))) + 24154LL) ^ ((y + a) - 26738LL)));
        b = (((((x >> (int32_t)(54LL)) & 1023LL) | (b << (int32_t)(10LL))) - 783LL) ^ (y - 18928LL));
        c = ((c + a) + y);
        e = ((((b + x) + d) ^ c) & 0xffffffffLL);
        b = ((kTable[(int32_t)(((((a - b) - x) & 255LL) + 380LL))] + a) + y);
        f = ((((a + d) + e) ^ b) & 0xffffffffLL);
        b = (-kTable[(int32_t)(((b & 255LL) + 444LL))]);
        g = ((((c + f) + b) & 0xffffffffLL) ^ e);
        a = (((((e >> (int32_t)(29LL)) | (e << (int32_t)(3LL))) + a) + d) & 0xffffffffLL);
        *out0 = (g | (((c + b) - f) << (int32_t)(32LL)));
        *out1 = ((f ^ (((a >> (int32_t)(24LL)) | (a << (int32_t)(8LL))) & 0xffffffffLL)) | ((g ^ a) << (int32_t)(32LL)));
}

static void math_cc037c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = (((b + (y * 2LL)) + c) & 0xffffffffLL);
        e = (((((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL))) + c) + y) & 0xffffffffLL);
        c = ((c + y) & 0xffffffffLL);
        b = (((((c >> (int32_t)(20LL)) | (c << (int32_t)(12LL))) + 12904LL) ^ (d - 1648LL)) ^ b);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = (((kTable[(int32_t)(((b & 255LL) + 26LL))] + d) & 0xffffffffLL) | ((b ^ ((e >> (int32_t)(7LL)) | (e << (int32_t)(25LL)))) << (int32_t)(32LL)));
}

static void math_cc03ec(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((y ^ x) >> (int32_t)(32LL));
        c = (((-(x >> (int32_t)(32LL))) - b) & 0xffffffffLL);
        d = (b + ((c >> (int32_t)(4LL)) | (c << (int32_t)(28LL))));
        e = kTable[(int32_t)(((d & 255LL) + 466LL))];
        b = (((b ^ y) - d) + e);
        d = (b ^ d);
        c = (((d * 0x4855d9e3LL) ^ (c + e)) & 0xffffffffLL);
        d = ((b + d) & 0xffffffffLL);
        e = (c ^ (((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL))) & 0xffffffffLL));
        *out0 = (a | (((b - c) - e) << (int32_t)(32LL)));
        *out1 = (e | ((d ^ a) << (int32_t)(32LL)));
}

static void math_cc04ac(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (kTable[(int32_t)(((a & 255LL) + 5LL))] + x);
        c = (y >> (int32_t)(32LL));
        d = (((b + c) ^ y) & 0xffffffffLL);
        a = (((c + y) & 0xffffffffLL) ^ a);
        e = (d ^ a);
        c = (c - b);
        f = (c & 0xffffffffLL);
        d = (d - ((f >> (int32_t)(7LL)) | (f << (int32_t)(25LL))));
        f = (e ^ d);
        a = ((b & 0xffffffffLL) ^ kTable[(int32_t)(((a & 255LL) + 291LL))]);
        b = (e ^ a);
        a = (c - a);
        c = (d ^ (a + 0xa92e3cfeLL));
        d = (f - c);
        e = ((((f + b) + c) ^ d) & 0xffffffffLL);
        a = ((a ^ ((b >> (int32_t)(4LL)) | (b << (int32_t)(28LL)))) & 0xffffffffLL);
        g = (c ^ ((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL))));
        *out0 = (e | (((d - g) + 683798371LL) << (int32_t)(32LL)));
        *out1 = ((((((g + a) - f) - b) - c) & 0xffffffffLL) | ((((((a - b) - (c * 2LL)) + e) - g) + 683798371LL) << (int32_t)(32LL)));
}

static void math_cc0560(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y & 0xffffffffLL);
        c = (((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL))) + (x >> (int32_t)(32LL)));
        d = (y - ((((b >> (int32_t)(4LL)) | (b << (int32_t)(28LL))) - 19578LL) ^ (c - 4258LL)));
        c = (c & 0xffffffffLL);
        b = (b ^ ((c >> (int32_t)(10LL)) | (c << (int32_t)(22LL))));
        c = ((d + b) ^ c);
        e = ((c * (-0x6ed3d75eLL)) ^ b);
        c = (((d - b) + e) ^ c);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((((d - b) - e) & 0xffffffffLL) | ((e - kTable[(int32_t)(((c & 255LL) + 241LL))]) << (int32_t)(32LL)));
}

static void math_cc0708(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        c = ((b + 0x6b7da39dLL) ^ (y >> (int32_t)(32LL)));
        d = (c + y);
        e = (d & 0xffffffffLL);
        b = (b ^ (((e >> (int32_t)(4LL)) | (e << (int32_t)(28LL))) & 0xffffffffLL));
        c = (((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL))) + c);
        e = (c & 0xffffffffLL);
        d = (((d - ((b >> (int32_t)(13LL)) | (b << (int32_t)(19LL)))) - ((e >> (int32_t)(9LL)) | (e << (int32_t)(23LL)))) & 0xffffffffLL);
        e = ((d >> (int32_t)(6LL)) | (d << (int32_t)(26LL)));
        c = (((c - b) + e) & 0xffffffffLL);
        b = ((b - e) & 0xffffffffLL);
        e = ((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL)));
        f = ((c >> (int32_t)(2LL)) | (c << (int32_t)(30LL)));
        b = (((((d + b) + f) + e) - 795441803LL) & 0xffffffffLL);
        c = (c ^ ((b >> (int32_t)(22LL)) | (b << (int32_t)(10LL))));
        d = ((((d + (c * 871204998LL)) + f) + e) & 0xffffffffLL);
        e = (d ^ b);
        c = (e + c);
        f = (c & 0xffffffffLL);
        e = (((f >> (int32_t)(19LL)) | (f << (int32_t)(13LL))) + ((e >> (int32_t)(31LL)) | (e << (int32_t)(1LL))));
        b = (e ^ b);
        f = kTable[(int32_t)(((b & 255LL) + 356LL))];
        d = (((e ^ d) - c) + f);
        *out0 = (a | ((kTable[(int32_t)(((d & 255LL) + 375LL))] + b) << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | (((c - f) ^ a) << (int32_t)(32LL)));
}

static void math_cc07e4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = ((a + y) ^ x);
        c = (kTable[(int32_t)((((a - y) & 255LL) + 357LL))] + b);
        d = (y >> (int32_t)(32LL));
        e = ((y - (d * 0x418f2331LL)) & 0xffffffffLL);
        f = ((e >> (int32_t)(19LL)) | (e << (int32_t)(13LL)));
        b = (((d - b) + 0x80f2cd35LL) & 0xffffffffLL);
        d = ((b >> (int32_t)(10LL)) | (b << (int32_t)(22LL)));
        e = (((b - 650093350LL) & 0xffffffffLL) ^ e);
        g = ((((((c - f) - a) + y) - d) - e) & 0xffffffffLL);
        a = ((((((e >> (int32_t)(3LL)) | (e << (int32_t)(29LL))) + f) + a) - y) + d);
        c = (-kTable[(int32_t)(((c & 255LL) + 165LL))]);
        *out0 = (g | (a << (int32_t)(32LL)));
        *out1 = ((((b + c) & 0xffffffffLL) ^ e) | (((((((g >> (int32_t)(20LL)) | (g << (int32_t)(12LL))) - 3279LL) ^ (a + 8752LL)) + b) + c) << (int32_t)(32LL)));
}

static void math_cc089c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = ((x - y) - a);
        c = (y >> (int32_t)(32LL));
        *out0 = ((b & 0xffffffffLL) | ((a - kTable[(int32_t)(((y & 255LL) + 449LL))]) << (int32_t)(32LL)));
        *out1 = ((((c * 909968610LL) + y) & 0xffffffffLL) | ((kTable[(int32_t)(((b & 255LL) + 41LL))] + c) << (int32_t)(32LL)));
}

static void math_cc08f0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = kTable[(int32_t)(((b & 255LL) + 269LL))];
        d = (a ^ x);
        e = kTable[(int32_t)((((b - d) & 255LL) + 32LL))];
        f = (((a - (c * 2LL)) + e) + y);
        g = (a * 0x58d21d39LL);
        h = (c * (-0x58d21d39LL));
        a = (kTable[(int32_t)((((a - y) & 255LL) + 322LL))] ^ d);
        i = (((f + 884175767LL) ^ ((g + h) + a)) & 0xffffffffLL);
        a = (((a * 2LL) + b) - d);
        b = (((a + g) + h) ^ ((e + y) - c));
        c = (((b + 0xa2fb62e8LL) ^ (f + 0x7241c4daLL)) & 0xffffffffLL);
        a = (((((a + f) + h) + g) + 0x7241c4daLL) & 0xffffffffLL);
        *out0 = (i | (c << (int32_t)(32LL)));
        *out1 = (((b - ((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL)))) & 0xffffffffLL) | (((((i >> (int32_t)(21LL)) | (i << (int32_t)(11LL))) + ((c >> (int32_t)(16LL)) | (c << (int32_t)(16LL)))) + a) << (int32_t)(32LL)));
}

static void math_cc0a70(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (((((y - a) + b) * 0x727a586dLL) ^ ((a * 0x460dbc0aLL) + x)) & 0xffffffffLL);
        d = (((((a * 0x460dbc0bLL) + x) - b) - y) ^ b);
        *out0 = (c | (((a - (b * 2LL)) + 477507669LL) << (int32_t)(32LL)));
        *out1 = ((kTable[(int32_t)(((d & 255LL) + 473LL))] ^ (((y - b) + 477507669LL) & 0xffffffffLL)) | ((d ^ c) << (int32_t)(32LL)));
}

static void math_cc0ae8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = ((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL)));
        d = ((((kTable[(int32_t)(((y & 255LL) + 118LL))] ^ (x >> (int32_t)(32LL))) + c) + y) & 0xffffffffLL);
        e = ((d >> (int32_t)(26LL)) | (d << (int32_t)(6LL)));
        b = (b - d);
        c = (((c + y) - kTable[(int32_t)(((b & 255LL) + 311LL))]) & 0xffffffffLL);
        f = ((((b + e) * 0x782c4a7cLL) & 0xffffffffLL) ^ c);
        b = ((b + e) & 0xffffffffLL);
        c = (((((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL))) + ((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL)))) & 0xffffffffLL) ^ d);
        b = (((b + c) + f) & 0xffffffffLL);
        c = (((((b >> (int32_t)(23LL)) | (b << (int32_t)(9LL))) + ((f >> (int32_t)(23LL)) | (f << (int32_t)(9LL)))) & 0xffffffffLL) ^ c);
        d = ((f - (b * 0x793341e9LL)) & 0xffffffffLL);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (d | ((((d + 13637LL) ^ b) ^ (((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL))) + 18125LL)) << (int32_t)(32LL)));
}

static void math_cc0bac(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (a - y);
        c = (y >> (int32_t)(32LL));
        d = (y - (((((y >> (int32_t)(40LL)) & 0xffffffLL) | (c << (int32_t)(24LL))) - 13704LL) ^ ((x - a) + 0x9f2e171cLL)));
        e = (d & 0xffffffffLL);
        e = (b - ((e >> (int32_t)(22LL)) | (e << (int32_t)(10LL))));
        b = (b & 0xffffffffLL);
        b = ((((((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL))) + x) - a) + 0x9f2dfe66LL) & 0xffffffffLL);
        f = (kTable[(int32_t)(((e & 255LL) + 299LL))] ^ b);
        g = ((b >> (int32_t)(16LL)) | (b << (int32_t)(16LL)));
        e = (e & 0xffffffffLL);
        h = ((e >> (int32_t)(11LL)) | (e << (int32_t)(21LL)));
        a = ((((c - x) + a) + 0x60d2019aLL) & 0xffffffffLL);
        b = ((d - ((a >> (int32_t)(18LL)) | (a << (int32_t)(14LL)))) - ((b >> (int32_t)(6LL)) | (b << (int32_t)(26LL))));
        c = (((((a + f) + h) + g) ^ b) & 0xffffffffLL);
        d = (-((f >> (int32_t)(4LL)) | (f << (int32_t)(28LL))));
        i = (c ^ kTable[(int32_t)((((((a + h) + d) + g) & 255LL) + 455LL))]);
        b = ((b + 0x5c41681eLL) ^ e);
        c = (b - kTable[(int32_t)(((c & 255LL) + 415LL))]);
        e = (c & 0xffffffffLL);
        b = (f + b);
        e = (((i + ((e >> (int32_t)(15LL)) | (e << (int32_t)(17LL)))) ^ b) & 0xffffffffLL);
        a = ((((((b + a) + h) + d) + g) + 635274038LL) & 0xffffffffLL);
        *out0 = (e | (((c - ((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL)))) - ((i >> (int32_t)(9LL)) | (i << (int32_t)(23LL)))) << (int32_t)(32LL)));
        *out1 = (((i - a) & 0xffffffffLL) | ((e ^ a) << (int32_t)(32LL)));
}

static void math_cc11ac(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (y & 0xffffffffLL);
        b = ((a >> (int32_t)(5LL)) | (a << (int32_t)(27LL)));
        c = (x >> (int32_t)(32LL));
        d = (((x >> (int32_t)(45LL)) & 524287LL) | (c << (int32_t)(19LL)));
        e = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        f = (((((b + x) + d) * 465265831LL) & 0xffffffffLL) ^ e);
        a = (e ^ a);
        e = (a ^ ((f >> (int32_t)(29LL)) | (f << (int32_t)(3LL))));
        b = (((((f + b) + x) + d) - c) - y);
        d = kTable[(int32_t)(((b & 255LL) + 115LL))];
        g = ((((-f) - (e * 2LL)) - d) & 0xffffffffLL);
        a = ((a + 0x6d826726LL) ^ (c + y));
        c = (d + e);
        d = (c & 0xffffffffLL);
        e = (((b + a) + e) - ((d >> (int32_t)(10LL)) | (d << (int32_t)(22LL))));
        h = (e & 0xffffffffLL);
        i = (g ^ (((h >> (int32_t)(31LL)) | (h << (int32_t)(1LL))) & 0xffffffffLL));
        a = (b ^ ((b - f) + a));
        b = ((g >> (int32_t)(7LL)) | (g << (int32_t)(25LL)));
        e = (-((((g >> (int32_t)(15LL)) | (g << (int32_t)(17LL))) - 13138LL) ^ (e + 11041LL)));
        *out0 = (i | ((h + (((d - a) - b) * 560761575LL)) << (int32_t)(32LL)));
        *out1 = (((((c - b) + e) + 0x5b3db5c5LL) & 0xffffffffLL) | (((a + e) ^ i) << (int32_t)(32LL)));
}

static void math_cc12fc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = ((((y - 5973LL) ^ x) ^ ((((x >> (int32_t)(43LL)) & 2097151LL) | (a << (int32_t)(21LL))) + 11005LL)) & 0xffffffffLL);
        a = (((a - y) + 0xca22dd41LL) & 0xffffffffLL);
        c = ((b - ((a >> (int32_t)(25LL)) | (a << (int32_t)(7LL)))) & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        b = ((d - ((b >> (int32_t)(31LL)) | (b << (int32_t)(1LL)))) & 0xffffffffLL);
        d = ((y - d) & 0xffffffffLL);
        a = ((((b >> (int32_t)(14LL)) | (b << (int32_t)(18LL))) + ((d >> (int32_t)(7LL)) | (d << (int32_t)(25LL)))) ^ a);
        *out0 = (c | (a << (int32_t)(32LL)));
        *out1 = (((((-c) - b) + d) & 0xffffffffLL) | ((b - ((a + 25459LL) ^ (((c >> (int32_t)(26LL)) | (c << (int32_t)(6LL))) - 8653LL))) << (int32_t)(32LL)));
}

static void math_cc13f8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = ((x >> (int32_t)(32LL)) ^ y);
        d = (y - ((((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL))) - 7921LL) ^ (c - 7370LL)));
        b = (b ^ c);
        c = ((d + b) ^ c);
        e = ((d + c) ^ c);
        d = ((((e + c) + b) ^ (d - b)) & 0xffffffffLL);
        b = (((c + b) - e) & 0xffffffffLL);
        c = ((((d >> (int32_t)(22LL)) | (d << (int32_t)(10LL))) + ((b >> (int32_t)(12LL)) | (b << (int32_t)(20LL)))) ^ e);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (((((-b) - c) + d) & 0xffffffffLL) | ((c ^ b) << (int32_t)(32LL)));
}

static void math_cc1478(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        a = (y >> (int32_t)(32LL));
        b = (x >> (int32_t)(32LL));
        c = kTable[(int32_t)(((b & 255LL) + 8LL))];
        d = ((a - x) + c);
        c = (x - c);
        e = (y & 0xffffffffLL);
        f = ((e >> (int32_t)(19LL)) | (e << (int32_t)(13LL)));
        g = (((y >> (int32_t)(37LL)) & 0x7ffffffLL) | (a << (int32_t)(27LL)));
        h = kTable[(int32_t)((((((c + f) + b) + g) & 255LL) + 262LL))];
        i = ((d - h) & 0xffffffffLL);
        e = ((c + a) ^ e);
        j = (kTable[(int32_t)(((e & 255LL) + 307LL))] ^ (((f + b) + g) & 0xffffffffLL));
        k = (i ^ j);
        e = (e + kTable[(int32_t)(((d & 255LL) + 390LL))]);
        l = (e ^ i);
        a = (((((-(c * 0x6a5ed7e3LL)) - (a * 284061982LL)) + ((((j - g) - b) - f) * 0x7b4d4901LL)) - (l * 284061982LL)) + (k * 284061982LL));
        b = kTable[(int32_t)((((e ^ j) & 255LL) + 472LL))];
        c = ((k >> (int32_t)(26LL)) | (k << (int32_t)(6LL)));
        e = (((((i - (a * 401197552LL)) + b) + k) + (((d - k) + l) * 0x435765e0LL)) ^ ((((-(a * 761664239LL)) - h) + k) + (((d - k) + l) * 360466687LL)));
        f = ((((((((e + (a * 40730865LL)) - (d * 0x713282c3LL)) + h) - (b * 2LL)) + c) - (l * 0x713282c2LL)) + (k * 0x713282c1LL)) & 0xffffffffLL);
        *out0 = (((((a + (h * 284061982LL)) + b) - c) & 0xffffffffLL) | (((((a * 761664239LL) + (e * 0xc764572LL)) + h) - (((d - k) + l) * 360466687LL)) << (int32_t)(32LL)));
        *out1 = (f | ((((((((d * 0x713282c3LL) - (a * 40730866LL)) - (h * 284061983LL)) + b) - (k * 0x713282c1LL)) + (l * 0x604411a4LL)) + (l * 284061982LL)) << (int32_t)(32LL)));
}

static void math_cc16f8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = ((((y + 29274LL) ^ (x >> (int32_t)(32LL))) ^ (b - 28152LL)) & 0xffffffffLL);
        d = ((c >> (int32_t)(21LL)) | (c << (int32_t)(11LL)));
        e = ((y + (b * 2LL)) + d);
        c = (((c + y) + b) + 0x547304aaLL);
        b = ((d + b) ^ c);
        c = (((e + 0x6cb10a83LL) ^ (b - 27444LL)) ^ c);
        d = ((e + 0x6cb166a5LL) ^ b);
        e = ((((c * 3LL) - (b * 2LL)) - (d * 2LL)) & 0xffffffffLL);
        f = (((((c * 2LL) - b) - d) + 0x536215beLL) ^ (b - c));
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = (((((kTable[(int32_t)(((f & 255LL) + 474LL))] - c) + d) + b) & 0xffffffffLL) | ((f - ((e >> (int32_t)(22LL)) | (e << (int32_t)(10LL)))) << (int32_t)(32LL)));
}

static void math_cc17b8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = ((x + y) + a);
        c = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        d = ((b & 0xffffffffLL) ^ c);
        e = (((y - c) + 521847744LL) & 0xffffffffLL);
        f = (d ^ e);
        g = (y & 0xffffffffLL);
        a = (((((g >> (int32_t)(8LL)) | (g << (int32_t)(24LL))) - 1819LL) ^ (c + 24335LL)) ^ a);
        c = (-((d >> (int32_t)(2LL)) | (d << (int32_t)(30LL))));
        e = (-((e >> (int32_t)(30LL)) | (e << (int32_t)(2LL))));
        g = kTable[(int32_t)(((((((f * 108LL) + a) + c) + e) & 255LL) + 58LL))];
        h = (((g + b) + c) + e);
        i = (kTable[(int32_t)(((((b - a) + d) & 255LL) + 293LL))] ^ f);
        b = (((((((a - (h * 0x47482b6eLL)) + (g * 0x47482b6dLL)) + i) - d) - b) & 0xffffffffLL) | (((((kTable[(int32_t)(((h & 255LL) + 379LL))] - a) + b) + d) + (((b + c) + e) * 0x47482b6dLL)) << (int32_t)(32LL)));
        *out0 = ((h & 0xffffffffLL) | ((((((f * 509723500LL) + a) + c) + e) - i) << (int32_t)(32LL)));
        *out1 = b;
}

static void math_cc1884(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (a + x);
        c = (y >> (int32_t)(32LL));
        d = (kTable[(int32_t)(((c & 255LL) + 331LL))] ^ y);
        e = ((a + y) & 0xffffffffLL);
        e = ((b - ((d - 29481LL) ^ (((e >> (int32_t)(19LL)) | (e << (int32_t)(13LL))) + 28248LL))) & 0xffffffffLL);
        a = ((d + a) + y);
        b = ((b + c) & 0xffffffffLL);
        c = (d ^ b);
        d = ((a + c) & 0xffffffffLL);
        f = (e ^ d);
        a = (a ^ c);
        g = (((f - a) + 0xc0b27f45LL) & 0xffffffffLL);
        e = (e ^ b);
        c = (c ^ ((e >> (int32_t)(28LL)) | (e << (int32_t)(4LL))));
        b = (d ^ b);
        *out0 = (g | ((a - c) << (int32_t)(32LL)));
        *out1 = ((((c - ((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL)))) - ((g >> (int32_t)(26LL)) | (g << (int32_t)(6LL)))) & 0xffffffffLL) | ((((b + c) - f) + 0x3f4d80bbLL) << (int32_t)(32LL)));
}

static void math_cc1934(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = (b - y);
        d = (c ^ b);
        c = (kTable[(int32_t)(((d & 255LL) + 398LL))] ^ (c + ((y >> (int32_t)(32LL)) ^ a)));
        e = (c ^ b);
        f = ((((-e) - c) - 35044951LL) & 0xffffffffLL);
        b = (-((c - 11403LL) ^ ((((x >> (int32_t)(63LL)) & 1LL) | (b << (int32_t)(1LL))) + 3844LL)));
        e = (e - kTable[(int32_t)((((((c + d) + b) + 87LL) & 255LL) + 4LL))]);
        b = (((((((f >> (int32_t)(15LL)) | (f << (int32_t)(17LL))) - 9517LL) ^ (e + 5102LL)) + c) + d) + b);
        c = (e & 0xffffffffLL);
        d = (c ^ kTable[(int32_t)((((b + 87LL) & 255LL) + 125LL))]);
        c = ((((b + 35035043LL) ^ (((c >> (int32_t)(1LL)) | (c << (int32_t)(31LL))) + 5393LL)) + f) & 0xffffffffLL);
        b = (((b + 35044951LL) ^ ((c >> (int32_t)(3LL)) | (c << (int32_t)(29LL)))) & 0xffffffffLL);
        *out0 = (a | ((c + d) << (int32_t)(32LL)));
        *out1 = ((b ^ d) | ((b ^ ((c + d) * 962921762LL)) << (int32_t)(32LL)));
}

static void math_cc1a28(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (((a + x) + b) & 0xffffffffLL);
        b = ((b + y) & 0xffffffffLL);
        d = (c ^ b);
        b = (((c >> (int32_t)(22LL)) | (c << (int32_t)(10LL))) + ((b >> (int32_t)(12LL)) | (b << (int32_t)(20LL))));
        c = (((b + a) + x) ^ c);
        e = (d - c);
        f = (a ^ y);
        d = (((b + f) + d) & 0xffffffffLL);
        g = ((e + 0x658dd0bfLL) ^ d);
        d = ((d >> (int32_t)(27LL)) | (d << (int32_t)(5LL)));
        h = (f * (-2LL));
        f = ((((((b - x) + c) + (f * 2LL)) - a) - 0x533b6e4aLL) & 0xffffffffLL);
        e = (f ^ e);
        c = (((((c - f) + d) + 707157098LL) & 0xffffffffLL) ^ f);
        *out0 = (((((((x - b) + g) + h) + d) + a) & 0xffffffffLL) | ((g - e) << (int32_t)(32LL)));
        *out1 = (((e - ((c >> (int32_t)(20LL)) | (c << (int32_t)(12LL)))) & 0xffffffffLL) | (((((((x + c) - b) + g) + h) + d) + a) << (int32_t)(32LL)));
}

static void math_cc1b18(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y & 0xffffffffLL);
        d = ((((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL))) + (x >> (int32_t)(32LL))) & 0xffffffffLL);
        c = (((((b - c) * 603764625LL) - 0x565fdf27LL) & 0xffffffffLL) ^ d);
        d = (d ^ b);
        b = (((((y - b) - ((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL)))) - ((c >> (int32_t)(13LL)) | (c << (int32_t)(19LL)))) + 0xad0bff37LL) & 0xffffffffLL);
        e = ((b >> (int32_t)(13LL)) | (b << (int32_t)(19LL)));
        d = ((kTable[(int32_t)(((c & 255LL) + 95LL))] + d) & 0xffffffffLL);
        *out0 = (a | ((c - e) << (int32_t)(32LL)));
        *out1 = (((b - ((d >> (int32_t)(7LL)) | (d << (int32_t)(25LL)))) & 0xffffffffLL) | ((d + ((e - c) * 452581705LL)) << (int32_t)(32LL)));
}

static void math_cc1bb0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (y ^ (x >> (int32_t)(32LL)));
        b = (x ^ (y >> (int32_t)(32LL)));
        c = kTable[(int32_t)(((b & 255LL) + 157LL))];
        d = kTable[(int32_t)(((a & 255LL) + 44LL))];
        a = ((((a - y) + c) - b) + d);
        e = (a & 0xffffffffLL);
        b = ((b - d) & 0xffffffffLL);
        c = (((((e >> (int32_t)(10LL)) | (e << (int32_t)(22LL))) + ((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL)))) ^ (y - c)) & 0xffffffffLL);
        a = (a + kTable[(int32_t)(((c & 255LL) + 115LL))]);
        b = (e ^ b);
        *out0 = ((x & 0xffffffffLL) | (a << (int32_t)(32LL)));
        *out1 = (((((((b >> (int32_t)(27LL)) | (b << (int32_t)(5LL))) - 23914LL) & 0xffffffffLL) ^ c) ^ ((a + 23732LL) & 0xffffffffLL)) | ((a + b) << (int32_t)(32LL)));
}

static void math_cc1e08(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((y - ((y >> (int32_t)(32LL)) ^ a)) & 0xffffffffLL);
        d = (((b + y) ^ ((c >> (int32_t)(3LL)) | (c << (int32_t)(29LL)))) & 0xffffffffLL);
        e = ((-c) - b);
        f = (e & 0xffffffffLL);
        f = ((d - 4625LL) ^ (((f >> (int32_t)(28LL)) | (f << (int32_t)(4LL))) + 29513LL));
        g = ((f + c) & 0xffffffffLL);
        h = ((g >> (int32_t)(13LL)) | (g << (int32_t)(19LL)));
        g = (-((g - 1691LL) ^ (((d >> (int32_t)(26LL)) | (d << (int32_t)(6LL))) + 23762LL)));
        e = (e + g);
        f = (kTable[(int32_t)(((e & 255LL) + 146LL))] + f);
        c = (((d - h) - kTable[(int32_t)((((f + c) & 255LL) + 115LL))]) & 0xffffffffLL);
        e = (c ^ ((e - d) + h));
        b = ((((f + g) - d) - b) + h);
        c = (c ^ kTable[(int32_t)(((b & 255LL) + 215LL))]);
        b = ((e + c) ^ b);
        d = ((b + 0x982cf918LL) ^ c);
        c = (((((c >> (int32_t)(3LL)) | (c << (int32_t)(29LL))) - 2013LL) ^ (b + 17625LL)) ^ e);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((b - c) & 0xffffffffLL) | ((c - d) << (int32_t)(32LL)));
}

static void math_cc1ef8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y & 0xffffffffLL);
        d = (((b - 11495LL) ^ (((c >> (int32_t)(16LL)) | (c << (int32_t)(16LL))) + 2771LL)) + (x >> (int32_t)(32LL)));
        e = ((b >> (int32_t)(26LL)) | (b << (int32_t)(6LL)));
        f = (d & 0xffffffffLL);
        f = ((f >> (int32_t)(14LL)) | (f << (int32_t)(18LL)));
        d = ((((d + b) + y) - e) - f);
        g = (kTable[(int32_t)(((d & 255LL) + 195LL))] ^ (((y - e) - f) & 0xffffffffLL));
        b = ((((f * 2LL) + (e * 2LL)) - (c * 2LL)) - b);
        c = (kTable[(int32_t)(((g & 255LL) + 257LL))] ^ b);
        b = (((b + 0x8b9420a9LL) ^ d) & 0xffffffffLL);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((g ^ (((b >> (int32_t)(11LL)) | (b << (int32_t)(21LL))) & 0xffffffffLL)) | (((c - 862862694LL) ^ b) << (int32_t)(32LL)));
}

static void math_cc2020(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = kTable[(int32_t)(((a & 255LL) + 33LL))];
        c = (((b + x) ^ ((a + y) + 0xb872e32LL)) & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        e = (y ^ (((y >> (int32_t)(47LL)) & 131071LL) | (d << (int32_t)(17LL))));
        a = (((e + a) + y) & 0xffffffffLL);
        f = (c ^ a);
        b = ((d - b) - x);
        c = (b + c);
        d = (c & 0xffffffffLL);
        *out0 = (f | ((kTable[(int32_t)((((b + e) & 255LL) + 20LL))] ^ a) << (int32_t)(32LL)));
        *out1 = ((((((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL))) + b) + e) & 0xffffffffLL) | ((c - ((f >> (int32_t)(23LL)) | (f << (int32_t)(9LL)))) << (int32_t)(32LL)));
}

static void math_cc209c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (y & 0xffffffffLL);
        b = ((a >> (int32_t)(17LL)) | (a << (int32_t)(15LL)));
        c = (x >> (int32_t)(32LL));
        d = (((x >> (int32_t)(47LL)) & 131071LL) | (c << (int32_t)(17LL)));
        e = (y >> (int32_t)(32LL));
        *out0 = ((((b + x) + d) & 0xffffffffLL) | (((((a >> (int32_t)(31LL)) | (a << (int32_t)(1LL))) + c) + (((y >> (int32_t)(54LL)) & 1023LL) | (e << (int32_t)(10LL)))) << (int32_t)(32LL)));
        *out1 = ((kTable[(int32_t)(((e & 255LL) + 467LL))] ^ a) | ((((((-b) - x) - d) * 0x530e2bbcLL) + e) << (int32_t)(32LL)));
}

static void math_cc20ec(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y + a);
        c = (y >> (int32_t)(32LL));
        a = (a ^ x);
        d = (y ^ (((y >> (int32_t)(38LL)) & 67108863LL) | (c << (int32_t)(26LL))));
        e = ((((b + a) + d) + 621531993LL) & 0xffffffffLL);
        f = (-((e >> (int32_t)(11LL)) | (e << (int32_t)(21LL))));
        g = (((b - c) + a) + f);
        h = (((e - (d * 2LL)) - c) & 0xffffffffLL);
        e = ((((h >> (int32_t)(4LL)) | (h << (int32_t)(28LL))) + e) & 0xffffffffLL);
        h = (kTable[(int32_t)((((g + 89LL) & 255LL) + 185LL))] ^ e);
        i = (((c - a) + f) & 0xffffffffLL);
        a = ((((((-d) - g) + h) + c) - a) - ((i >> (int32_t)(29LL)) | (i << (int32_t)(3LL))));
        c = (((g - h) + 621531993LL) & 0xffffffffLL);
        d = (((a - 621531993LL) & 0xffffffffLL) ^ c);
        e = ((e >> (int32_t)(29LL)) | (e << (int32_t)(3LL)));
        g = ((g + 621531993LL) & 0xffffffffLL);
        g = ((g >> (int32_t)(11LL)) | (g << (int32_t)(21LL)));
        i = ((((i + h) + g) + e) & 0xffffffffLL);
        b = ((((((((-((i >> (int32_t)(28LL)) | (i << (int32_t)(4LL)))) - a) + h) - g) - e) - (f * 2LL)) - b) & 0xffffffffLL);
        a = (i ^ kTable[(int32_t)((((a - 89LL) & 255LL) + 405LL))]);
        *out0 = (d | ((b ^ c) << (int32_t)(32LL)));
        *out1 = ((b ^ a) | ((a - d) << (int32_t)(32LL)));
}

static void math_cc21ac(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (-kTable[(int32_t)(((a & 255LL) + 436LL))]);
        c = (y >> (int32_t)(32LL));
        d = (kTable[(int32_t)(((c & 255LL) + 271LL))] ^ (y & 0xffffffffLL));
        e = (d ^ ((a - y) & 0xffffffffLL));
        f = (((((x + b) - a) + y) ^ ((e >> (int32_t)(16LL)) | (e << (int32_t)(16LL)))) & 0xffffffffLL);
        c = (((x + b) * 0x503c209cLL) ^ c);
        d = (c ^ d);
        e = ((e - d) & 0xffffffffLL);
        g = (f ^ (((e >> (int32_t)(22LL)) | (e << (int32_t)(10LL))) & 0xffffffffLL));
        a = (((((c + x) + b) - a) + y) & 0xffffffffLL);
        b = (((a >> (int32_t)(8LL)) | (a << (int32_t)(24LL))) + d);
        a = (f ^ a);
        c = ((b + a) ^ e);
        d = (g + kTable[(int32_t)(((c & 255LL) + 406LL))]);
        b = (b ^ ((a >> (int32_t)(30LL)) | (a << (int32_t)(2LL))));
        e = (c ^ b);
        f = ((d - kTable[(int32_t)(((e & 255LL) + 493LL))]) & 0xffffffffLL);
        a = (a - ((((g >> (int32_t)(28LL)) | (g << (int32_t)(4LL))) + 16146LL) ^ (c - 20672LL)));
        c = (a & 0xffffffffLL);
        b = ((b - ((c >> (int32_t)(24LL)) | (c << (int32_t)(8LL)))) & 0xffffffffLL);
        a = (a - kTable[(int32_t)(((d & 255LL) + 67LL))]);
        *out0 = (f | ((b ^ e) << (int32_t)(32LL)));
        *out1 = ((b ^ ((a + 0x55a83d7aLL) & 0xffffffffLL)) | ((a ^ ((f >> (int32_t)(10LL)) | (f << (int32_t)(22LL)))) << (int32_t)(32LL)));
}

static void math_cc2290(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = y;
        d = (b ^ c);
        c = (-((x >> (int32_t)(32LL)) ^ c));
        e = (((b + c) + 0x7d7f7e50LL) ^ d);
        f = ((d + b) - e);
        b = (((d + (b * 2LL)) + c) & 0xffffffffLL);
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = (((e - ((b >> (int32_t)(25LL)) | (b << (int32_t)(7LL)))) & 0xffffffffLL) | ((f ^ b) << (int32_t)(32LL)));
}

static void math_cc22e0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (x >> (int32_t)(32LL));
        d = ((y - ((b >> (int32_t)(4LL)) | (b << (int32_t)(28LL)))) & 0xffffffffLL);
        e = ((c + y) - ((d >> (int32_t)(3LL)) | (d << (int32_t)(29LL))));
        f = (e & 0xffffffffLL);
        b = ((((y + d) + b) + c) & 0xffffffffLL);
        c = kTable[(int32_t)(((b & 255LL) + 498LL))];
        d = ((((c - ((f >> (int32_t)(7LL)) | (f << (int32_t)(25LL)))) - f) + d) & 0xffffffffLL);
        c = (d ^ (e - c));
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((b ^ d) | ((b + kTable[(int32_t)(((c & 255LL) + 375LL))]) << (int32_t)(32LL)));
}

static void math_cc2360(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        b = ((((((x >> (int32_t)(38LL)) & 67108863LL) | (a << (int32_t)(26LL))) + ((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL)))) ^ x) & 0xffffffffLL);
        c = ((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL)));
        d = ((a + y) & 0xffffffffLL);
        e = ((d >> (int32_t)(19LL)) | (d << (int32_t)(13LL)));
        f = (y >> (int32_t)(32LL));
        g = ((c + e) + f);
        b = ((b - d) & 0xffffffffLL);
        d = ((g + ((b >> (int32_t)(5LL)) | (b << (int32_t)(27LL)))) & 0xffffffffLL);
        h = (g & 0xffffffffLL);
        h = ((y - f) - ((h >> (int32_t)(5LL)) | (h << (int32_t)(27LL))));
        i = (h & 0xffffffffLL);
        c = ((((a - c) - e) - ((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL)))) - ((i >> (int32_t)(31LL)) | (i << (int32_t)(1LL))));
        a = ((b + (((f - g) + a) * 881886977LL)) & 0xffffffffLL);
        b = (kTable[(int32_t)(((c & 255LL) + 438LL))] ^ a);
        e = ((h + ((d >> (int32_t)(24LL)) | (d << (int32_t)(8LL)))) & 0xffffffffLL);
        a = (a ^ d);
        c = ((c - ((e >> (int32_t)(29LL)) | (e << (int32_t)(3LL)))) - ((a >> (int32_t)(19LL)) | (a << (int32_t)(13LL))));
        d = (b ^ c);
        e = (e ^ a);
        f = (((c + d) - e) & 0xffffffffLL);
        b = (-kTable[(int32_t)(((b & 255LL) + 80LL))]);
        g = (((a + b) & 0xffffffffLL) ^ e);
        a = ((b - (d * 317612791LL)) + a);
        b = (a & 0xffffffffLL);
        *out0 = (f | (((g * 939226899LL) ^ (c - e)) << (int32_t)(32LL)));
        *out1 = (((((f - 2712LL) & 0xffffffffLL) ^ g) ^ ((((b >> (int32_t)(5LL)) | (b << (int32_t)(27LL))) - 28676LL) & 0xffffffffLL)) | ((a - ((f >> (int32_t)(28LL)) | (f << (int32_t)(4LL)))) << (int32_t)(32LL)));
}

static void math_cc2470(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = (((b - y) - 271318121LL) & 0xffffffffLL);
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        e = ((((c >> (int32_t)(14LL)) | (c << (int32_t)(18LL))) + ((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL)))) ^ y);
        f = (e * 2LL);
        d = (c ^ d);
        g = ((d >> (int32_t)(3LL)) | (d << (int32_t)(29LL)));
        h = (e + g);
        e = ((e + c) & 0xffffffffLL);
        d = (((((e >> (int32_t)(3LL)) | (e << (int32_t)(29LL))) - 9703LL) ^ (h - 12341LL)) + d);
        e = (h - kTable[(int32_t)(((d & 255LL) + 245LL))]);
        h = (e & 0xffffffffLL);
        c = (((f + c) + g) ^ ((h >> (int32_t)(23LL)) | (h << (int32_t)(9LL))));
        b = ((((d + f) + b) - y) + g);
        d = kTable[(int32_t)((((b + 151LL) & 255LL) + 37LL))];
        b = (((b - c) - 271318121LL) & 0xffffffffLL);
        f = (-((b >> (int32_t)(22LL)) | (b << (int32_t)(10LL))));
        *out0 = (a | (((c - h) + d) << (int32_t)(32LL)));
        *out1 = ((((e - d) + f) & 0xffffffffLL) | (((c + f) ^ b) << (int32_t)(32LL)));
}

static void math_cc2598(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (((b * 2LL) - (c * 4LL)) - (y * 3LL));
        e = (d & 0xffffffffLL);
        b = (((c * 2LL) - b) + y);
        f = (b & 0xffffffffLL);
        c = ((((e >> (int32_t)(7LL)) | (e << (int32_t)(25LL))) + ((f >> (int32_t)(29LL)) | (f << (int32_t)(3LL)))) ^ (c + y));
        d = (d - c);
        f = (d & 0xffffffffLL);
        b = ((b - ((e >> (int32_t)(10LL)) | (e << (int32_t)(22LL)))) & 0xffffffffLL);
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = ((((c - ((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL)))) - ((f >> (int32_t)(30LL)) | (f << (int32_t)(2LL)))) & 0xffffffffLL) | ((kTable[(int32_t)(((d & 255LL) + 361LL))] ^ b) << (int32_t)(32LL)));
}

static void math_cc2618(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x >> (int32_t)(32LL));
        b = (kTable[(int32_t)(((y & 255LL) + 361LL))] ^ a);
        c = (y >> (int32_t)(32LL));
        d = (c ^ y);
        a = (kTable[(int32_t)(((a & 255LL) + 392LL))] + x);
        e = (a & 0xffffffffLL);
        e = ((((e >> (int32_t)(29LL)) | (e << (int32_t)(3LL))) - 13044LL) ^ (b + 28311LL));
        f = ((((b - d) - e) - c) & 0xffffffffLL);
        g = (((d - e) - c) & 0xffffffffLL);
        a = (a - b);
        g = (((((f >> (int32_t)(7LL)) | (f << (int32_t)(25LL))) + ((g >> (int32_t)(12LL)) | (g << (int32_t)(20LL)))) ^ a) & 0xffffffffLL);
        h = (g - kTable[(int32_t)((((b - (d * 2LL)) & 255LL) + 421LL))]);
        a = kTable[(int32_t)(((a & 255LL) + 431LL))];
        g = ((g >> (int32_t)(11LL)) | (g << (int32_t)(21LL)));
        c = (((g + e) + c) - (a * 2LL));
        e = (h & 0xffffffffLL);
        e = (-((e >> (int32_t)(3LL)) | (e << (int32_t)(29LL))));
        h = ((((c + h) - b) + e) + (d * 3LL));
        c = ((h ^ (c + d)) & 0xffffffffLL);
        f = (((((((h - c) - b) - (a * 2LL)) + (d * 4LL)) - e) & 0xffffffffLL) | (((((((((c >> (int32_t)(30LL)) | (c << (int32_t)(2LL))) - 25587LL) ^ (h - 9884LL)) + f) + (a * 3LL)) - (d * 3LL)) - g) << (int32_t)(32LL)));
        *out0 = f;
        *out1 = (((c - h) & 0xffffffffLL) | ((((((a * 2LL) + e) + b) - (d * 4LL)) + c) << (int32_t)(32LL)));
}

static void math_cc285c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        int64_t l = 0;
        int64_t m = 0;
        a = (y >> (int32_t)(32LL));
        b = (x - y);
        c = (x >> (int32_t)(32LL));
        d = ((b - c) & 0xffffffffLL);
        e = ((d >> (int32_t)(21LL)) | (d << (int32_t)(11LL)));
        f = (e * (-0x6990d4ceLL));
        g = kTable[(int32_t)(((y & 255LL) + 31LL))];
        c = ((c - g) & 0xffffffffLL);
        h = ((c >> (int32_t)(1LL)) | (c << (int32_t)(31LL)));
        i = (h * (-0x6990d4ceLL));
        j = kTable[(int32_t)(((((((-g) - y) + a) + b) & 255LL) + 365LL))];
        k = (((((((d * 2LL) - y) - h) - e) + (a * 2LL)) + 0x4ec5a28cLL) & 0xffffffffLL);
        c = ((j - c) + d);
        l = (-((((k >> (int32_t)(25LL)) | (k << (int32_t)(7LL))) + 10523LL) ^ (c + 0x4ec5f05fLL)));
        m = (((((y + l) + ((i + f) * 0x7fffffffLL)) - d) - (a * 0x6990d4cfLL)) & 0xffffffffLL);
        c = kTable[(int32_t)((((c + 140LL) & 255LL) + 407LL))];
        b = ((((((((j - (y * 2LL)) + i) + f) + (a * 0x6990d4d0LL)) + (d * 3LL)) + 0x4ec5a28cLL) & 0xffffffffLL) | ((((((((-y) - ((((m >> (int32_t)(9LL)) | (m << (int32_t)(23LL))) + 22529LL) ^ ((k + c) + 10308LL))) - m) + l) - g) + a) + b) << (int32_t)(32LL)));
        a = ((((((((l - j) - c) + (k * 752768611LL)) - (d * 0x59bcacccLL)) + ((y - a) * 752768615LL)) - 0x7dfc293cLL) & 0xffffffffLL) | ((((((y - d) - a) + (((e + h) - a) * 0x6990d4cdLL)) + c) - j) << (int32_t)(32LL)));
        *out0 = b;
        *out1 = a;
}

static void math_cc2944(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        int64_t j = 0;
        int64_t k = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = (c * 2LL);
        e = ((b + y) & 0xffffffffLL);
        f = ((e >> (int32_t)(5LL)) | (e << (int32_t)(27LL)));
        b = ((((b * 2LL) + y) + c) & 0xffffffffLL);
        g = ((b >> (int32_t)(30LL)) | (b << (int32_t)(2LL)));
        h = (((((((e * 3LL) - y) - g) - f) + d) & 0xffffffffLL) ^ e);
        i = ((h >> (int32_t)(22LL)) | (h << (int32_t)(10LL)));
        j = (f * (-2LL));
        k = (g * (-2LL));
        d = (kTable[(int32_t)((((((((h - e) + i) + g) + f) - c) & 255LL) + 392LL))] ^ ((((((e * 2LL) + d) + j) + k) - (i * 2LL)) - h));
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((((((((y - (e * 5LL)) - (c * 4LL)) + (f * 3LL)) + (g * 3LL)) + (i * 2LL)) + h) & 0xffffffffLL) | ((d ^ (((((y + (b * 2LL)) + k) + j) - i) + c)) << (int32_t)(32LL)));
}

static void math_cc29d0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) ^ ((b >> (int32_t)(21LL)) | (b << (int32_t)(11LL)))) & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((y - c) & 0xffffffffLL);
        c = (((((d >> (int32_t)(6LL)) | (d << (int32_t)(26LL))) + ((b >> (int32_t)(14LL)) | (b << (int32_t)(18LL)))) & 0xffffffffLL) ^ c);
        b = ((b - ((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL)))) - ((c >> (int32_t)(9LL)) | (c << (int32_t)(23LL))));
        e = (b & 0xffffffffLL);
        f = (e ^ d);
        d = (c ^ d);
        b = (b - ((d >> (int32_t)(28LL)) | (d << (int32_t)(4LL))));
        c = ((c ^ e) ^ kTable[(int32_t)(((b & 255LL) + 158LL))]);
        d = ((f - ((c >> (int32_t)(28LL)) | (c << (int32_t)(4LL)))) & 0xffffffffLL);
        e = (d ^ (b + f));
        b = ((c - b) - f);
        c = (d ^ kTable[(int32_t)(((b & 255LL) + 244LL))]);
        d = ((e - ((c >> (int32_t)(22LL)) | (c << (int32_t)(10LL)))) & 0xffffffffLL);
        b = ((e + 0xab86327dLL) ^ b);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((b + c) & 0xffffffffLL) | ((((d >> (int32_t)(29LL)) | (d << (int32_t)(3LL))) + b) << (int32_t)(32LL)));
}

static void math_cc2a94(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (a + y);
        a = (a ^ x);
        c = (b + a);
        d = (y >> (int32_t)(32LL));
        a = (d - a);
        e = (kTable[(int32_t)(((c & 255LL) + 148LL))] ^ (a & 0xffffffffLL));
        f = ((d - 807067134LL) ^ y);
        a = (e ^ (((a + f) + 0xa2a66ef8LL) & 0xffffffffLL));
        g = ((a >> (int32_t)(23LL)) | (a << (int32_t)(9LL)));
        d = (((c - f) - d) & 0xffffffffLL);
        c = (c ^ ((d >> (int32_t)(15LL)) | (d << (int32_t)(17LL))));
        b = (((((e - d) + b) - 0x5d599108LL) & 0xffffffffLL) ^ d);
        d = ((b >> (int32_t)(12LL)) | (b << (int32_t)(20LL)));
        *out0 = ((((g + c) + d) & 0xffffffffLL) | ((b - a) << (int32_t)(32LL)));
        *out1 = (((a + kTable[(int32_t)((((e - c) & 255LL) + 120LL))]) & 0xffffffffLL) | (((e - c) + ((((-c) - d) - g) * 886352152LL)) << (int32_t)(32LL)));
}

static void math_cc2b80(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (((kTable[(int32_t)((((((a * (-70LL)) - (x * 70LL)) + y) & 255LL) + 452LL))] + a) - (y * 2LL)) + b);
        d = (((a - y) + 0xe53ebd20LL) & 0xffffffffLL);
        e = ((y - b) & 0xffffffffLL);
        f = ((((d >> (int32_t)(20LL)) | (d << (int32_t)(12LL))) + ((e >> (int32_t)(2LL)) | (e << (int32_t)(30LL)))) ^ (a + x));
        d = (((d - e) - 0x6af47c36LL) & 0xffffffffLL);
        a = (((-a) - x) * 955387974LL);
        d = (f - ((((d >> (int32_t)(26LL)) | (d << (int32_t)(6LL))) + 17626LL) ^ ((y + a) - 27797LL)));
        e = (((c - 930516717LL) ^ d) & 0xffffffffLL);
        b = (((f + 0xb98155c9LL) ^ (a + b)) & 0xffffffffLL);
        a = ((((b >> (int32_t)(3LL)) | (b << (int32_t)(29LL))) + y) + a);
        b = ((d + b) & 0xffffffffLL);
        *out0 = (e | (((c + 0x7a4a40eaLL) ^ (b + a)) << (int32_t)(32LL)));
        *out1 = (((a & 0xffffffffLL) ^ b) | ((e ^ b) << (int32_t)(32LL)));
}

static void math_cc2c58(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = ((((b * 3LL) + (y * 3LL)) + (c * 2LL)) ^ b);
        e = (((((((-b) - y) - c) - d) ^ (((d * 444957028LL) + ((b + y) * 0x4f90842cLL)) + (c * 889914056LL))) & 0xffffffffLL) | ((((((-b) - y) * 77496861LL) - (c * 0x4376e196LL)) + (d * 0x3ed85f79LL)) << (int32_t)(32LL)));
        *out0 = (a | (((((b * 4LL) + (y * 4LL)) + (c * 3LL)) + d) << (int32_t)(32LL)));
        *out1 = e;
}

static void math_cc2cb0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (b ^ (y & 0xffffffffLL));
        d = ((b + y) ^ (x >> (int32_t)(32LL)));
        b = (c - (d ^ b));
        d = (d + ((c >> (int32_t)(9LL)) | (c << (int32_t)(23LL))));
        c = ((d + c) & 0xffffffffLL);
        d = ((b ^ d) & 0xffffffffLL);
        b = ((b - ((c >> (int32_t)(25LL)) | (c << (int32_t)(7LL)))) - ((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL))));
        c = (c + d);
        e = (b ^ c);
        f = kTable[(int32_t)(((e & 255LL) + 443LL))];
        b = (b ^ d);
        c = ((b + e) ^ c);
        d = (e - c);
        c = (d ^ c);
        e = (((((f * 2LL) - d) - c) + (b * 2LL)) & 0xffffffffLL);
        b = (((d - f) - b) - c);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = ((b & 0xffffffffLL) | ((((b - 22767LL) ^ c) ^ (((e >> (int32_t)(1LL)) | (e << (int32_t)(31LL))) + 23423LL)) << (int32_t)(32LL)));
}

static void math_cc2db0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (((y >> (int32_t)(52LL)) & 4095LL) | (a << (int32_t)(12LL)));
        c = (x >> (int32_t)(32LL));
        d = (c ^ y);
        c = (((c + x) + d) & 0xffffffffLL);
        a = (c ^ a);
        e = ((a >> (int32_t)(12LL)) | (a << (int32_t)(20LL)));
        d = (((((y * 2LL) - (b * 2LL)) + d) + a) + e);
        f = ((d & 0xffffffffLL) ^ c);
        a = ((a - c) & 0xffffffffLL);
        *out0 = (f | ((d + 0x6caf6740LL) << (int32_t)(32LL)));
        *out1 = (((((e + y) - b) ^ ((a >> (int32_t)(7LL)) | (a << (int32_t)(25LL)))) & 0xffffffffLL) | ((((f >> (int32_t)(25LL)) | (f << (int32_t)(7LL))) + a) << (int32_t)(32LL)));
}

static void math_cc2e10(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = (((y * (-913054607LL)) & 0xffffffffLL) ^ a);
        c = (y >> (int32_t)(32LL));
        d = (-(((y >> (int32_t)(37LL)) & 0x7ffffffLL) | (c << (int32_t)(27LL))));
        a = (x - a);
        e = (a & 0xffffffffLL);
        f = (-((e >> (int32_t)(13LL)) | (e << (int32_t)(19LL))));
        g = (((b + y) + d) + f);
        e = (e ^ b);
        h = (kTable[(int32_t)((((g + 31LL) & 255LL) + 494LL))] ^ e);
        a = (kTable[(int32_t)(((a & 255LL) + 83LL))] + c);
        c = kTable[(int32_t)(((a & 255LL) + 443LL))];
        b = ((((b - g) + c) * 0x4ff06b03LL) ^ (g + 0x491ff71fLL));
        e = ((e >> (int32_t)(17LL)) | (e << (int32_t)(15LL)));
        *out0 = (h | (b << (int32_t)(32LL)));
        *out1 = (((((h + a) + e) ^ (((y + d) + f) - c)) & 0xffffffffLL) | (((b + h) ^ (a + e)) << (int32_t)(32LL)));
}

static void math_cc2ec4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (((((x >> (int32_t)(35LL)) & 536870911LL) | (a << (int32_t)(29LL))) - 20018LL) ^ (y - 30569LL));
        c = (y & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        *out0 = (((x - b) & 0xffffffffLL) | ((a - ((((c >> (int32_t)(27LL)) | (c << (int32_t)(5LL))) + 4245LL) ^ (d + 7859LL))) << (int32_t)(32LL)));
        *out1 = ((((d * (-0x3d6f4790LL)) & 0xffffffffLL) ^ c) | ((((b - x) + d) - 75482139LL) << (int32_t)(32LL)));
}

static void math_cc2f30(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = ((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL)));
        d = (x >> (int32_t)(32LL));
        e = (d * (-0x4957e450LL));
        d = (((((c + (y * 0x4957e451LL)) + e) + b) ^ (d - y)) & 0xffffffffLL);
        f = (d ^ (((e + (y * 0x4957e450LL)) + b) & 0xffffffffLL));
        b = ((kTable[(int32_t)((((((y * 80LL) + e) + b) & 255LL) + 193LL))] + c) + y);
        c = (b & 0xffffffffLL);
        d = ((((f >> (int32_t)(8LL)) | (f << (int32_t)(24LL))) + d) + ((c >> (int32_t)(12LL)) | (c << (int32_t)(20LL))));
        e = (-((f >> (int32_t)(27LL)) | (f << (int32_t)(5LL))));
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((b + e) & 0xffffffffLL) | ((((d + c) + e) ^ f) << (int32_t)(32LL)));
}

static void math_cc2fb4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = ((((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL))) + (x >> (int32_t)(32LL))) + ((c >> (int32_t)(17LL)) | (c << (int32_t)(15LL))));
        e = (c ^ b);
        f = (d + e);
        b = (f ^ b);
        c = (f ^ c);
        d = ((c + e) ^ d);
        e = (d * (-0x5a3c97c4LL));
        f = kTable[(int32_t)(((b & 255LL) + 8LL))];
        g = (f * (-0x5a3c97c2LL));
        h = ((((b + e) - (c * 2LL)) + g) & 0xffffffffLL);
        b = ((((f + (d * 2LL)) - b) + c) & 0xffffffffLL);
        d = ((((h >> (int32_t)(29LL)) | (h << (int32_t)(3LL))) + ((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL)))) ^ ((d + ((f + d) * 0x5a3c97c2LL)) + c));
        f = ((h + d) & 0xffffffffLL);
        b = (((f + b) & 0xffffffffLL) ^ f);
        c = (((((e * 271407165LL) + c) + (g * 990129773LL)) + ((c - d) * 571076581LL)) & 0xffffffffLL);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((((((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL))) + ((b >> (int32_t)(13LL)) | (b << (int32_t)(19LL)))) & 0xffffffffLL) ^ f) | ((c ^ b) << (int32_t)(32LL)));
}

static void math_cc3064(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) + y) & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = (((((b >> (int32_t)(12LL)) | (b << (int32_t)(20LL))) + y) + ((c >> (int32_t)(9LL)) | (c << (int32_t)(23LL)))) & 0xffffffffLL);
        e = ((d >> (int32_t)(27LL)) | (d << (int32_t)(5LL)));
        f = kTable[(int32_t)((((((d * 2LL) + b) - c) & 255LL) + 471LL))];
        g = (((((e - (d * 0x4d00c1d2LL)) + (b * 3LL)) - (c * 2LL)) + f) & 0xffffffffLL);
        h = (((b - (d * 0x4d00c1d3LL)) - c) & 0xffffffffLL);
        i = ((h >> (int32_t)(31LL)) | (h << (int32_t)(1LL)));
        b = (((((d + f) - c) + e) + (b * 2LL)) & 0xffffffffLL);
        b = ((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL)));
        *out0 = (a | (g << (int32_t)(32LL)));
        *out1 = (((((h - d) - i) - b) & 0xffffffffLL) | ((((d - ((g >> (int32_t)(15LL)) | (g << (int32_t)(17LL)))) + b) + i) << (int32_t)(32LL)));
}

static void math_cc30fc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (((b >> (int32_t)(20LL)) | (b << (int32_t)(12LL))) + (x >> (int32_t)(32LL)));
        d = ((y >> (int32_t)(32LL)) ^ a);
        b = ((c + (d * 2LL)) ^ b);
        e = (kTable[(int32_t)((((c + d) & 255LL) + 94LL))] ^ d);
        f = (b - e);
        e = (e ^ ((((-c) - b) - d) * 0xd5aa72bLL));
        g = (f - e);
        f = (-kTable[(int32_t)(((f & 255LL) + 287LL))]);
        h = (g ^ (((c + b) + f) + d));
        b = (((((g + c) + b) + f) + d) ^ e);
        c = (((-g) - b) + h);
        d = (b ^ h);
        b = (((d + 0x49fd3915LL) ^ ((g + b) + 421459341LL)) & 0xffffffffLL);
        e = (((c - ((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL)))) + 0xe6e10a73LL) & 0xffffffffLL);
        c = (d ^ kTable[(int32_t)((((c + 115LL) & 255LL) + 175LL))]);
        b = (b + c);
        *out0 = (a | (e << (int32_t)(32LL)));
        *out1 = ((b & 0xffffffffLL) | (((b + 31220LL) ^ ((((e >> (int32_t)(18LL)) | (e << (int32_t)(14LL))) - 19977LL) ^ c)) << (int32_t)(32LL)));
}

static void math_cc31e8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) & 0xffffffffLL);
        d = (a - ((((b >> (int32_t)(15LL)) | (b << (int32_t)(17LL))) + 4138LL) ^ (c - 29269LL)));
        a = (x - a);
        b = ((a + c) ^ b);
        e = (a & 0xffffffffLL);
        c = ((((((e >> (int32_t)(5LL)) | (e << (int32_t)(27LL))) - 26683LL) ^ (d + 17547LL)) & 0xffffffffLL) ^ c);
        e = ((d + (b * 2LL)) - c);
        d = (d & 0xffffffffLL);
        a = ((((d >> (int32_t)(25LL)) | (d << (int32_t)(7LL))) + a) & 0xffffffffLL);
        d = (e ^ a);
        a = (c ^ (((a >> (int32_t)(11LL)) | (a << (int32_t)(21LL))) & 0xffffffffLL));
        f = kTable[(int32_t)((((e + a) & 255LL) + 101LL))];
        b = ((((-((d - 20126LL) ^ (((a >> (int32_t)(8LL)) | (a << (int32_t)(24LL))) - 21356LL))) - c) + b) & 0xffffffffLL);
        c = ((b >> (int32_t)(16LL)) | (b << (int32_t)(16LL)));
        g = (((((-e) - a) - f) + d) + c);
        h = (g & 0xffffffffLL);
        i = (d ^ a);
        b = (b ^ i);
        a = ((((kTable[(int32_t)(((b & 255LL) + 145LL))] + e) + a) - c) & 0xffffffffLL);
        c = (((a >> (int32_t)(5LL)) | (a << (int32_t)(27LL))) & 0xffffffffLL);
        d = ((((h + (f * 2LL)) - (d * 2LL)) + i) & 0xffffffffLL);
        b = (b - ((((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL))) - 7887LL) ^ (g + 15737LL)));
        *out0 = ((h ^ c) | ((a ^ kTable[(int32_t)(((b & 255LL) + 89LL))]) << (int32_t)(32LL)));
        *out1 = (((b + (d ^ h)) & 0xffffffffLL) | ((d ^ c) << (int32_t)(32LL)));
}

static void math_cc3304(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = ((y + 0x43a8c11cLL) ^ (x >> (int32_t)(32LL)));
        b = (x ^ (y >> (int32_t)(32LL)));
        c = (-kTable[(int32_t)(((b & 255LL) + 256LL))]);
        b = (((a * 2LL) + b) & 0xffffffffLL);
        d = ((b >> (int32_t)(1LL)) | (b << (int32_t)(31LL)));
        *out0 = ((x & 0xffffffffLL) | ((((a - y) + c) - d) << (int32_t)(32LL)));
        *out1 = ((kTable[(int32_t)((((((b * 2LL) - y) + c) & 255LL) + 504LL))] ^ b) | ((((b * 2LL) - a) + d) << (int32_t)(32LL)));
}

static void math_cc336c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (-(x >> (int32_t)(32LL)));
        d = (((b + c) - y) & 0xffffffffLL);
        e = ((b + y) ^ ((d >> (int32_t)(29LL)) | (d << (int32_t)(3LL))));
        f = (b * 7LL);
        g = (y * 2LL);
        h = (((((e * 3LL) + (b * 5LL)) + c) + y) & 0xffffffffLL);
        i = ((h >> (int32_t)(11LL)) | (h << (int32_t)(21LL)));
        c = (((((((f + g) + (e * 4LL)) - i) + c) + 0x6ade67cLL) ^ (((((e * 5LL) + f) + c) + g) + i)) & 0xffffffffLL);
        *out0 = (a | ((((h * 2LL) - d) + 0x6ade67cLL) << (int32_t)(32LL)));
        *out1 = (c | (((((c + (h * 2LL)) - d) + 0x6ade67cLL) ^ ((((b * (-2LL)) - y) - (e * 2LL)) - i)) << (int32_t)(32LL)));
}

static void math_cc33dc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x ^ (y >> (int32_t)(32LL)));
        b = ((kTable[(int32_t)(((a & 255LL) + 188LL))] + y) & 0xffffffffLL);
        c = (x >> (int32_t)(32LL));
        d = (((((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL))) + c) - y) & 0xffffffffLL);
        a = ((a - kTable[(int32_t)((((c - y) & 255LL) + 17LL))]) & 0xffffffffLL);
        b = (b ^ ((a >> (int32_t)(29LL)) | (a << (int32_t)(3LL))));
        c = (d ^ kTable[(int32_t)(((b & 255LL) + 359LL))]);
        d = ((d >> (int32_t)(23LL)) | (d << (int32_t)(9LL)));
        *out0 = ((x & 0xffffffffLL) | (c << (int32_t)(32LL)));
        *out1 = (((((b - a) - d) - 329327389LL) & 0xffffffffLL) | (((a + c) + d) << (int32_t)(32LL)));
}

static void math_cc34d0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        int64_t i = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y & 0xffffffffLL);
        c = (((c >> (int32_t)(17LL)) | (c << (int32_t)(15LL))) + (x >> (int32_t)(32LL)));
        d = kTable[(int32_t)(((c & 255LL) + 506LL))];
        e = ((((b >> (int32_t)(13LL)) | (b << (int32_t)(19LL))) + y) & 0xffffffffLL);
        c = ((c ^ ((e >> (int32_t)(10LL)) | (e << (int32_t)(22LL)))) & 0xffffffffLL);
        e = (((c + (e * 0x70ae7845LL)) + ((b - d) * 0x60a43536LL)) & 0xffffffffLL);
        f = ((e >> (int32_t)(13LL)) | (e << (int32_t)(19LL)));
        g = (((c - e) * 270935411LL) & 0xffffffffLL);
        c = (-((c >> (int32_t)(1LL)) | (c << (int32_t)(31LL))));
        h = (-((g >> (int32_t)(5LL)) | (g << (int32_t)(27LL))));
        g = ((((((g - d) + b) + h) + c) - 0x7a20b302LL) & 0xffffffffLL);
        i = ((g >> (int32_t)(19LL)) | (g << (int32_t)(13LL)));
        e = (((((((g - d) + b) + i) + h) + f) + c) ^ e);
        b = (((((f + b) - d) + c) + h) + i);
        c = (b ^ g);
        d = ((e + c) & 0xffffffffLL);
        b = (e ^ b);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (((b + c) & 0xffffffffLL) | ((((b * 2LL) + c) + ((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL)))) << (int32_t)(32LL)));
}

static void math_cc3590(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (((x >> (int32_t)(32LL)) - y) & 0xffffffffLL);
        c = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        d = (c ^ (y & 0xffffffffLL));
        e = ((((b >> (int32_t)(30LL)) | (b << (int32_t)(2LL))) + 4462LL) ^ (d - 29986LL));
        f = (d * (-0x75b48ad0LL));
        d = (((((e + f) + c) + b) & 0xffffffffLL) ^ d);
        c = ((((e + f) + d) + c) + b);
        b = (((c + 9137LL) ^ (f + b)) ^ (((d >> (int32_t)(13LL)) | (d << (int32_t)(19LL))) - 8556LL));
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((c + d) & 0xffffffffLL) | (((c - b) + 0xabb69b66LL) << (int32_t)(32LL)));
}

static void mix_cbc2e4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = y;
        c = ((x >> (int32_t)(32LL)) ^ b);
        d = ((y >> (int32_t)(32LL)) ^ a);
        b = ((d + 0x650e09ccLL) ^ b);
        e = (c ^ kTable[(int32_t)(((b & 255LL) + 152LL))]);
        c = (d ^ (b + c));
        d = ((c - e) & 0xffffffffLL);
        b = ((b - (c * 0x4267b287LL)) & 0xffffffffLL);
        c = (e ^ (((d >> (int32_t)(21LL)) | (d << (int32_t)(11LL))) + ((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL)))));
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (((b + d) & 0xffffffffLL) | ((d - (c * 0x59a9a185LL)) << (int32_t)(32LL)));
}

static void mix_cbd25c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (x - a);
        c = (y & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        *out0 = ((b & 0xffffffffLL) | ((a ^ ((c >> (int32_t)(15LL)) | (c << (int32_t)(17LL)))) << (int32_t)(32LL)));
        *out1 = ((((y - b) - d) & 0xffffffffLL) | (((b + d) + 0xbe90e19LL) << (int32_t)(32LL)));
}

static void mix_cbd28c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = ((b + c) + ((b - y) * 0x49a3f9d0LL));
        e = ((((b * 2LL) - c) - (y * 2LL)) & 0xffffffffLL);
        b = ((((y - ((((e >> (int32_t)(2LL)) | (e << (int32_t)(30LL))) - 3756LL) ^ (d + 3901LL))) - b) & 0xffffffffLL) | ((((y * 0x49a3f9ceLL) - (b * 0x49a3f9cfLL)) - (c * 2LL)) << (int32_t)(32LL)));
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = b;
}

static void mix_cbd8a8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((y + 278999759LL) ^ (x >> (int32_t)(32LL)));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (c ^ b);
        b = (b ^ ((c + y) + d));
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((((b + c) + y) + d) & 0xffffffffLL) | ((d - b) << (int32_t)(32LL)));
}

static void mix_cbda60(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (y & 0xffffffffLL);
        c = (((x >> (int32_t)(32LL)) ^ ((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL)))) & 0xffffffffLL);
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        b = ((((c - 19832LL) & 0xffffffffLL) ^ b) ^ ((((d >> (int32_t)(26LL)) | (d << (int32_t)(6LL))) - 7061LL) & 0xffffffffLL));
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (b | ((((b - 6100LL) ^ (((c >> (int32_t)(16LL)) | (c << (int32_t)(16LL))) - 7259LL)) + d) << (int32_t)(32LL)));
}

static void mix_cbe3c4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (y >> (int32_t)(32LL));
        c = (x >> (int32_t)(32LL));
        d = ((((y + c) - b) - 345624790LL) & 0xffffffffLL);
        e = ((d >> (int32_t)(4LL)) | (d << (int32_t)(28LL)));
        b = ((((-e) - c) * 0x81a2145LL) ^ ((b - c) + 619238523LL));
        d = ((((((e * 2LL) + (c * 2LL)) + (d ^ b)) - b) + 0x6ef401eLL) & 0xffffffffLL);
        f = ((((d >> (int32_t)(7LL)) | (d << (int32_t)(25LL))) + 376LL) ^ (((b - e) - c) + 0x67b28816LL));
        b = (((f - d) + b) + 0x6ef401eLL);
        *out0 = (a | ((d - kTable[(int32_t)((((b + 38LL) & 255LL) + 105LL))]) << (int32_t)(32LL)));
        *out1 = (((b - 815507162LL) & 0xffffffffLL) | ((((((f - d) + e) + c) + 0x6ea16cb1LL) ^ a) << (int32_t)(32LL)));
}

static void mix_cbe484(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = (((y + (x >> (int32_t)(32LL))) - 760974399LL) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((y - c) & 0xffffffffLL) | ((c - ((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL)))) << (int32_t)(32LL)));
}

static void mix_cbe4bc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL))) + y);
        d = (-(x >> (int32_t)(32LL)));
        *out0 = (a | ((c + b) << (int32_t)(32LL)));
        *out1 = (((c ^ (d - y)) & 0xffffffffLL) | ((((((-y) - b) - c) + d) - 0x6f19bc44LL) << (int32_t)(32LL)));
}

static void mix_cbefa8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = (b - y);
        d = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = (((d + b) & 0xffffffffLL) | ((kTable[(int32_t)(((c & 255LL) + 393LL))] ^ d) << (int32_t)(32LL)));
}

static void mix_cbf548(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x >> (int32_t)(32LL));
        b = (((a + 0x67e17e93LL) ^ x) & 0xffffffffLL);
        a = ((a ^ y) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        d = (((((y >> (int32_t)(39LL)) & 33554431LL) | (c << (int32_t)(25LL))) + y) & 0xffffffffLL);
        c = ((((((a >> (int32_t)(26LL)) | (a << (int32_t)(6LL))) + c) + ((b >> (int32_t)(19LL)) | (b << (int32_t)(13LL)))) + b) - a);
        *out0 = (((b - a) & 0xffffffffLL) | ((a - ((d >> (int32_t)(23LL)) | (d << (int32_t)(9LL)))) << (int32_t)(32LL)));
        *out1 = (((c + d) & 0xffffffffLL) | (c << (int32_t)(32LL)));
}

static void mix_cbf6e8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = ((a + x) & 0xffffffffLL);
        a = (a + y);
        c = (y >> (int32_t)(32LL));
        *out0 = (b | (a << (int32_t)(32LL)));
        *out1 = (((kTable[(int32_t)(((c & 255LL) + 206LL))] + y) & 0xffffffffLL) | ((c - ((((b >> (int32_t)(18LL)) | (b << (int32_t)(14LL))) - 15432LL) ^ (a + 6137LL))) << (int32_t)(32LL)));
}

static void mix_cbf8d0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (x >> (int32_t)(32LL));
        c = ((y >> (int32_t)(32LL)) + b);
        d = (kTable[(int32_t)(((c & 255LL) + 299LL))] ^ y);
        b = (kTable[(int32_t)(((d & 255LL) + 167LL))] ^ b);
        c = (c - b);
        d = (d ^ kTable[(int32_t)(((c & 255LL) + 233LL))]);
        e = ((c + d) & 0xffffffffLL);
        b = (d ^ b);
        d = (((e >> (int32_t)(2LL)) | (e << (int32_t)(30LL))) + b);
        b = ((c - b) ^ kTable[(int32_t)(((d & 255LL) + 47LL))]);
        c = (e ^ b);
        d = ((d - (c * 0x7c7cdf0aLL)) & 0xffffffffLL);
        b = (((((d >> (int32_t)(17LL)) | (d << (int32_t)(15LL))) + 13720LL) ^ (c + 31021LL)) + b);
        *out0 = (a | (((b + d) + c) << (int32_t)(32LL)));
        *out1 = (((b + c) & 0xffffffffLL) | ((b ^ a) << (int32_t)(32LL)));
}

static void mix_cbf990(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (x >> (int32_t)(32LL));
        d = kTable[(int32_t)(((b & 255LL) + 388LL))];
        b = ((b + c) + d);
        e = kTable[(int32_t)(((b & 255LL) + 413LL))];
        d = (d + y);
        f = (d & 0xffffffffLL);
        c = ((((f >> (int32_t)(26LL)) | (f << (int32_t)(6LL))) - 23059LL) ^ ((c - y) ^ (b + 26083LL)));
        *out0 = (a | (((((-b) - f) - e) + 0x6394a376LL) << (int32_t)(32LL)));
        *out1 = ((((d + e) ^ ((b + c) + 0x9c6b5c8aLL)) & 0xffffffffLL) | (((c - f) - e) << (int32_t)(32LL)));
}

static void mix_cbff20(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = ((-y) - b);
        d = ((x >> (int32_t)(32LL)) ^ y);
        b = (b ^ d);
        d = ((d - c) ^ kTable[(int32_t)(((b & 255LL) + 107LL))]);
        e = ((c + d) & 0xffffffffLL);
        b = (b - kTable[(int32_t)(((c & 255LL) + 494LL))]);
        c = (d - kTable[(int32_t)((b & 255LL))]);
        d = (c & 0xffffffffLL);
        d = (e ^ ((d >> (int32_t)(13LL)) | (d << (int32_t)(19LL))));
        b = (b ^ ((e >> (int32_t)(9LL)) | (e << (int32_t)(23LL))));
        c = ((c - kTable[(int32_t)(((b & 255LL) + 360LL))]) & 0xffffffffLL);
        e = (d ^ c);
        f = ((((((-c) - b) - d) * 767472894LL) & 0xffffffffLL) ^ c);
        g = kTable[(int32_t)(((f & 255LL) + 434LL))];
        b = ((((c + b) + d) & 0xffffffffLL) ^ kTable[(int32_t)(((e & 255LL) + 477LL))]);
        c = (f ^ (((b >> (int32_t)(28LL)) | (b << (int32_t)(4LL))) & 0xffffffffLL));
        *out0 = (a | ((e - g) << (int32_t)(32LL)));
        *out1 = (c | ((((b - c) - e) + g) << (int32_t)(32LL)));
}

static void mix_cc0474(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((y ^ (x >> (int32_t)(32LL))) & 0xffffffffLL);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (y - c);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | ((((d + 14629LL) ^ (((b >> (int32_t)(7LL)) | (b << (int32_t)(25LL))) + 1742LL)) ^ c) << (int32_t)(32LL)));
}

static void mix_cc06c0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x >> (int32_t)(32LL));
        b = (x - kTable[(int32_t)(((a & 255LL) + 477LL))]);
        c = (y >> (int32_t)(32LL));
        *out0 = ((b & 0xffffffffLL) | (((c + y) ^ a) << (int32_t)(32LL)));
        *out1 = (((kTable[(int32_t)(((c & 255LL) + 97LL))] + y) & 0xffffffffLL) | ((b + c) << (int32_t)(32LL)));
}

static void mix_cc09b4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (kTable[(int32_t)(((b & 255LL) + 96LL))] ^ y);
        d = (kTable[(int32_t)(((y & 255LL) + 439LL))] ^ (x >> (int32_t)(32LL)));
        e = (kTable[(int32_t)(((c & 255LL) + 457LL))] ^ d);
        c = (((e + c) - b) + d);
        b = ((e * (-0x6e37e9edLL)) ^ (b - d));
        d = (((c - e) ^ (b * (-0xb46cd0dLL))) & 0xffffffffLL);
        e = (-((d >> (int32_t)(9LL)) | (d << (int32_t)(23LL))));
        b = (b ^ c);
        d = (d + b);
        f = (((c + e) - kTable[(int32_t)(((d & 255LL) + 406LL))]) & 0xffffffffLL);
        b = ((c + b) + e);
        *out0 = (a | (f << (int32_t)(32LL)));
        *out1 = ((((b + 0x42c8cf2dLL) ^ d) & 0xffffffffLL) | (((b - ((f >> (int32_t)(30LL)) | (f << (int32_t)(2LL)))) + 0x42c8cf2dLL) << (int32_t)(32LL)));
}

static void mix_cc0cc0(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (y & 0xffffffffLL);
        d = (((((y >> (int32_t)(51LL)) & 8191LL) | (b << (int32_t)(13LL))) + ((c >> (int32_t)(14LL)) | (c << (int32_t)(18LL)))) ^ a);
        a = (x - (((x >> (int32_t)(36LL)) & 0xfffffffLL) | (a << (int32_t)(28LL))));
        e = (a ^ b);
        f = ((((d - a) * 0x618aea69LL) + e) & 0xffffffffLL);
        b = (((a + b) ^ c) + e);
        c = ((b + 36106196LL) & 0xffffffffLL);
        e = ((((f >> (int32_t)(12LL)) | (f << (int32_t)(20LL))) + ((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL)))) & 0xffffffffLL);
        a = ((a - d) & 0xffffffffLL);
        g = (e ^ a);
        b = (b + d);
        d = (b ^ e);
        c = ((f + c) & 0xffffffffLL);
        a = (f ^ ((((b ^ a) + 29250LL) ^ (d + 2395LL)) & 0xffffffffLL));
        *out0 = (g | ((d - ((c >> (int32_t)(6LL)) | (c << (int32_t)(26LL)))) << (int32_t)(32LL)));
        *out1 = ((a ^ c) | ((a ^ ((g >> (int32_t)(31LL)) | (g << (int32_t)(1LL)))) << (int32_t)(32LL)));
}

static void mix_cc0d5c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = (y >> (int32_t)(32LL));
        c = (y - (((y >> (int32_t)(39LL)) & 33554431LL) | (b << (int32_t)(25LL))));
        d = (c & 0xffffffffLL);
        e = (a ^ x);
        a = (a + y);
        b = (b ^ (e + 0x7b5d37d5LL));
        f = ((a - ((d >> (int32_t)(31LL)) | (d << (int32_t)(1LL)))) & 0xffffffffLL);
        c = (kTable[(int32_t)((((c - b) & 255LL) + 299LL))] ^ f);
        a = ((e - kTable[(int32_t)(((a & 255LL) + 443LL))]) & 0xffffffffLL);
        e = ((((a >> (int32_t)(22LL)) | (a << (int32_t)(10LL))) + ((f >> (int32_t)(12LL)) | (f << (int32_t)(20LL)))) ^ b);
        *out0 = (((a - (f * 0x50278c2aLL)) & 0xffffffffLL) | (c << (int32_t)(32LL)));
        *out1 = (((((((f * 0x50278c2aLL) - e) - a) + d) - b) & 0xffffffffLL) | ((((e - (f * 0x50278c2aLL)) + a) + c) << (int32_t)(32LL)));
}

static void mix_cc0df4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x - y);
        b = (x >> (int32_t)(32LL));
        c = kTable[(int32_t)(((y & 255LL) + 85LL))];
        d = (((a - (b * 2LL)) + c) & 0xffffffffLL);
        e = (y >> (int32_t)(32LL));
        f = (e ^ y);
        a = ((a - b) + e);
        *out0 = (d | (((b - c) + kTable[(int32_t)(((f & 255LL) + 367LL))]) << (int32_t)(32LL)));
        *out1 = (((a + f) & 0xffffffffLL) | ((a ^ d) << (int32_t)(32LL)));
}

static void mix_cc0e54(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (y >> (int32_t)(32LL));
        b = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        c = (((y * (-969387324LL)) & 0xffffffffLL) ^ b);
        d = ((c + ((y + a) * 945028798LL)) - 43427200LL);
        e = (y + a);
        b = (-kTable[(int32_t)(((b & 255LL) + 157LL))]);
        a = ((((a + x) + b) + 0x8e293cf5LL) & 0xffffffffLL);
        f = (((e + 0x8a2a9ac0LL) ^ ((a >> (int32_t)(31LL)) | (a << (int32_t)(1LL)))) & 0xffffffffLL);
        g = (d ^ ((f >> (int32_t)(4LL)) | (f << (int32_t)(28LL))));
        b = (((((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL))) - 10034LL) ^ ((e + 0x8a2a809aLL) ^ (x + b))) & 0xffffffffLL);
        c = (b ^ d);
        b = ((b >> (int32_t)(29LL)) | (b << (int32_t)(3LL)));
        d = (f ^ ((((-a) - b) * 0x69557badLL) & 0xffffffffLL));
        e = (-((d >> (int32_t)(6LL)) | (d << (int32_t)(26LL))));
        a = ((a + b) ^ kTable[(int32_t)(((c & 255LL) + 203LL))]);
        *out0 = ((((g * 0x4e5c1a7fLL) + c) & 0xffffffffLL) | ((g + e) << (int32_t)(32LL)));
        *out1 = (((d + a) & 0xffffffffLL) | (((((g * 0x4e5c1a80LL) + e) + a) + c) << (int32_t)(32LL)));
}

static void mix_cc0f34(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (a ^ (y >> (int32_t)(32LL)));
        c = (kTable[(int32_t)(((b & 255LL) + 290LL))] + y);
        d = (kTable[(int32_t)(((y & 255LL) + 417LL))] ^ (x >> (int32_t)(32LL)));
        e = (c ^ d);
        c = (((c - d) - b) & 0xffffffffLL);
        f = (e - ((c >> (int32_t)(31LL)) | (c << (int32_t)(1LL))));
        b = (e ^ (d + b));
        *out0 = (a | (((f + b) + kTable[(int32_t)(((f & 255LL) + 228LL))]) << (int32_t)(32LL)));
        *out1 = (((-f) & 0xffffffffLL) | (((((-c) - (f * 2LL)) + b) + 85603006LL) << (int32_t)(32LL)));
}

static void mix_cc0fc8(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = ((x >> (int32_t)(32LL)) & 0xffffffffLL);
        b = ((x - kTable[(int32_t)(((a & 255LL) + 428LL))]) & 0xffffffffLL);
        c = (y >> (int32_t)(32LL));
        a = (((c + y) & 0xffffffffLL) ^ a);
        d = (b ^ a);
        e = (b ^ c);
        *out0 = (d | (((((y - b) + a) - c) + e) << (int32_t)(32LL)));
        *out1 = (((((y - b) - c) - e) & 0xffffffffLL) | ((e - d) << (int32_t)(32LL)));
}

static void mix_cc1010(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        b = ((a - ((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL)))) & 0xffffffffLL);
        c = (((((b >> (int32_t)(10LL)) | (b << (int32_t)(22LL))) + a) + x) & 0xffffffffLL);
        d = (y >> (int32_t)(32LL));
        e = (kTable[(int32_t)(((d & 255LL) + 270LL))] + y);
        f = (e & 0xffffffffLL);
        a = ((a + x) & 0xffffffffLL);
        a = (d - ((a >> (int32_t)(24LL)) | (a << (int32_t)(8LL))));
        d = (a & 0xffffffffLL);
        *out0 = (c | ((b ^ (((f >> (int32_t)(8LL)) | (f << (int32_t)(24LL))) + ((d >> (int32_t)(5LL)) | (d << (int32_t)(27LL))))) << (int32_t)(32LL)));
        *out1 = (((e - kTable[(int32_t)(((a & 255LL) + 346LL))]) & 0xffffffffLL) | ((d ^ c) << (int32_t)(32LL)));
}

static void mix_cc1080(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        int64_t h = 0;
        a = (y >> (int32_t)(32LL));
        b = (a + y);
        c = (b & 0xffffffffLL);
        d = (x >> (int32_t)(32LL));
        e = (c ^ d);
        f = kTable[(int32_t)(((e & 255LL) + 409LL))];
        d = (((y - 17428LL) ^ x) ^ ((((x >> (int32_t)(51LL)) & 8191LL) | (d << (int32_t)(13LL))) + 5053LL));
        c = ((c >> (int32_t)(28LL)) | (c << (int32_t)(4LL)));
        g = (-kTable[(int32_t)(((((e + a) + d) & 255LL) + 12LL))]);
        h = ((((y + g) + f) + ((f + d) * 0x5d765e37LL)) - e);
        b = ((b + g) & 0xffffffffLL);
        b = ((((-((((b >> (int32_t)(2LL)) | (b << (int32_t)(30LL))) - 13319LL) ^ ((b - h) - 17783LL))) - c) + e) & 0xffffffffLL);
        e = ((((((f + d) - e) + c) ^ (h - 14814LL)) ^ (((b >> (int32_t)(27LL)) | (b << (int32_t)(5LL))) + 24998LL)) & 0xffffffffLL);
        a = (((d + (((-f) - d) * 0x5d765e37LL)) + a) + c);
        c = (a & 0xffffffffLL);
        *out0 = (e | ((b ^ kTable[(int32_t)(((h & 255LL) + 210LL))]) << (int32_t)(32LL)));
        *out1 = (((h ^ ((c >> (int32_t)(4LL)) | (c << (int32_t)(28LL)))) & 0xffffffffLL) | ((a - e) << (int32_t)(32LL)));
}

static void mix_cc1160(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) + y);
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = (((b + c) ^ y) & 0xffffffffLL);
        c = ((c - b) & 0xffffffffLL);
        b = ((((d >> (int32_t)(16LL)) | (d << (int32_t)(16LL))) + ((c >> (int32_t)(23LL)) | (c << (int32_t)(9LL)))) ^ b);
        e = ((c >> (int32_t)(8LL)) | (c << (int32_t)(24LL)));
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((d + e) & 0xffffffffLL) | ((((b + d) + e) ^ c) << (int32_t)(32LL)));
}

static void mix_cc1290(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x >> (int32_t)(32LL));
        b = (y & 0xffffffffLL);
        c = ((b >> (int32_t)(5LL)) | (b << (int32_t)(27LL)));
        d = (y >> (int32_t)(32LL));
        e = (((y >> (int32_t)(57LL)) & 127LL) | (d << (int32_t)(7LL)));
        f = (a ^ x);
        g = ((((a - c) - e) * 909085917LL) ^ f);
        b = ((f + d) ^ b);
        a = (b ^ ((a - c) - e));
        c = (d - f);
        d = (c & 0xffffffffLL);
        e = ((d >> (int32_t)(5LL)) | (d << (int32_t)(27LL)));
        *out0 = (((g + a) & 0xffffffffLL) | (((((d - g) + a) + b) + e) << (int32_t)(32LL)));
        *out1 = ((((((-d) - a) + b) + e) & 0xffffffffLL) | (((c - (g * 2LL)) - a) << (int32_t)(32LL)));
}

static void mix_cc1384(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = (y & 0xffffffffLL);
        c = (((b + 8085LL) ^ ((((c >> (int32_t)(14LL)) | (c << (int32_t)(18LL))) - 2831LL) ^ (x >> (int32_t)(32LL)))) & 0xffffffffLL);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((((y - b) - c) & 0xffffffffLL) | ((b ^ ((c >> (int32_t)(30LL)) | (c << (int32_t)(2LL)))) << (int32_t)(32LL)));
}

static void mix_cc13c4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = ((x >> (int32_t)(32LL)) - y);
        c = (b & 0xffffffffLL);
        d = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        *out0 = (a | (c << (int32_t)(32LL)));
        *out1 = ((((((d >> (int32_t)(27LL)) | (d << (int32_t)(5LL))) + ((c >> (int32_t)(19LL)) | (c << (int32_t)(13LL)))) ^ y) & 0xffffffffLL) | ((b + d) << (int32_t)(32LL)));
}

static void mix_cc165c(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = ((y >> (int32_t)(32LL)) ^ a);
        c = ((b * 0x4f8d62d4LL) + y);
        d = (((x >> (int32_t)(32LL)) ^ y) & 0xffffffffLL);
        e = (((c + 0x5e6ea6c4LL) & 0xffffffffLL) ^ d);
        b = ((d * (-0x44ddcce4LL)) ^ b);
        c = (((b + 339250517LL) ^ c) & 0xffffffffLL);
        d = (e ^ c);
        b = (b - ((e >> (int32_t)(25LL)) | (e << (int32_t)(7LL))));
        c = ((c - kTable[(int32_t)(((b & 255LL) + 174LL))]) & 0xffffffffLL);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = (c | (((b - ((d >> (int32_t)(5LL)) | (d << (int32_t)(27LL)))) - ((c >> (int32_t)(15LL)) | (c << (int32_t)(17LL)))) << (int32_t)(32LL)));
}

static void mix_cc1acc(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = kTable[(int32_t)(((y & 255LL) + 253LL))];
        c = (x >> (int32_t)(32LL));
        d = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | ((b + c) << (int32_t)(32LL)));
        *out1 = (((y - (d * 0x492c0926LL)) & 0xffffffffLL) | (((d - b) - c) << (int32_t)(32LL)));
}

static void mix_cc1c40(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (kTable[(int32_t)(((y & 255LL) + 285LL))] + (x >> (int32_t)(32LL)));
        c = ((y >> (int32_t)(32LL)) ^ a);
        d = ((b - c) - y);
        b = (b & 0xffffffffLL);
        b = (((b >> (int32_t)(24LL)) | (b << (int32_t)(8LL))) + c);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((((c + y) - kTable[(int32_t)(((b & 255LL) + 306LL))]) & 0xffffffffLL) | ((b - kTable[(int32_t)(((d & 255LL) + 314LL))]) << (int32_t)(32LL)));
}

static void mix_cc1fa4(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        int64_t g = 0;
        a = (x & 0xffffffffLL);
        b = (kTable[(int32_t)(((y & 255LL) + 218LL))] ^ (x >> (int32_t)(32LL)));
        c = (b + ((y >> (int32_t)(32LL)) ^ a));
        d = (c + y);
        e = kTable[(int32_t)(((c & 255LL) + 366LL))];
        f = (d ^ e);
        d = (d ^ b);
        g = ((d - c) + f);
        b = (e ^ b);
        *out0 = (a | ((g + b) << (int32_t)(32LL)));
        *out1 = (((g ^ ((c - d) - b)) & 0xffffffffLL) | ((f + 59758798LL) << (int32_t)(32LL)));
}

static void mix_cc2530(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        int64_t f = 0;
        a = (x & 0xffffffffLL);
        b = (a ^ (y >> (int32_t)(32LL)));
        c = (kTable[(int32_t)(((b & 255LL) + 490LL))] + y);
        d = (c & 0xffffffffLL);
        d = ((d >> (int32_t)(18LL)) | (d << (int32_t)(14LL)));
        e = (x >> (int32_t)(32LL));
        f = ((((b - e) + y) + 0xa8c3ece9LL) & 0xffffffffLL);
        *out0 = (a | ((((d + e) - y) + 0x573c1317LL) << (int32_t)(32LL)));
        *out1 = (((c - ((f >> (int32_t)(26LL)) | (f << (int32_t)(6LL)))) & 0xffffffffLL) | ((f + (((b - f) + d) * 49389384LL)) << (int32_t)(32LL)));
}

static void mix_cc2b40(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        a = (x & 0xffffffffLL);
        b = (y ^ (x >> (int32_t)(32LL)));
        c = (a ^ (y >> (int32_t)(32LL)));
        d = (y - kTable[(int32_t)(((c & 255LL) + 20LL))]);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = ((d & 0xffffffffLL) | ((c ^ (d + b)) << (int32_t)(32LL)));
}

static void mix_cc2d70(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        a = (x & 0xffffffffLL);
        b = (y ^ (x >> (int32_t)(32LL)));
        c = ((y >> (int32_t)(32LL)) ^ a);
        *out0 = (a | (b << (int32_t)(32LL)));
        *out1 = (((y - kTable[(int32_t)(((c & 255LL) + 186LL))]) & 0xffffffffLL) | ((c ^ b) << (int32_t)(32LL)));
}

static void mix_cc3460(int64_t x, int64_t y, int64_t* out0, int64_t* out1) {
        int64_t a = 0;
        int64_t b = 0;
        int64_t c = 0;
        int64_t d = 0;
        int64_t e = 0;
        a = (x & 0xffffffffLL);
        b = (((y >> (int32_t)(32LL)) & 0xffffffffLL) ^ a);
        c = (y & 0xffffffffLL);
        d = (((x >> (int32_t)(32LL)) & 0xffffffffLL) ^ c);
        e = (b ^ d);
        b = ((b + 0x7ee7eb4eLL) ^ c);
        c = ((e + d) + b);
        d = (c & 0xffffffffLL);
        *out0 = (a | (d << (int32_t)(32LL)));
        *out1 = ((((b - ((e >> (int32_t)(3LL)) | (e << (int32_t)(29LL)))) - ((d >> (int32_t)(28LL)) | (d << (int32_t)(4LL)))) & 0xffffffffLL) | ((e ^ kTable[(int32_t)(((c & 255LL) + 317LL))]) << (int32_t)(32LL)));
}

std::pair<int64_t, int64_t> LeavesEvaluate(int slot, int64_t x, int64_t y) {
    int64_t leaf0 = 0, leaf1 = 0;
    int64_t* out0 = &leaf0;
    int64_t* out1 = &leaf1;
    switch (slot) {
    case 0: mix_cc0fc8(x, y, out0, out1); break;
    case 1: math_cc3304(x, y, out0, out1); break;
    case 3: math_cbf26c(x, y, out0, out1); break;
    case 4: mix_cbd8a8(x, y, out0, out1); break;
    case 5: math_cc20ec(x, y, out0, out1); break;
    case 6: math_cc2fb4(x, y, out0, out1); break;
    case 8: math_cbd5e8(x, y, out0, out1); break;
    case 9: math_cbee50(x, y, out0, out1); break;
    case 10: math_cc16f8(x, y, out0, out1); break;
    case 11: math_cbd384(x, y, out0, out1); break;
    case 12: math_cc209c(x, y, out0, out1); break;
    case 13: math_cbf59c(x, y, out0, out1); break;
    case 14: math_cbe664(x, y, out0, out1); break;
    case 15: math_cbdfd4(x, y, out0, out1); break;
    case 17: math_cbfce8(x, y, out0, out1); break;
    case 18: math_cbbee8(x, y, out0, out1); break;
    case 20: math_cbf7a8(x, y, out0, out1); break;
    case 21: math_cbf4c0(x, y, out0, out1); break;
    case 23: math_cbba78(x, y, out0, out1); break;
    case 24: math_cbe500(x, y, out0, out1); break;
    case 25: math_cbccd0(x, y, out0, out1); break;
    case 26: math_cbecc8(x, y, out0, out1); break;
    case 27: mix_cc0cc0(x, y, out0, out1); break;
    case 28: math_cbedf0(x, y, out0, out1); break;
    case 29: math_cbeff0(x, y, out0, out1); break;
    case 31: math_cc1478(x, y, out0, out1); break;
    case 32: math_cc21ac(x, y, out0, out1); break;
    case 33: math_cbbc28(x, y, out0, out1); break;
    case 37: math_cbc5b8(x, y, out0, out1); break;
    case 38: math_cbdbac(x, y, out0, out1); break;
    case 39: math_cbd550(x, y, out0, out1); break;
    case 40: math_cbe740(x, y, out0, out1); break;
    case 41: mix_cc1fa4(x, y, out0, out1); break;
    case 43: mix_cbd28c(x, y, out0, out1); break;
    case 44: math_cbcb28(x, y, out0, out1); break;
    case 45: math_cbd7a0(x, y, out0, out1); break;
    case 46: mix_cbff20(x, y, out0, out1); break;
    case 47: math_cc336c(x, y, out0, out1); break;
    case 48: math_cbdf98(x, y, out0, out1); break;
    case 49: math_cbd6d4(x, y, out0, out1); break;
    case 50: math_cbd860(x, y, out0, out1); break;
    case 52: math_cbe350(x, y, out0, out1); break;
    case 53: math_cc07e4(x, y, out0, out1); break;
    case 55: math_cbdd08(x, y, out0, out1); break;
    case 56: math_cc1b18(x, y, out0, out1); break;
    case 57: math_cbed80(x, y, out0, out1); break;
    case 60: mix_cbd25c(x, y, out0, out1); break;
    case 62: math_cbe14c(x, y, out0, out1); break;
    case 63: math_cc2470(x, y, out0, out1); break;
    case 64: math_cbe5b4(x, y, out0, out1); break;
    case 66: math_cc2a94(x, y, out0, out1); break;
    case 67: math_cbdcd4(x, y, out0, out1); break;
    case 68: math_cbc47c(x, y, out0, out1); break;
    case 69: mix_cbf548(x, y, out0, out1); break;
    case 70: math_cbd624(x, y, out0, out1); break;
    case 71: math_cbbfbc(x, y, out0, out1); break;
    case 72: math_cbd3dc(x, y, out0, out1); break;
    case 73: mix_cc09b4(x, y, out0, out1); break;
    case 74: math_cbf350(x, y, out0, out1); break;
    case 75: math_cbf21c(x, y, out0, out1); break;
    case 77: math_cc2ec4(x, y, out0, out1); break;
    case 79: math_cc04ac(x, y, out0, out1); break;
    case 80: math_cc02c0(x, y, out0, out1); break;
    case 81: mix_cbf8d0(x, y, out0, out1); break;
    case 82: math_cc13f8(x, y, out0, out1); break;
    case 83: math_cc3590(x, y, out0, out1); break;
    case 85: math_cbf828(x, y, out0, out1); break;
    case 86: mix_cc1c40(x, y, out0, out1); break;
    case 87: math_cbd144(x, y, out0, out1); break;
    case 89: math_cbf3d4(x, y, out0, out1); break;
    case 90: mix_cc3460(x, y, out0, out1); break;
    case 92: math_cbcabc(x, y, out0, out1); break;
    case 93: math_cc1ef8(x, y, out0, out1); break;
    case 94: math_cc2cb0(x, y, out0, out1); break;
    case 95: math_cc2020(x, y, out0, out1); break;
    case 96: math_cc2f30(x, y, out0, out1); break;
    case 98: math_cbc8ec(x, y, out0, out1); break;
    case 99: math_cbfe80(x, y, out0, out1); break;
    case 100: math_cc1e08(x, y, out0, out1); break;
    case 101: math_cc17b8(x, y, out0, out1); break;
    case 102: math_cc037c(x, y, out0, out1); break;
    case 103: math_cbe9e0(x, y, out0, out1); break;
    case 104: mix_cc2b40(x, y, out0, out1); break;
    case 105: math_cbde04(x, y, out0, out1); break;
    case 106: math_cc1bb0(x, y, out0, out1); break;
    case 107: math_cc1884(x, y, out0, out1); break;
    case 108: math_cc29d0(x, y, out0, out1); break;
    case 109: math_cbdab8(x, y, out0, out1); break;
    case 110: math_cbdc38(x, y, out0, out1); break;
    case 111: math_cc3064(x, y, out0, out1); break;
    case 114: math_cc2944(x, y, out0, out1); break;
    case 115: math_cc34d0(x, y, out0, out1); break;
    case 117: math_cbbdfc(x, y, out0, out1); break;
    case 118: mix_cbf990(x, y, out0, out1); break;
    case 119: math_cbd9fc(x, y, out0, out1); break;
    case 120: math_cbcfa4(x, y, out0, out1); break;
    case 123: math_cc0708(x, y, out0, out1); break;
    case 124: mix_cc2530(x, y, out0, out1); break;
    case 127: math_cbb9e0(x, y, out0, out1); break;
    case 128: mix_cc1160(x, y, out0, out1); break;
    case 129: mix_cbe4bc(x, y, out0, out1); break;
    case 132: math_cc11ac(x, y, out0, out1); break;
    case 134: math_cc2b80(x, y, out0, out1); break;
    case 137: math_cc2360(x, y, out0, out1); break;
    case 138: math_cbbaf0(x, y, out0, out1); break;
    case 139: math_cc12fc(x, y, out0, out1); break;
    case 140: mix_cbf6e8(x, y, out0, out1); break;
    case 145: math_cbcb64(x, y, out0, out1); break;
    case 147: math_cc31e8(x, y, out0, out1); break;
    case 148: mix_cc1080(x, y, out0, out1); break;
    case 152: math_cbd478(x, y, out0, out1); break;
    case 153: math_cc08f0(x, y, out0, out1); break;
    case 154: math_cbc218(x, y, out0, out1); break;
    case 156: math_cbf02c(x, y, out0, out1); break;
    case 158: math_cc03ec(x, y, out0, out1); break;
    case 162: math_cbd018(x, y, out0, out1); break;
    case 163: mix_cc06c0(x, y, out0, out1); break;
    case 164: math_cbfff4(x, y, out0, out1); break;
    case 165: math_cbd1fc(x, y, out0, out1); break;
    case 166: math_cbcba0(x, y, out0, out1); break;
    case 167: math_cc2290(x, y, out0, out1); break;
    case 168: mix_cc165c(x, y, out0, out1); break;
    case 170: math_cbc370(x, y, out0, out1); break;
    case 171: math_cbe988(x, y, out0, out1); break;
    case 173: math_cbbbc0(x, y, out0, out1); break;
    case 175: math_cbeb00(x, y, out0, out1); break;
    case 177: math_cc22e0(x, y, out0, out1); break;
    case 179: math_cbfb80(x, y, out0, out1); break;
    case 180: math_cc33dc(x, y, out0, out1); break;
    case 183: math_cc1a28(x, y, out0, out1); break;
    case 185: math_cbc810(x, y, out0, out1); break;
    case 187: math_cbced4(x, y, out0, out1); break;
    case 188: math_cc30fc(x, y, out0, out1); break;
    case 189: math_cbfd18(x, y, out0, out1); break;
    case 190: math_cbc7d4(x, y, out0, out1); break;
    case 191: math_cc2598(x, y, out0, out1); break;
    case 192: mix_cc0e54(x, y, out0, out1); break;
    case 193: math_cbddb0(x, y, out0, out1); break;
    case 195: math_cbebbc(x, y, out0, out1); break;
    case 197: mix_cc1290(x, y, out0, out1); break;
    case 198: math_cc2618(x, y, out0, out1); break;
    case 200: math_cbd744(x, y, out0, out1); break;
    case 201: math_cbf73c(x, y, out0, out1); break;
    case 202: math_cbc244(x, y, out0, out1); break;
    case 203: math_cbc700(x, y, out0, out1); break;
    case 204: math_cbd8e8(x, y, out0, out1); break;
    case 207: math_cbbd34(x, y, out0, out1); break;
    case 208: math_cbfa70(x, y, out0, out1); break;
    case 209: math_cbb870(x, y, out0, out1); break;
    case 211: mix_cbda60(x, y, out0, out1); break;
    case 212: math_cc1934(x, y, out0, out1); break;
    case 213: math_cbdf08(x, y, out0, out1); break;
    case 215: math_cc2db0(x, y, out0, out1); break;
    case 216: math_cbd434(x, y, out0, out1); break;
    case 218: math_cbf1e8(x, y, out0, out1); break;
    case 219: mix_cc0474(x, y, out0, out1); break;
    case 221: math_cbe07c(x, y, out0, out1); break;
    case 222: mix_cc13c4(x, y, out0, out1); break;
    case 223: math_cbd2dc(x, y, out0, out1); break;
    case 224: math_cc285c(x, y, out0, out1); break;
    case 227: math_cc0120(x, y, out0, out1); break;
    case 228: math_cbec38(x, y, out0, out1); break;
    case 230: math_cc0a70(x, y, out0, out1); break;
    case 231: mix_cc0d5c(x, y, out0, out1); break;
    case 232: math_cbfdc4(x, y, out0, out1); break;
    case 233: math_cbbd04(x, y, out0, out1); break;
    case 234: math_cbc670(x, y, out0, out1); break;
    case 236: math_cc0ae8(x, y, out0, out1); break;
    case 237: mix_cc0f34(x, y, out0, out1); break;
    case 238: math_cc2e10(x, y, out0, out1); break;
    case 239: mix_cc0df4(x, y, out0, out1); break;
    case 240: mix_cbefa8(x, y, out0, out1); break;
    case 241: math_cbb984(x, y, out0, out1); break;
    case 243: mix_cbc2e4(x, y, out0, out1); break;
    case 246: math_cbfa20(x, y, out0, out1); break;
    case 247: math_cbeab4(x, y, out0, out1); break;
    case 249: mix_cc1384(x, y, out0, out1); break;
    case 251: math_cbe218(x, y, out0, out1); break;
    case 253: math_cc0560(x, y, out0, out1); break;
    case 255: math_cc2c58(x, y, out0, out1); break;
    case 256: math_cbb8e4(x, y, out0, out1); break;
    case 257: math_cbcdc0(x, y, out0, out1); break;
    case 259: math_cc089c(x, y, out0, out1); break;
    case 260: mix_cbe3c4(x, y, out0, out1); break;
    case 261: math_cc0bac(x, y, out0, out1); break;
    case 262: mix_cc1010(x, y, out0, out1); break;
    case 264: math_cbef30(x, y, out0, out1); break;
    case 265: math_cbc748(x, y, out0, out1); break;
    case 268: math_cbe0fc(x, y, out0, out1); break;
    case 270: mix_cc1acc(x, y, out0, out1); break;
    case 271: math_cbd08c(x, y, out0, out1); break;
    case 272: math_cbfc90(x, y, out0, out1); break;
    case 273: mix_cbe484(x, y, out0, out1); break;
    case 274: mix_cc2d70(x, y, out0, out1); break;
    default:
        throw std::runtime_error("Missing leaf slot " + std::to_string(slot));
    }
    return std::make_pair(leaf0, leaf1);
}

}  // namespace playplay
