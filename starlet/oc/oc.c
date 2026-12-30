// Raises the Wii's system clock from 243 to 315 MHz: Broadway runs at 3x that, 945 MHz instead of 729.
// The sequence and dram.c are from Wack0's WiiOverclock (https://github.com/Wack0/WiiOverclock), GPL version 2.
// Only for Hollywood-1 "Bollywood" chips (RVL-CPU-40 and later). Any other Wii is left as it is.
#include "types.h"
#include "utils.h"
#include "hollywood.h"
#include "clock.h"
#include "dram.h"
extern u32 g_ms;
void ppc_hold(void);
u32 overclock(void) {                                     // the bus clock from here on, in Hz
#ifdef OC_PRETEND                                         // for emulators, whose clock is set from outside
    return CLOCK_HZ;
#endif
    if (read32(HW_SYSCTRL) & HW_SYSCTRL_GAMECUBE || (u8)read32(HW_VERSION) < 0x20) return 243000000;
    ppc_hold();
    g_ms = CLOCK_HZ / 128000;                             // the timer follows the clock; until then waits are only longer
    clear32(HW_RESETS, 0x48000); clear32(HW_RESET_AHB, 0x438e);
    set32(HW_SYSCTRL, 1); udelay(2);                      // off the PLL; the main memory is gone from here
    clear32(HW_RESETS, 1 << 3); udelay(10);
    clear32(HW_RESETS, 1 << 7); udelay(2);
    write32(HW_PLLSYS, PLL_REG_VAL); udelay(20000);
    write32(HW_PLLSYSEXT, (read32(HW_PLLSYSEXT) & ~0x007ffe00) | PLLEXT_VAL_CLKF << 9); udelay(20000);
    clear32(HW_RESETS, 1 << 6); udelay(2); set32(HW_RESETS, 1 << 6); udelay(2);
    set32(HW_RESETS, 1 << 7); udelay(2);
    set32(HW_RESETS, 1 << 3); udelay(10);
    clear32(HW_SYSCTRL, 1); udelay(2);                    // and back onto it
    write32(HW_SICLKDIV, CLOCK_SI_DIVISOR);
    init_mem();
    set32(HW_RESETS, 0x48000); set32(HW_RESET_AHB, 0x438e);
    write32(HW_MEMMIRR, 0x27);
    set32(NAND_CONF, 0x8000000); write32(NAND_DATA, 0); write32(NAND_ECC, 0); write32(NAND_ADDR0, 0); write32(NAND_ADDR1, 0); write32(NAND_CMD, 0x80FF8000);
    return CLOCK_HZ;
}
