#pragma once
#define FAT_CACHE 12, 16                                // pages, sectors each: opening a file looks through many small folders
#include <ogc/disc_io.h>
#include "mailbox.h"
typedef struct { u32 calls, bytes; u64 ticks; } MailStats;
extern MailStats g_mail;
extern const DISC_INTERFACE g_disk_sd, g_disk_usb;
int  mail_call(Mail *out, u32 op, u32 dev, u32 lba, u32 count, u32 phys);
void mail_final(u32 op) __attribute__((noreturn));
