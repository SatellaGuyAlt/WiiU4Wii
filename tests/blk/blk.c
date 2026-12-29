// 64 KB blocks written and read back at every kind of buffer alignment: says which bytes differ.
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "../../source/starlet_io.h"
#include "../../source/mailbox.h"
#include "../../source/vm.h"
void cafe_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
unsigned g_latte_skip = 1;
int main(void) {
    SYS_STDIO_Report(true); VIDEO_Init(); static VmExtent ext[8] ATTRIBUTE_ALIGN(32);
    int n = mail_call(NULL, MB_MAP, 1, 0, 8, MEM_VIRTUAL_TO_PHYSICAL(ext)); DCInvalidateRange(ext, sizeof ext); if (n < 1) { printf("no swap file\n"); for (;;); }
    u8 *a = (u8 *)(((u32)SYS_GetArena2Lo() + 0xffff) & ~0xffff), *b = a + 0x40000; int bad = 0;
    for (int i = 0; i < 48; i++) {
        u32 oa = i * 0x320 & 0xfe0, ob = i * 0x5a0 & 0xfe0, sect = i % 3 == 2 ? 100 : 128, len = sect * 512; u32 *w = (u32 *)(a + oa), *r = (u32 *)(b + ob);
        for (u32 k = 0; k < len / 4; k++) w[k] = (i + 1) << 24 | k * 4; memset(r, 0xee, len); DCFlushRange(w, len); DCFlushRange(r, len);
        int e1 = mail_call(NULL, MB_WRITE, 1, ext[0].lba + i * 128, sect, MEM_VIRTUAL_TO_PHYSICAL(w)), e2 = mail_call(NULL, MB_READ, 1, ext[0].lba + i * 128, sect, MEM_VIRTUAL_TO_PHYSICAL(r)); DCInvalidateRange(r, len);
        for (u32 k = 0; k < len / 4; k++) if (w[k] != r[k]) { if (bad++ < 12) printf("block %d from %03x to %03x: byte %05x is %08x, not %08x (%d %d)\n", i, (unsigned)oa, (unsigned)ob, (unsigned)k * 4, (unsigned)r[k], (unsigned)w[k], e1, e2); break; }
    }
    static const int kb[] = { 4, 28, 64, 128, 256 };
    for (int j = 0; j < 5; j++) for (int wr = 0; wr < 2; wr++) {
        u64 t = gettime(); for (int i = 0; i < 24; i++) mail_call(NULL, wr ? MB_WRITE : MB_READ, 1, ext[0].lba + i * 512, kb[j] * 2, MEM_VIRTUAL_TO_PHYSICAL(a));
        u32 us = ticks_to_microsecs(gettime() - t) / 24; printf("block %s of %d KB: %u us, %u KB/s\n", wr ? "write" : "read", kb[j], (unsigned)us, (unsigned)(kb[j] * 1000000ull / us));
    }
    printf("block test: %d of 48 wrong: %s\n", bad, bad ? "FAIL" : "PASS"); for (;;) VIDEO_WaitVSync();
}
