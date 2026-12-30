// WiiU4Wii Starlet firmware: shared declarations.
#pragma once
#include "types.h"
#include "utils.h"
#include "string.h"
#include "hollywood.h"
#include "memory.h"
#include <stdbool.h>
void _drain_write_buffer(void);
#define _drain _drain_write_buffer

#if DEBUG
void con_init(void);
void con_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#else
static inline void con_init(void) {}
#define con_printf(...) ((void)0)
#endif

// The only main memory this firmware keeps: the last 32 KB of MEM2 (USB
// descriptors, a bounce buffer). Everything else lives in on-chip SRAM. The
// whole top megabyte is mapped uncached on this side.
#define DMA_TOP   0x14000000
#define DMA_SIZE  0x8000
#define DMA_BASE  (DMA_TOP - DMA_SIZE)

typedef struct {                // block device
    const char *name;
    u32 sectors;                // 0 = nothing there
    int (*read)(u32 lba, u32 count, u32 phys);
    int (*write)(u32 lba, u32 count, u32 phys);
} Disk;
extern Disk g_sd, g_usb;
bool sd_init(void);
bool usb_init(void);
int boot_ppc(Disk *d);          // load /bootmii/ppcboot.elf and start Broadway
int map_swap(Disk *d, volatile u32 *out, u32 max);
void ppc_hold(void);
static inline u32 ticks(void) { return read32(HW_TIMER); }  // 1.898 MHz unless overclocked
extern u32 g_ms;                // ticks of it in a millisecond
#define MS g_ms
extern u32 g_bus;               // system clock in Hz
u32 overclock(void);
