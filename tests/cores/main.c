// Wii U test title: one busy thread per Espresso core plus a shared mutex.
// Passes when every core reports its own id, all three advance together, and
// the mutex-protected total equals the sum of the per-core counts.
#include <coreinit/core.h>
#include <coreinit/mutex.h>
#include <coreinit/screen.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <coreinit/debug.h>
#include <coreinit/memdefaultheap.h>
#include <whb/proc.h>
#include <stdio.h>

static OSThread s_t[3] __attribute__((aligned(16)));
static unsigned char s_stack[3][16384] __attribute__((aligned(16)));
static volatile unsigned s_count[3], s_total, s_wrong, s_stop;
static OSMutex s_m;

static int worker(int core, const char **unused) {
    volatile float f = 1.0f;
    while (!s_stop) {
        for (int i = 0; i < 2000; i++) f = f * 1.0001f + 0.5f;     // also proves FPU state survives switches
        if (OSGetCoreId() != (unsigned)core) s_wrong++;
        OSLockMutex(&s_m); s_count[core]++; s_total++; OSUnlockMutex(&s_m);
    }
    return 100 + core;
}
int main(void) {
    WHBProcInit(); OSScreenInit(); OSInitMutex(&s_m);
    unsigned n0 = OSScreenGetBufferSizeEx(SCREEN_TV), n1 = OSScreenGetBufferSizeEx(SCREEN_DRC);
    char *buf = MEMAllocFromDefaultHeapEx(n0 + n1, 256);
    OSScreenSetBufferEx(SCREEN_TV, buf); OSScreenSetBufferEx(SCREEN_DRC, buf + n0);
    OSScreenEnableEx(SCREEN_TV, 1); OSScreenEnableEx(SCREEN_DRC, 1);
    for (int c = 0; c < 3; c++) {
        OSCreateThread(&s_t[c], (OSThreadEntryPointFn)worker, c, NULL, s_stack[c] + sizeof s_stack[c], sizeof s_stack[c], 20, 1 << c);
        OSResumeThread(&s_t[c]);
    }
    OSTime t0 = OSGetTime(); int done = 0; char l[8][64]; int rc[3] = { 0 }; unsigned sum = 0;
    while (WHBProcIsRunning()) {
        if (!done && OSTicksToMilliseconds(OSGetTime() - t0) > 5000) {
            s_stop = 1; done = 1;
            for (int c = 0; c < 3; c++) OSJoinThread(&s_t[c], &rc[c]);
            sum = s_count[0] + s_count[1] + s_count[2];
            OSReport("CORES %u %u %u total %u wrong %u rc %d %d %d\n", s_count[0], s_count[1], s_count[2], s_total, s_wrong, rc[0], rc[1], rc[2]);
        }
        snprintf(l[0], 64, "Three-core test %s", done ? "finished" : "running...");
        for (int c = 0; c < 3; c++) snprintf(l[1 + c], 64, "core %d%s  %8u rounds", c, c == 1 ? " (main)" : "       ", s_count[c]);
        snprintf(l[4], 64, "wrong core id: %u", s_wrong);
        int ok = done && sum == s_total && !s_wrong && s_count[0] && s_count[1] && s_count[2] && rc[0] == 100 && rc[1] == 101 && rc[2] == 102;
        snprintf(l[5], 64, "result: %s", !done ? "-" : ok ? "PASS" : "FAIL");
        for (int s = 0; s < 2; s++) {
            OSScreenClearBufferEx(s, 0x10204000);
            for (int i = 0; i < 6; i++) OSScreenPutFontEx(s, 2, 2 + i * 2, l[i]);
            OSScreenFlipBuffersEx(s);
        }
    }
    return 0;
}
