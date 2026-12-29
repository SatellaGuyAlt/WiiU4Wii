# Dolphin + ironic, one Wii

Dolphin has no Starlet and [ironic](https://github.com/eigenform/ironic) has no
Broadway. With these patches they run as one console: RAM and the IPC mailbox
are shared files, and ironic's reset line starts and stops Dolphin's CPU.

    dolphin.patch   on dolphin-emu 66e461847b41
    ironic.patch    on eigenform/ironic b07fdfbbf731
    park.dol        parks Broadway until the Starlet side releases it (park.S)
    run.py          starts both, presses buttons, takes screenshots (needs Xvfb, xdotool, ImageMagick, mtools)

ironic gained a full ARMv5TE interpreter, SD and USB 2.0 (EHCI mass storage)
device models with fault injection, and a fix for MEM1 above 8 MB, which was
aliased onto the first 8 MB.
