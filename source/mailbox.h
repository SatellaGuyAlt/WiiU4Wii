// Requests from Broadway to the Starlet firmware (starlet/main.c).
// One request at a time: post its physical address, wait for the reply.
#pragma once
#define MB_VERSION 1
enum { MB_INFO = 1, MB_READ, MB_WRITE, MB_RESCAN, MB_RELOAD, MB_RESET, MB_OFF, MB_MAP };
typedef struct {
    unsigned op, dev;            // dev: 0 SD, 1 USB
    unsigned lba, count, buf;    // 512-byte sectors; physical, 32-byte aligned
    int status;                  // 0 or negative error (INFO: firmware version)
    unsigned arg[4];             // INFO: SD sectors, USB sectors, top of free MEM2, I/O ticks
    unsigned pad[6];             // MAP: where /wiiu/swap.bin lies: count pairs {lba, sectors} go to buf, status = how many
} __attribute__((aligned(32))) Mail;
