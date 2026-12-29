// USB 2.0 mass storage on the Hollywood EHCI controller.
// Registers and descriptors are big-endian here, so plain words work. Only the
// asynchronous schedule is used: three queue heads (control, bulk in, bulk
// out) stay linked for good, and work is added through each queue's inactive
// "dummy" descriptor, which is safe against whatever the controller cached.
#include "hw.h"

#define EHCI 0x0d040000
#define OP   (EHCI + 0x10)
enum { CMD = OP, STS = OP + 4, INTR = OP + 8, ASYNC = OP + 0x18, CONF = OP + 0x40, PORT = OP + 0x44 };

typedef volatile struct { u32 next, alt, tok, buf[5]; } Qtd;                    // 32 bytes
typedef volatile struct { u32 link, ep, cap, cur; u32 next, alt, tok, buf[5]; u32 pad[4]; } Qh;  // 64 bytes
#define NTD 8
typedef volatile struct {
    Qh qh[3]; u32 pad[16];
    Qtd td[3][NTD];
    u8 setup[32], cbw[32], csw[32], small[512];
} Shared;
#define S ((Shared *)DMA_BASE)
#define BOUNCE (DMA_BASE + 0x1000)
#define BOUNCE_SIZE 0x7000
_Static_assert(sizeof(Shared) <= 0x1000, "descriptor area");
enum { CTL, IN, OUT };
enum { PID_OUT, PID_IN, PID_SETUP };
enum { ACTIVE = 0x80, HALTED = 0x40 };

Disk g_usb;
static u8 s_head[3], s_tag; static bool s_present;

static void enqueue(int q, int pid, u32 buf, u32 len, int toggle) {
    int i = s_head[q], n = (i + 1) % NTD;
    Qtd *d = &S->td[q][i], *e = &S->td[q][n];
    e->next = 1; e->alt = 1; e->tok = 0;                   // the new dummy
    d->buf[0] = buf;
    for (int k = 1; k < 5; k++) d->buf[k] = (buf & ~0xfff) + k * 0x1000;
    d->next = (u32)e; d->alt = 1;
    _drain();
    d->tok = (u32)toggle << 31 | len << 16 | 3 << 10 | pid << 8 | ACTIVE;   // hand over last
    _drain();
    s_head[q] = n;
}
static void requeue(int q) {                               // restart a halted queue at its dummy
    Qh *h = &S->qh[q];
    h->next = (u32)&S->td[q][s_head[q]]; h->alt = 1; _drain(); h->tok = 0; _drain();
}
// Waits for the descriptor issued at index i. Returns bytes left, or -1.
static int finish(int q, int i, u32 ms) {
    Qtd *d = &S->td[q][i];
    for (u32 t = ticks(); d->tok & ACTIVE;)
        if (ticks() - t > ms * MS || S->qh[q].tok & HALTED) {
            if (!(d->tok & ACTIVE)) break;
            // Unanswered: stop the schedule before touching the queue.
            write32(CMD, read32(CMD) & ~0x20); for (u32 w = ticks(); read32(STS) & 0x8000 && ticks() - w < 50 * MS;);
            for (int k = 0; k < NTD; k++) S->td[q][k].tok = 0;
            requeue(q); write32(CMD, read32(CMD) | 0x20);
            return -1;
        }
    if (d->tok & HALTED) { requeue(q); return -1; }
    return d->tok >> 16 & 0x7fff;
}
static int control(u8 type, u8 req, u16 val, u16 idx, u16 len) {
    volatile u32 *w = (u32 *)S->setup;                     // wire order is little-endian
    w[0] = type << 24 | req << 16 | (val & 0xff) << 8 | val >> 8;
    w[1] = (u32)(idx & 0xff) << 24 | (u32)(idx >> 8) << 16 | (len & 0xff) << 8 | len >> 8;
    int last, r;
    bool in = type & 0x80;
    int a = s_head[CTL];
    enqueue(CTL, PID_SETUP, (u32)S->setup, 8, 0);
    if (finish(CTL, a, 500) < 0) return -1;
    int got = 0;
    if (len) { a = s_head[CTL]; enqueue(CTL, in ? PID_IN : PID_OUT, (u32)S->small, len, 1); r = finish(CTL, a, 500); if (r < 0) return -1; got = len - r; }
    last = s_head[CTL];
    enqueue(CTL, in && len ? PID_OUT : PID_IN, 0, 0, 1);
    return finish(CTL, last, 500) < 0 ? -1 : got;
}
static void set_qh(int q, u32 addr, u32 ep, u32 mps) {
    S->qh[q].ep = mps << 16 | (q == CTL ? 1 << 15 | 1 << 14 : 0) | 2 << 12 | ep << 8 | addr;   // high speed; control uses qTD toggles
}
static bool clear_halt(int q) {
    u32 ep = S->qh[q].ep >> 8 & 15;
    requeue(q);                                            // also zeroes our toggle
    return control(2, 1, 0, ep | (q == IN ? 0x80 : 0), 0) >= 0;
}
// Up to 64 KB, any alignment: a descriptor covers five 4 KB pages, and seven can wait.
static int bulk(int q, u32 buf, u32 len, u32 ms) {
    int first = s_head[q], n = 0; u32 done = 0;
    while (done < len) {
        u32 k = len - done, room = 0x5000 - ((buf + done) & 0xfff);
        if (k > room) k = room & ~511;
        enqueue(q, q == IN ? PID_IN : PID_OUT, buf + done, k, 0); done += k; n++;
    }
    int left = 0;
    for (int i = 0; i < n; i++) { int r = finish(q, (first + i) % NTD, ms); if (r < 0) return -1; left += r; }
    return len - left;
}
static void bot_reset(void) { control(0x21, 0xff, 0, 0, 0); clear_halt(IN); clear_halt(OUT); }

// One SCSI command, bulk-only transport. Returns the CSW status, or -1.
static int scsi(const u8 *cdb, int clen, u32 buf, u32 len, bool in) {
    volatile u8 *c = S->cbw; u32 tag = ++s_tag;
    memset((void *)c, 0, 31);
    c[0] = 'U'; c[1] = 'S'; c[2] = 'B'; c[3] = 'C'; c[4] = tag;
    for (int i = 0; i < 4; i++) c[8 + i] = len >> 8 * i;
    c[12] = in ? 0x80 : 0; c[14] = clen;
    for (int i = 0; i < clen; i++) c[15 + i] = cdb[i];
    if (bulk(OUT, (u32)c, 31, 1000) < 0) { bot_reset(); return -1; }
    if (len && bulk(in ? IN : OUT, buf, len, 5000) < 0) clear_halt(in ? IN : OUT);
    int r = bulk(IN, (u32)S->csw, 13, 5000);
    if (r < 0) { clear_halt(IN); r = bulk(IN, (u32)S->csw, 13, 5000); }
    volatile u8 *w = S->csw;
    if (r != 13 || w[0] != 'U' || w[1] != 'S' || w[2] != 'B' || w[3] != 'S' || w[4] != (u8)tag || w[12] > 1) { bot_reset(); return -1; }
    return w[12];
}
static void sense(void) { u8 c[6] = { 3, 0, 0, 0, 18, 0 }; scsi(c, 6, (u32)S->small, 18, true); }

static int transfer(u32 lba, u32 n, u32 phys, bool in) {
    if (!s_present) return -19;
    while (n) {
        // The bounce buffer sits in MEM2: Hollywood's USB DMA to MEM1 is not
        // relied upon, and MEM2 buffers are used directly.
        bool bounce = phys < 0x10000000;
        u32 k = bounce ? BOUNCE_SIZE / 512 : 128; if (k > n) k = n;     // a swap block is one command
        u32 at = bounce ? BOUNCE : phys, len = k * 512; int r = -1;
        if (bounce && !in) { dc_invalidaterange((void *)phys, len); memcpy32((void *)BOUNCE, (void *)phys, len); }
        for (int try = 0; try < 4 && r; try++) {
            u8 c[10] = { in ? 0x28 : 0x2a, 0, lba >> 24, lba >> 16, lba >> 8, lba, 0, k >> 8, k, 0 };
            r = scsi(c, 10, at, len, in);
            if (r) { con_printf("usb: %s %u+%u -> %d, retry %d\n", in ? "read" : "write", lba, k, r, try); if (r > 0) sense(); }
        }
        if (r) return -5;
        if (bounce && in) { memcpy32((void *)phys, (void *)BOUNCE, len); dc_flushrange((void *)phys, len); }
        lba += k; n -= k; phys += len;
    }
    return 0;
}
static int usb_read(u32 l, u32 n, u32 p)  { return transfer(l, n, p, true); }
static int usb_write(u32 l, u32 n, u32 p) { return transfer(l, n, p, false); }

static bool enumerate(void) {
    volatile u8 *b = S->small;
    set_qh(CTL, 0, 0, 64);
    if (control(0x80, 6, 0x100, 0, 18) != 18) return false;
    set_qh(CTL, 0, 0, b[7]);
    if (control(0, 5, 1, 0, 0) < 0) return false;
    udelay(3000);
    set_qh(CTL, 1, 0, b[7]);
    int len = control(0x80, 6, 0x200, 0, 255); if (len < 9) return false;
    u8 conf = b[5]; int in = 0, out = 0, imps = 0, omps = 0; bool mass = false;
    for (int i = 0; i + 1 < len && b[i]; i += b[i]) {
        if (b[i + 1] == 4) { if (in && out) break; mass = b[i + 5] == 8 && b[i + 6] == 6 && b[i + 7] == 0x50; in = out = 0; }
        if (b[i + 1] == 5 && mass && (b[i + 3] & 3) == 2) {
            int m = b[i + 4] | (b[i + 5] & 7) << 8;
            if (b[i + 2] & 0x80) in = b[i + 2] & 15, imps = m; else out = b[i + 2], omps = m;
        }
    }
    if (!in || !out || control(0, 9, conf, 0, 0) < 0) { con_printf("usb: not a disk\n"); return false; }
    set_qh(IN, 1, in, imps); set_qh(OUT, 1, out, omps); requeue(IN); requeue(OUT);
    s_present = true;
    u8 tur[6] = { 0 }, cap[10] = { 0x25 };
    int r = -1; for (int i = 0; i < 100 && r; i++) { r = scsi(tur, 6, 0, 0, true); if (r) { sense(); udelay(50000); } }
    if (r || scsi(cap, 10, (u32)b, 8, true)) return s_present = false;
    volatile u32 *w = (u32 *)b;
    if (w[1] != 512) { con_printf("usb: %u-byte sectors not supported\n", w[1]); return s_present = false; }
    g_usb.sectors = w[0] + 1;
    con_printf("usb: %u MB disk\n", g_usb.sectors >> 11);
    return true;
}
bool usb_init(void) {
    g_usb = (Disk){ "usb", 0, usb_read, usb_write }; s_present = false;
    write32(CMD, read32(CMD) & ~1); for (u32 t = ticks(); !(read32(STS) & 0x1000);) if (ticks() - t > 50 * MS) return false;
    write32(CMD, 2); for (u32 t = ticks(); read32(CMD) & 2;) if (ticks() - t > 250 * MS) return false;
    memset((void *)DMA_BASE, 0, sizeof(Shared));
    for (int q = 0; q < 3; q++) {
        Qh *h = &S->qh[q];
        for (int i = 0; i < NTD; i++) { S->td[q][i].next = 1; S->td[q][i].alt = 1; }
        s_head[q] = 0; set_qh(q, 0, 0, 64);
        if (q == CTL) h->ep |= 1 << 15;
        h->link = (u32)&S->qh[(q + 1) % 3] | 2; h->cap = 1 << 30; h->next = (u32)&S->td[q][0]; h->alt = 1; h->tok = 0;
    }
    _drain();
    write32(INTR, 0); write32(ASYNC, (u32)&S->qh[CTL]); write32(OP + 0x10, 0);
    write32(CMD, 8 << 16 | 1); write32(CONF, 1); udelay(5000);
    write32(CMD, read32(CMD) | 0x20);
    int ports = read32(EHCI + 4) & 15;
    for (int p = 0; p < ports; p++) write32(PORT + p * 4, 0x1000);
    udelay(100000);
    for (int p = 0; p < ports; p++) {
        u32 r = PORT + p * 4, v = read32(r);
        if (!(v & 1)) continue;
        if ((v >> 10 & 3) == 1) { write32(r, 0x2000); continue; }      // low speed: not ours
        write32(r, 0x1100); udelay(55000); write32(r, 0x1000); udelay(12000);
        if (!(read32(r) & 4)) { con_printf("usb: port %d is not high speed\n", p); write32(r, 0x2000); continue; }
        if (enumerate()) return true;
    }
    con_printf("usb: no disk\n");
    return false;
}
