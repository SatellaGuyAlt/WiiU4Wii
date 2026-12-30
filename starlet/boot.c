// Finds /bootmii/ppcboot.elf on a FAT16/FAT32 volume, loads it, starts Broadway.
#include "hw.h"
#include "elf.h"

static u8 s_sec[512], s_fat[512];
static u32 s_fatlba, s_data, s_root, s_rootc, s_rootn, s_spc, s_fatsec; static bool s_32;
static Disk *D;
#define LE16(p) ((p)[0] | (p)[1] << 8)
#define LE32(p) (LE16(p) | (u32)LE16((p) + 2) << 16)

static bool sector(u32 lba, u8 *b) {                    // by way of the DMA area, which every bus master can reach
    if (D->read(lba, 1, DMA_BASE + 0x1000)) return false;
    memcpy(b, (void *)(DMA_BASE + 0x1000), 512); return true;
}
static u32 next(u32 c) {
    u32 o = c * (s_32 ? 4 : 2), l = s_fatlba + o / 512;
    if (l != s_fatsec) { if (!sector(l, s_fat)) return 0xfffffff; s_fatsec = l; }
    u8 *p = s_fat + o % 512; u32 n = s_32 ? LE32(p) & 0xfffffff : (u32)LE16(p);
    return n >= (s_32 ? 0xffffff8u : 0xfff8u) ? 0 : n;
}
static bool mount(void) {
    u32 base = 0; s_fatsec = 0;
    if (!sector(0, s_sec) || s_sec[510] != 0x55) return false;
    if (memcmp(s_sec + 54, "FAT", 3) && memcmp(s_sec + 82, "FAT", 3)) { base = LE32(s_sec + 454); if (!sector(base, s_sec) || s_sec[510] != 0x55) return false; }
    if (LE16(s_sec + 11) != 512 || !(s_spc = s_sec[13])) return false;
    u32 fs = LE16(s_sec + 22); s_32 = !fs; if (s_32) fs = LE32(s_sec + 36); s_rootc = LE32(s_sec + 44);
    s_rootn = LE16(s_sec + 17) / 16;
    s_fatlba = base + LE16(s_sec + 14); s_root = s_fatlba + fs * s_sec[16]; s_data = s_root + s_rootn;
    return true;
}
static bool find(u32 dir, const char *name, u32 *clus, u32 *size) {   // dir 0 = root
    if (!dir && s_32) dir = s_rootc;
    for (u32 c = dir;; ) {
        u32 l = c ? s_data + (c - 2) * s_spc : s_root, n = c ? s_spc : s_rootn;
        for (u32 i = 0; i < n; i++) {
            if (!sector(l + i, s_sec)) return false;
            for (u8 *e = s_sec; e < s_sec + 512; e += 32) {
                if (!e[0]) return false;
                if (e[11] & 8 || memcmp(e, name, 11)) continue;
                *clus = (u32)LE16(e + 20) << 16 | LE16(e + 26); *size = LE32(e + 28); return true;
            }
        }
        if (!c || !(c = next(c))) return false;
    }
}
// Reads [off, off+len) of a file to physical memory, merging adjacent clusters.
static bool load(u32 c, u32 off, u32 len, u32 dst) {
    u32 cb = s_spc * 512;
    for (; off >= cb; off -= cb) if (!(c = next(c))) return false;
    while (len) {
        u32 l = s_data + (c - 2) * s_spc + off / 512, in = off % 512;
        if (in || len < 512 || dst & 31) {
            if (!sector(l, s_sec)) return false;
            u32 k = 512 - in; if (k > len) k = len;
            memcpy((void *)dst, s_sec + in, k); off += k; dst += k; len -= k;
        } else {
            u32 run = cb - off, first = c, n;
            while (run < len && (n = next(c)) == c + 1) c = n, run += cb;
            u32 k = (run < len ? run : len) & ~511;
            dc_flushrange((void *)dst, k); if (D->read(l, k / 512, dst)) return false; dc_invalidaterange((void *)dst, k);
            dst += k; len -= k; off = off + k - (c - first) * cb;
        }
        if (len && off >= cb) { off -= cb; if (!(c = next(c))) return false; }
    }
    return true;
}
void ppc_hold(void) {
    clear32(HW_RESETS, 0x30); udelay(100); set32(HW_RESETS, 0x20); udelay(100);
    write32(HW_IPC_ARMCTRL, 6);                         // drop whatever the last program left in the mailbox
}
static void ppc_start(u32 entry) {
    const u32 code[6] = { 0x3c600000 | entry >> 16, 0x60630000 | (entry & 0xffff), 0x7c7a03a6, 0x38600000, 0x7c7b03a6, 0x4c000064 };
    set32(HW_EXICTRL, EXICTRL_ENABLE_EXI);                 // boot words live in the EXI block
    for (int i = 0; i < 16; i++) write32(EXI_BOOT_BASE + 4 * i, i < 6 ? code[i] : 0);
    set32(HW_DIFLAGS, DIFLAGS_BOOT_CODE);
    set32(HW_AHBPROT, 0xffffffff);
    clear32(HW_EXICTRL, EXICTRL_ENABLE_EXI);
    write32(HW_PPCIRQMASK, 1 << 30);                       // let the mailbox interrupt Broadway
    clear32(HW_RESETS, 0x30); udelay(100); set32(HW_RESETS, 0x20); udelay(100); set32(HW_RESETS, 0x10);
    udelay(100000);
    set32(HW_EXICTRL, EXICTRL_ENABLE_EXI);
}
int boot_ppc(Disk *d) {
    static union { Elf32_Ehdr h; Elf32_Phdr p[16]; } __attribute__((aligned(32))) b;
    u32 c, n; D = d;
    if (!d->sectors) return -1;
    if (!mount()) return -2;
    if (!find(0, "BOOTMII    ", &c, &n) || !find(c, "PPCBOOT ELF", &c, &n)) return -3;
    if (!load(c, 0, sizeof b.h, (u32)&b) || memcmp(b.h.e_ident, "\x7f" "ELF\1\2", 6) || b.h.e_phnum > 16) return -4;
    u32 entry = b.h.e_entry & 0x3fffffff, phoff = b.h.e_phoff; int ph = b.h.e_phnum;
    if (!load(c, phoff, ph * sizeof(Elf32_Phdr), (u32)&b)) return -5;
    ppc_hold();
    for (int i = 0; i < ph; i++) {
        if (b.p[i].p_type != PT_LOAD) continue;
        u32 at = (u32)b.p[i].p_paddr & 0x3fffffff, end = at + b.p[i].p_memsz;
        if (!((end >= at && end <= 0x01800000) || (at >= 0x10000000 && end <= DMA_BASE))) return -6;
        if (b.p[i].p_filesz && !load(c, b.p[i].p_offset, b.p[i].p_filesz, at)) return -7;
        memset((void *)(at + b.p[i].p_filesz), 0, b.p[i].p_memsz - b.p[i].p_filesz);
    }
    write32(0xF8, g_bus);                                    // Broadway cannot tell by itself
    dc_flushall();
    con_printf("boot: %s:/bootmii/ppcboot.elf entry %08x\n", d->name, entry);
    ppc_start(entry);
    return 0;
}

// Lists the runs of sectors that hold /wiiu/swap.bin.
int map_swap(Disk *d, volatile u32 *out, u32 max) {
    u32 c, n, size; D = d;
    if (!mount() || !find(0, "WIIU       ", &c, &size) || !find(c, "SWAP    BIN", &c, &size)) return -2;
    u32 left = size / 512; int k = 0; if (!c) return -2;
    while (left) {
        u32 a = c, run = s_spc; while (run < left && (n = next(c)) == c + 1) c = n, run += s_spc;
        if (run > left) run = left;
        if ((u32)k == max) return -7;
        out[k * 2] = s_data + (a - 2) * s_spc; out[k * 2 + 1] = run; k++; left -= run;
        if (left && !(c = next(c))) return -5;
    }
    return k;
}
