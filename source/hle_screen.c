// OSScreen: the guest plots pixels one call at a time, so the buffers it hands
// us are used directly as tiled RGB565 GX textures at half resolution, and
// text is kept as a list and drawn by GX on top.
#include "cafe.h"
#include <coreinit/screen.h>
#include <ogc/cache.h>
extern void *g_guest_heaps[3];
#define NTEXT 40
typedef struct { u16 *px; int nt; struct { u16 x, y; char s[128]; } t[NTEXT]; } Buf;
typedef struct { u32 w, h; Buf b[2]; int back; bool en; } Scr;       // w,h = stored size
static Scr s_s[2] = { { .w = 640, .h = 360 }, { .w = 428, .h = 240 } };
#define BYTES(s) ((s)->w * (s)->h * 2)

static void OSScreenInit_(void) {}
static uint32_t OSScreenGetBufferSizeEx_(OSScreenID i) { return ((BYTES(&s_s[i & 1]) + 255) & ~255) * 2; }
static void OSScreenSetBufferEx_(OSScreenID i, void *p) {
    Scr *s = &s_s[i & 1]; u32 a = ((u32)p + 31) & ~31;
    if (a < 0x80000000u) {                          // e.g. a failed MEM1 allocation the title did not check
        static void *own[2];
        LOG("OSScreen buffer %p is not RAM, substituting one", p);
        if (!own[i & 1]) {
            void *(*frm)(void *, u32, int) = hle_find("MEMAllocFromFrmHeapEx");
            if (!(own[i & 1] = frm(g_guest_heaps[0], BYTES(s) * 2, 32))) own[i & 1] = xheap_alloc(g_guest_heaps[2], BYTES(s) * 2, 32);
        }
        if (!(a = (u32)own[i & 1])) return;
    }
    s->b[0].px = (u16 *)a; s->b[1].px = (u16 *)(a + BYTES(s)); s->back = 0;
    memset((void *)a, 0, BYTES(s) * 2);
}
static void OSScreenEnableEx_(OSScreenID i, BOOL e) { s_s[i & 1].en = e; }
static u16 conv(u32 c) { return (c >> 16 & 0xf800) | (c >> 13 & 0x07e0) | (c >> 11 & 0x001f); }
static void OSScreenClearBufferEx_(OSScreenID i, uint32_t c) {
    Scr *s = &s_s[i & 1]; Buf *b = &s->b[s->back]; b->nt = 0;
    if (!b->px) return;
    u32 v = conv(c) * 0x10001u, *p = (u32 *)b->px;
    for (u32 n = BYTES(s) / 4; n; n--) *p++ = v;
}
static void OSScreenPutPixelEx_(OSScreenID i, uint32_t x, uint32_t y, uint32_t c) {
    Scr *s = &s_s[i & 1]; x >>= 1; y >>= 1;
    u16 *p = s->b[s->back].px;
    if (x < s->w && y < s->h && p) p[(y & ~3) * s->w + (x & ~3) * 4 + (y & 3) * 4 + (x & 3)] = conv(c);
}
static void OSScreenPutFontEx_(OSScreenID i, uint32_t col, uint32_t row, const char *str) {
    Scr *s = &s_s[i & 1]; Buf *b = &s->b[s->back];
    if (b->nt == NTEXT) return;
    int k = b->nt++;
    b->t[k].x = 50 + col * 12; b->t[k].y = 32 + row * 24; snprintf(b->t[k].s, sizeof b->t[k].s, "%s", str);
}
static void OSScreenFlipBuffersEx_(OSScreenID i) {
    Scr *s = &s_s[i & 1]; Buf *b = &s->b[s->back];
    s->back ^= 1;
    if ((i & 1) != g_show_drc || !b->px) return;
    DCFlushRange(b->px, BYTES(s));
    float w = s->w * 2, h = s->h * 2;
    gfx_begin2d(w, h);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
    gfx_tex2d(b->px, s->w, s->h, GX_TF_RGB565, w, h);
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
    for (int k = 0; k < b->nt; k++) gfx_text(b->t[k].x, b->t[k].y, 12, 24, 0xffffffff, b->t[k].s);
    video_present(true);
    static u64 t0; static u32 n; u64 now = PPCGetTickCount(); n++;
    if (!t0) t0 = now;
    if (now - t0 >= PPCMsToTicks(5000)) { LOG("OSScreen: %u.%u fps", (unsigned)(n / 5), (unsigned)(n * 2 % 10)); t0 = now; n = 0; }
}
#define U(n) { #n, (void *)n##_ }
const HleSym sym_screen[] = { U(OSScreenInit), { "OSScreenShutdown", (void *)OSScreenInit_ }, U(OSScreenGetBufferSizeEx), U(OSScreenSetBufferEx), U(OSScreenEnableEx),
    U(OSScreenClearBufferEx), U(OSScreenPutPixelEx), U(OSScreenPutFontEx), U(OSScreenFlipBuffersEx), { NULL, NULL } };
