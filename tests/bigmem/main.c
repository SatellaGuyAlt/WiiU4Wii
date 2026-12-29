// Wii U test title: fills and checks more memory than a Wii has (88 MB).
#include <coreinit/screen.h>
#include <coreinit/time.h>
#include <coreinit/debug.h>
#include <coreinit/memdefaultheap.h>
#include <whb/proc.h>
#include <stdio.h>
#include <stdlib.h>
#define MAXMB 512
static unsigned *mb[MAXMB];
static unsigned val(unsigned m, unsigned i, unsigned g) { return i & 256 ? (m * 2654435761u + i * 40503u + g) * 1664525u >> (i & 7) : (m << 16) + (i >> 4) + g; }
static void put(unsigned m, unsigned g) { for (unsigned i = 0; i < 262144; i++) mb[m][i] = val(m, i, g); }
static unsigned check(unsigned m, unsigned g) { unsigned bad = 0; for (unsigned i = 0; i < 262144; i++) bad += mb[m][i] != val(m, i, g); return bad; }
int main(void) {
    WHBProcInit(); OSScreenInit();
    unsigned n0 = OSScreenGetBufferSizeEx(SCREEN_TV), n1 = OSScreenGetBufferSizeEx(SCREEN_DRC);
    char *buf = MEMAllocFromDefaultHeapEx(n0 + n1, 256);
    OSScreenSetBufferEx(SCREEN_TV, buf); OSScreenSetBufferEx(SCREEN_DRC, buf + n0);
    OSScreenEnableEx(SCREEN_TV, 1); OSScreenEnableEx(SCREEN_DRC, 1);
    unsigned n = 0, at = 0, pass = 0, bad = 0, ms[3] = { 0 }; OSTime t0 = OSGetTime(); char l[80];
    while (n < MAXMB && (mb[n] = malloc(1 << 20))) n++;       // as much as the system gives
    while (WHBProcIsRunning()) {
        for (int k = 0; k < 4 && pass < 3 && n; k++) {         // fill, check + rewrite, check
            if (pass) bad += check(at, pass - 1);
            if (pass < 2) put(at, pass);
            if (++at == n) { ms[pass] = OSTicksToMilliseconds(OSGetTime() - t0); t0 = OSGetTime(); at = 0; if (++pass == 3) OSReport("BIGMEM %u MB, wrong words %u, passes %u/%u/%u ms: %s\n", n, bad, ms[0], ms[1], ms[2], bad ? "FAIL" : "PASS"); }
        }
        for (int s = 0; s < 2; s++) {
            OSScreenClearBufferEx(s, 0x10203000);
            snprintf(l, sizeof l, "malloc() gave this title %u MB", n); OSScreenPutFontEx(s, 2, 2, l);
            snprintf(l, sizeof l, "pass %u of 3, %u MB, wrong words: %u", pass < 3 ? pass + 1 : 3, pass < 3 ? at : n, bad); OSScreenPutFontEx(s, 2, 4, l);
            snprintf(l, sizeof l, "result: %s", pass < 3 ? "-" : bad ? "FAIL" : "PASS"); OSScreenPutFontEx(s, 2, 6, l);
            OSScreenFlipBuffersEx(s);
        }
    }
    OSScreenShutdown(); WHBProcShutdown(); return 0;
}
