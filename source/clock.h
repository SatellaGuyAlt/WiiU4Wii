// libogc has the Wii's clock built in as a constant. Ours can be overclocked (starlet/oc), so everything here asks.
#pragma once
#ifndef __ASSEMBLER__
#include <gctypes.h>
#include <tuxedo/ppc/clock.h>
extern u32 g_tbms;                      // ticks of the time base in a millisecond: 60750, or 78750 at 945 MHz
#undef PPC_BUS_CLOCK
#undef PPC_CORE_CLOCK
#define PPC_BUS_CLOCK (g_tbms * 4000)
#define PPC_CORE_CLOCK (g_tbms * 12000)
#define PPCMsToTicks(ms) ((u64)(ms) * g_tbms)
#define PPCUsToTicks(us) ((u64)(us) * g_tbms / 1000)
#define PPCTicksToMs(t) ((u64)(t) / g_tbms)
#define PPCTicksToUs(t) ((u64)(t) * 1000 / g_tbms)
#endif
