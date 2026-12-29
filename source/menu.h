#pragma once
#include "vm.h"
extern VmExtent g_ext[256]; extern int g_next, g_swapdev; extern u32 g_ram;       // the swap file, as pieces of the disk
void menu_init(bool sd, bool usb);
bool menu_run(char *path, u32 size);                            // false: leave
void menu_say(const char *title, const char *msg);              // one screen with a message
