// Disk self-test for the Starlet firmware: random writes and reads on the last
// 2 MB of each disk, every length and alignment, checked against a RAM copy.
// The original contents are put back. Build: make test-disk
#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ogc/lwp_watchdog.h>
#include "../../source/starlet_io.h"
#define N 4096
static u8 *old, *ref, *buf;
static u32 seed = 1; static u32 rnd(void) { seed = seed * 1664525 + 1013904223; return seed >> 8; }
static void test(const char *name, const DISC_INTERFACE *d, u32 sectors) {
    u32 base = sectors - N, bad = 0, err = 0; int ops = 300;
    for (u32 i = 0; i < N; i += 2048) if (!d->readSectors(base + i, 2048, old + i * 512)) { printf("%s: backup failed\n", name); return; }
    memcpy(ref, old, N * 512);
    for (int k = 0; k < ops; k++) {
        u32 n = 1 + (rnd() & 3 ? rnd() % 9 : rnd() % 300), at = rnd() % (N - n), off = rnd() & 1 ? 0 : rnd() & 31;
        u8 *b = buf + off;
        if (rnd() & 1) {
            for (u32 i = 0; i < n * 512; i += 4) { u32 v = rnd(); memcpy(b + i, &v, 4); }
            if (d->writeSectors(base + at, n, b)) memcpy(ref + at * 512, b, n * 512); else err++;
        } else { memset(b, 0xaa, n * 512); if (!d->readSectors(base + at, n, b)) err++; else if (memcmp(b, ref + at * 512, n * 512)) bad++; }
    }
    u64 t = gettime(); for (u32 i = 0; i < N; i += 2048) if (!d->readSectors(base + i, 2048, buf)) err++; else if (memcmp(buf, ref + i * 512, 2048 * 512)) bad++;
    u32 us = ticks_to_microsecs(gettime() - t);
    for (u32 i = 0; i < N; i += 2048) d->writeSectors(base + i, 2048, old + i * 512);
    printf("%s: %d ops, %u mismatches, %u errors, %u KB/s emulated: %s\n", name, ops, bad, err, (u32)(N * 500000ull / us), bad || err ? "FAIL" : "PASS");
}
int main(void) {
    SYS_STDIO_Report(true); VIDEO_Init();
    old = aligned_alloc(32, N * 512); ref = aligned_alloc(32, N * 512); buf = aligned_alloc(32, N * 512 + 32);
    Mail m; mail_call(&m, MB_INFO, 0, 0, 0, 0);
    printf("disk test: SD %u, USB %u sectors, bad request -> %d\n", m.arg[0], m.arg[1], mail_call(NULL, MB_READ, 0, m.arg[0], 1, 0x1000));
    printf("wild address -> %d\n", mail_call(NULL, MB_READ, 0, 0, 1, 0x13ff8000));
    if (m.arg[0]) test("SD", &g_disk_sd, m.arg[0]);
    if (m.arg[1]) test("USB", &g_disk_usb, m.arg[1]);
    printf("disk test done\n"); for (;;) VIDEO_WaitVSync();
}
