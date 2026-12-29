// Swap self-test: two threads read, write and check a window much larger than
// the memory behind it. Needs usb:/wiiu/swap.bin (tests make one).
#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <stdarg.h>
#include <ogc/lwp_watchdog.h>
#include "../../source/starlet_io.h"
#include "../../source/vm.h"
unsigned g_latte_skip = 1;                                // the drawing code is not part of this test
void cafe_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
static u32 npg; static u8 *gen; static volatile u32 bad, ops[2]; static volatile int stop;
static void fill(u32 pg, u32 g, u32 *w) {                  // kinds of page: zero, small ints, pointers, noise, text
    u32 s = pg * 2654435761u + g * 40503;
    #define R (s = s * 1664525 + 1013904223, s >> 8)
    switch (pg % 5) {
    case 0: for (int i = 0; i < 1024; i++) w[i] = g ? 0 : pg; break;
    case 1: for (int i = 0; i < 1024; i++) w[i] = (R & 127) << 16 | (R & 63); break;
    case 2: for (int i = 0; i < 1024; i++) w[i] = i & 3 ? 0x90000000 + (R & 0xfff) * 4 : g; break;
    case 3: for (int i = 0; i < 1024; i++) w[i] = R << 12 ^ R; break;
    default: for (int i = 0; i < 1024; i++) w[i] = "abcdefgh"[R & 7] * 0x01010101u + g; }
}
static void *worker(void *arg) {
    u32 me = (u32)arg, s = me * 77 + 5; static u32 tmp[2][1024];
    while (!stop) {
        u32 hot = (R & 3) != 0, pg = (hot ? R % 900 : R % npg) / 2 * 2 + me; if (pg >= npg) continue;
        u32 *w = (u32 *)(VM_BASE + pg * 4096);
        fill(pg, gen[pg], tmp[me]); if (gen[pg] && memcmp(w, tmp[me], 4096)) { if (!bad++) printf("page %u (kind %u) differs\n", pg, pg % 5); }
        if (!(R & 3) || !gen[pg]) { gen[pg] = gen[pg] == 255 ? 1 : gen[pg] + 1; fill(pg, gen[pg], w); }
        ops[me]++;
    }
    return NULL;
}
#ifndef DEV
#define DEV 1                                              // 1 USB, 0 SD, -1 none
#endif
#ifndef MB
#define MB 4096                                            // use only this much of the file: a small one forces compaction
#endif
int main(void) {
    SYS_STDIO_Report(true); VIDEO_Init(); static VmExtent ext[128] ATTRIBUTE_ALIGN(32);
    int n = DEV < 0 ? 0 : mail_call(NULL, MB_MAP, DEV, 0, 128, MEM_VIRTUAL_TO_PHYSICAL(ext)); DCInvalidateRange(ext, sizeof ext);
    printf("swap file: %d extents, first %u+%u\n", n, ext[0].lba, ext[0].count); if (n < 0) n = 0;
    for (u32 i = 0, left = MB * 2048u; i < (u32)n; i++) { if (ext[i].count > left) ext[i].count = left; left -= ext[i].count; if (!left) n = i + 1; }
    u32 lo = (u32)SYS_GetArena2Lo();
#define LOW 400000
#ifdef LOW
    static u8 low[LOW]; g_vm_low = low; g_vm_lowsize = LOW;
#endif
    u32 got = vm_init((void *)lo, 12 << 20, 96 << 20, DEV < 0 ? 0 : DEV, ext, n); printf("window %u MB\n", (unsigned)(got >> 20)); npg = got / 4096; gen = calloc(npg, 1);
    u64 t0 = gettime(); double f = 0.1; // a float held across faults must survive
    for (u32 i = 0; i < npg; i++) { gen[i] = 1; fill(i, 1, (u32 *)(VM_BASE + i * 4096)); f += 0.25; }
    printf("first pass over %u MB: %u ms\n", (unsigned)(got >> 20), (unsigned)ticks_to_millisecs(gettime() - t0));
    t0 = gettime(); volatile u32 *din = &g_vm.disk_in; u32 d0 = *din; static u32 chk[1024];              // in order, with a little work on each page
    for (u32 i = 0; i < npg; i++) { fill(i, 1, chk); if (memcmp((void *)(VM_BASE + i * 4096), chk, 4096)) bad++; }
    printf("in order over %u MB: %u ms, %u pages from disk\n", (unsigned)(got >> 20), (unsigned)ticks_to_millisecs(gettime() - t0), (unsigned)(*din - d0));
    lwp_t t[2]; for (int i = 0; i < 2; i++) LWP_CreateThread(&t[i], worker, (void *)i, NULL, 16384, 60);
    for (int s = 0; s < 60 * 12; s++) VIDEO_WaitVSync();
    stop = 1; for (int i = 0; i < 2; i++) LWP_JoinThread(t[i], NULL);
    static u32 tmp[1024]; for (u32 i = 0; i < npg; i++) { fill(i, gen[i], tmp); if (memcmp((void *)(VM_BASE + i * 4096), tmp, 4096)) bad++; f += 0.25; }
    if (f != 0.1 + npg * 0.5) bad++;
    VmStats *v = &g_vm;
    printf("faults %u soft %u | from pool %u disk %u fill %u | evict %u clean %u packed %u raw %u uniform %u | blocks out %u in %u compactions %u\n", v->faults, v->soft, v->pool_in, v->disk_in, v->zero, v->evict, v->clean, v->packed, v->raw, v->uniform, v->blk_out, v->blk_in, v->compact);
    printf("tables %u KB\n", v->tables * 4);
    printf("ratio %u%%, disk %u ms, pack %u us/page, unpack %u ms total\n", (unsigned)(v->out_bytes * 100 / v->in_bytes), (unsigned)ticks_to_millisecs(v->disk_ticks), (unsigned)(ticks_to_microsecs(v->pack_ticks) / (v->packed + v->raw)), (unsigned)ticks_to_millisecs(v->unpack_ticks));
    printf("swap test: %u+%u random operations, %u wrong: %s\n", ops[0], ops[1], bad, bad ? "FAIL" : "PASS");
    for (;;) VIDEO_WaitVSync();
}
