// Lets mini's sources log through this firmware's console (debug builds only).
#pragma once
#if DEBUG
void con_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define gecko_printf con_printf
#else
#define gecko_printf(...) ((void)0)
#endif
