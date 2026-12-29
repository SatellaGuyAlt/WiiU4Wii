#include "cpage.h"
#ifndef __PPC__                                    // the console uses cpage_ppc.S, which does the same
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
typedef u32 __attribute__((aligned(1), may_alias)) w32; typedef u16 __attribute__((aligned(1), may_alias)) w16;
#define R32(p) (*(const w32 *)(p))
#define R16(p) (*(const w16 *)(p))
#define W32(p, v) (*(w32 *)(p) = (v))
#define W16(p, v) (*(w16 *)(p) = (v))
#else                                              // only for tests on a PC
#define R16(p) ((u32)((const u8 *)(p))[0] << 8 | ((const u8 *)(p))[1])
#define R32(p) (R16(p) << 16 | R16((const u8 *)(p) + 2))
#define W16(p, v) (((u8 *)(p))[0] = (v) >> 8, ((u8 *)(p))[1] = (v))
#define W32(p, v) (W16(p, (v) >> 16), W16((u8 *)(p) + 2, v))
#endif
#ifndef HASH
#define HASH(w) ((w) * 2654435761u >> 22)
#endif
#ifndef SLACK
#define SLACK 60
#endif
uint32_t cpage_pack(const void *page, void *dst, uint32_t limit, uint16_t *hash) {
    const u8 *const in = page, *p = in, *const end = in + CPAGE_SIZE;
    u8 *o = (u8 *)dst + 4, *fp = dst, *const stop = (u8 *)dst + limit; const u8 *const slack = (u8 *)dst + SLACK;
    u32 flags = 1, prev = 0, ld = 4;                                // a 1 above the tags so far
    const u32 k80 = 0x00800000, k100 = 0x01000000;
    for (int i = 0; i < 1024; i++) hash[i] = 0;
    while (p < end) {
        u32 x = R32(p), t;
        u32 h = HASH(x); const u8 *q = in + hash[h]; hash[h] = p - in;
        if (R32(q) == x && q < p) {
            const u8 *b = p + 4, *r = p - ld; u32 d = p - q; q += 4;
            if (R32(r) == x && !(p + 16 <= end && R32(r + 4) == R32(p + 4) && R32(r + 8) == R32(p + 8) && R32(r + 12) == R32(p + 12))) { t = 15; goto word; }
            while (b < end && R32(q) == R32(b)) b += 4, q += 4;
            u32 n = (b - p) >> 2;
            if (n > 1 || (x + 0x80 >= 0x100 && (x << 16 || x + k80 >= k100))) {   // else it is one byte as it is
                p = b; prev = R32(b - 4); ld = d;
                if (n < 64) { W16(o, (n - 1) << 10 | d >> 2); o += 2; } else { W16(o, 63 << 10 | d >> 2); W16(o + 2, n - 64); o += 4; }
                t = 11; goto tag;
            }
        }
        // High half to o, low half after it; both are found by arithmetic on whole words.
        u32 ph = prev & 0xffff0000, l = x & 0xffff;
        if ((x + k80 >= k100 && x - ph + k80 >= k100)) {                  // R?
            u32 e = l - (prev & 0xffff) + 0x80;
            if ((l && ((l + 0x80) & 0xffff) >= 0x100 && (e & 0xffff) >= 0x100)) { W32(o, x); o += 4; t = 0; }
            else { W16(o, x >> 16); if (!l) { o += 2; t = 3; } else if (((l + 0x80) & 0xffff) < 0x100) { o[2] = l; o += 3; t = 1; } else { o[2] = e - 0x80; o += 3; t = 2; } }
        } else {
            u32 e = l - (prev & 0xffff) + 0x80;
            if (!(x >> 16)) t = 12; else if (x + k80 < k100) { *o++ = x >> 16; t = 4; } else { *o++ = (x - ph) >> 16; t = 8; }
            if (((l + 0x80) & 0xffff) < 0x100) { if (!l && t == 4) t = 7; else { *o++ = l; t += 1; } }
            else if ((e & 0xffff) < 0x100) { *o++ = e - 0x80; t += 2; }
            else { W16(o, l); o += 2; }
        }
    word:
        prev = x; p += 4;
    tag:
        u32 full = flags >> 28; flags = flags << 4 | t;
        if (full) {
            W32(fp, flags); fp = o; o += 4; flags = 1;
            if (o > slack + (p - in) - ((p - in) >> 4)) return 0;            // no gain so far: give the page up early
        }
    }
    W16(o, 0); o += 2; { u32 full = flags >> 28; flags = flags << 4 | 11; if (!full) { while (!(flags >> 28)) flags <<= 4; flags <<= 4; } }
    W32(fp, flags);
    return o >= stop ? 0 : o - (u8 *)dst;
}

void *cpage_unpack(const void *src, void *page) {
    const u8 *s = src; u8 *d = page; u32 prev = 0, ld = 4;
    for (;;) for (u32 f = R32(s), k = (s += 4, 0); k < 8; k++, f <<= 4) {
        u32 t = f >> 28, hc, lc, h, l;
        if (t == 11) {
            u32 m = R16(s), n = (m >> 10) + 1, o = (m & 1023) * 4; s += 2; if (!o) return d; ld = o;
            if (n == 64) n += R16(s), s += 2;
            while (n--) { prev = R32(d - o); W32(d, prev); d += 4; }
            continue;
        }
        if (t == 15) { prev = R32(d - ld); W32(d, prev); d += 4; continue; }
        hc = t >> 2; lc = t & 3;
        #define HALF(c, p) ((c) == 0 ? (s += 2, R16(s - 2)) : (c) == 1 ? (u32)(int8_t)*s++ : (c) == 2 ? (p) + (int8_t)*s++ : 0)
        h = HALF(hc, prev >> 16); l = HALF(lc, prev); prev = h << 16 | (l & 0xffff); W32(d, prev); d += 4;
    }
}
#endif
