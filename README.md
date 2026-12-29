# WiiU4Wii

Runs Wii U software on an original Wii. The Wii U's main CPU is from the same PowerPC family as
the Wii's, so game code runs natively instead of being interpreted; the operating system, the
other two CPU cores and the graphics chip are emulated.

**Version 0.000: an early experiment. It has never been tested on a real Wii.** Everything below was
measured in the Dolphin emulator (with ironic, a Starlet emulator). A real Wii will
probably be slower, and it may not start at all.

Downloads: [Releases](https://github.com/geoticraft-cyber/WiiU4Wii/releases). Project post:
[r/wii](https://www.reddit.com/r/wii/comments/1ywlxqx/wii_u_hypervisor_for_the_wii/).

## How fast is it?

| In Dolphin, on the Wii's own clock | New pictures per second | Game logic, frames per second |
|---|---|---|
| Homebrew (Dynamismal, Space Game) | about 60 | about 60 |
| New Super Mario Bros. U, level Acorn Plains-1 | **about 1.4** | about 39 of 60 |
| New Super Mario Bros. U, world map | **about 0.5** | about 28 of 60 |

So homebrew is playable in the emulator. The retail game gets into a level and can be steered,
but it is a slide show and **not playable**.

## What you need

- A Wii with [BootMii](https://bootmii.org/) and an SD card. `armboot.bin` and `ppcboot.elf` go to
  `sd:/bootmii/` and **replace BootMii's files of the same name: back those up first**, and put them
  back to get BootMii's own menu.
- A GameCube controller. Without Nintendo's IOS there is no Bluetooth, so Wii Remotes do not work.
- For retail games: a USB 2.0 drive for a swap file of 1 GB or more, and a decrypted copy you made
  of a game you own. No games, keys or Nintendo files are included, and none will be.

Use it at your own risk. If BootMii is only installed as an IOS, keep the Homebrew Channel as your way back.

![Acorn Plains-1](screenshots/nsmbu-level-1.png)
![Menu](screenshots/menu-1-titles.png)
![Dynamismal](screenshots/dynamismal-2-level1.png)
![Space Game](screenshots/spacegame-2-play.png)

## How it works

| Wii U part | Here |
|---|---|
| Espresso main core | Guest code is relocated and runs natively on Broadway (same PowerPC 750 family) |
| Other two cores | Virtual cores: own threads and strict priorities, 3 ms turns, or a turn at the next 1 ms tick for a core that wakes up (`sched.c`) |
| Cafe OS | HLE of roughly 300 calls: threads, sync, heaps, files, input, ProcUI, dynload |
| GX2 | Light mapping to GX: vertex arrays used in place, matrix in the XF unit, one TEV stage, cached textures (`hle_gx2.c`) |
| OSScreen | Half-resolution texture drawn by GX, text on top |
| AX audio | 48 kHz software mixer feeding the audio DMA |

Two builds:

| | `armboot.bin` + `ppcboot.elf` | `boot.dol` |
|---|---|---|
| Started by | BootMii | Homebrew Channel |
| Starlet runs | our own firmware (SD and USB 2.0 drivers) | Nintendo's IOS |
| Free RAM (measured) | **87.1 MB** of 88 | 76.5 MB |
| Swap to USB / SD | yes, a title gets up to about 176 MB | no |
| Controllers | GameCube pad **only** (Bluetooth lived in IOS) | Wii Remote, Classic, GameCube |

The two extra cores share the one real CPU, so a title that keeps three cores
busy gets about a third of the Wii per core.

## Use

    sd:/bootmii/armboot.bin, ppcboot.elf   (no-IOS build; REPLACES BootMii's own files, back them up)
    sd:/apps/wiiu4wii/boot.dol, meta.xml    (IOS build)
    sd:/wiiu/apps/<name>/<name>.wuhb
    sd:/wiiu/save/                       (create it; titles save here)

| | GameCube pad | Wii Remote sideways | + Nunchuk |
|---|---|---|---|
| A / B | A / B | 2 / 1 | A / Z |
| X / Y | X / Y | A / - | 1 / C |
| Move | stick, D-pad | D-pad | stick |
| + | Start | + | + |
| TV / GamePad picture | Z | - | 2 |
| Quit | Start+Z | HOME | HOME |

Classic Controller maps one to one. Remote pointer + B is the touch screen.

### Menu

Laid out like the menu of [nullDC4Wii](https://github.com/BenoitAdam94/nullDC4Wii)
(MIT licence, (c) BenoitAdam94): titles, then options, then controls, then the title starts.

| | GameCube pad | Wii Remote (upright) |
|---|---|---|
| Choose / select / back | D-pad / A / B | D-pad / A / B |
| Previous, next page of titles | L, R | -, + |
| Swap file | Y | (no-IOS build only) |
| SD / USB | X | 2 |
| Previous, next page of options | Y, X | 1, 2 |
| Exit | L+R | -+ together, HOME |

| Option | |
|---|---|
| SCREEN | TV or GamePad picture at the start (not for titles with shaders) |
| SHOW FPS | frames of the title per second, those that are not drawn included |
| 3D DRAWING | Wii GPU (faster, 640x480) or software, for titles with shaders |
| DRAW | auto (half the time goes to pictures), or one frame in 1, 2, 5, 10, 30, 60 or 300, for titles with shaders |
| RESOLUTION | 427x240, 320x180 or 213x120, for software drawing |
| SHADING | full, or colours worked out for blocks of pixels, for software drawing |
| EDGE SMOOTHING | the title's own FXAA |
| SWAP | off, auto, or force (everything in paged memory, for testing) |
| SPEED-UPS | shaders as PowerPC code; fonts and unchanged textures are kept |
| CATCH UP | a title that is late does not also wait for the TV: faster levels, slightly longer loading screens |
| BUTTONS, D-PAD | A/B and X/Y swapped; D-pad also moves the left stick |

Changes are kept per title in `/wiiu/config/<title>.cfg`; `/wiiu/wiiu4wii.cfg` holds the
defaults for all titles (`source/opt.c` lists the names; an old `wiicafe.cfg` is still read).

The picture is 480p with a component cable and 480i without, on PAL consoles too (60 Hz),
and is not widened: 640 pixels of the TV line, no stretching to 704 or 720.

"Swap file" makes `/wiiu/swap.bin` on USB or SD: 1024 MB for retail games, 160 MB is
plenty for homebrew. Swapping wears flash drives.

### Swap

Homebrew gets 48 MB of ordinary MEM2 first and then a 128 MB paged window (`vm.c`).
For a retail title everything is paged: all of MEM2 serves the pages in use
(about 55 MB) and a pool of compressed ones (about 8 MB), so memory the title took early
but no longer touches makes room for memory it needs now.

- Pages are packed with CPAGE 2 (`cpage.h`, `cpage_ppc.S`), a format made for 4 KB pages of
  big-endian PowerPC data: 32-bit units, one 4-bit tag for each, and an unpacker that jumps
  from the code of one tag straight to that of the next. See below for numbers.
- The pool spills to disk in 64 KB blocks. A background thread keeps free pages and
  free pool space ready, so a page fault rarely has to wait for a write.
- Pages that lie next to each other leave together and share a block, so one read
  brings back what will be needed together.
- Memory about to be overwritten (file reads, clears, copies) is not read back first.

| Per 4 KB page (cycles from a model of Broadway) | CPAGE 1 (0.5) | CPAGE 2 (0.6) | LZ4 |
|---|---|---|---|
| Homebrew pages: pack / unpack | 30,177 / 8,700 | 19,970 / 6,331 | 34,377 / 11,147 |
| Pages of a retail game: pack / unpack | 21,353 / 5,513 | 14,770 / 4,168 | 30,908 / 9,135 |
| Size: homebrew, homebrew 2, retail | 51.1%, 53.0%, 52.2% | 52.5%, 54.5%, 53.6% | |

The model counts cache misses, stalls and mispredicted jumps. Dolphin's clock does not, and shows
no difference between the two. In a retail game packing is under 1% of the time either
way: drawing and the disk are what takes long.

## Retail titles (experimental)

Only with a decrypted copy you made of your own game, unpacked to a folder, and
only with the no-IOS build. No keys, decryption or game data are included.

    sd:/wiiu/apps/<name>/code/   content/   meta/
    usb:/wiiu/swap.bin           1 GB or more, the menu makes it

`tools/wua.py game.wua -x out` unpacks a `.wua`. Such a title gets a 1 GB paged
window backed by the swap file. Its graphics go partly through the Wii's GPU and partly through a software one:

- `latte_gx.inc` draws the big picture with GX at 640x480, with texture filtering and
  smooth depth. GX cannot run the title's pixel shaders, so each one runs on the CPU at the
  corners of the triangles only, once with its main texture read as white and, where needed,
  once as black. That gives a colour to multiply the texture with and one to add.
  Lighting is therefore an approximation: details from second textures and normal maps
  inside a triangle are lost, and large triangles are lit coarsely.
- Textures for GX are converted once and kept in 4 MB of their own.
- Shadow maps, lighting maps, text and glow are still drawn in software, as is everything
  with 3D DRAWING set to software:

- `latte.c` records GX2 calls (display lists included) and runs the title's own
  R700 shaders on the CPU: vertices, near-plane clipping, triangles, untiling and
  block decoding of textures, blending, depth, render to texture.
- The title's own edge smoothing (FXAA) is left out, as it mostly blurs at this size
  (EDGE SMOOTHING in the menu keeps it), and passes that only copy a picture are copied.
- `latte_jit.inc` compiles the shaders to PowerPC (`fast=1`): straight-line shaders
  as one piece with values kept in float registers, others clause by clause.
- Work that would never be seen is skipped: pictures only the GamePad shows, lower
  mip levels of targets, and small lighting maps that come out as they did last time.
- Not every frame is drawn, the game's logic runs for all. DRAW in the menu changes how many.
- On a flat picture (menu, loading screen) drawing gets a ninth of the time while no button is pressed.
- Vertex fetch programs come either from GX2 calls or, for models, as ready-made
  R700 microcode; both work, and bone matrices are read from uniform buffers.
- Mii faces are not drawn: the console's own face-parts file is not in a game dump.
- Not done: stencil, geometry shaders, the GamePad
  picture, most audio, network services.

Tested with New Super Mario Bros. U (EU): title screen, menus, story intro, world map
and the first level, Acorn Plains-1, where Mario can be steered. Losing a life leads back
to the map. The level has not been finished. In Dolphin:

| Time to draw one picture | Software GPU | Wii GPU |
|---|---|---|
| World map | about 1.3 s | about 0.75 s |
| Acorn Plains-1 | about 0.8 s | about 0.25 s |

Known fault: the wipe between a level and the map can show a grey screen for a moment.

| Swap, from start until the world map is loaded | 0.4 | 0.5 |
|---|---|---|
| Time spent waiting for the disk | 66 s | 28 s |
| Disk reads | 5,400 | 2,450 |
| Data read / written | 125 / 251 MB | 140 / 255 MB |

The amount of data is no smaller: it is what the game loads. It moves in fewer, larger
pieces and mostly while the game goes on. On the map and in the level little is read
back (about 0.02-0.4 s of waiting per drawn frame), but the game keeps loading maps in the
background, and those are written to the swap file. Use a drive you do not mind wearing.

Entering the level takes about 30 to 40 s.

Dolphin's timing is an estimate and a real Wii will be slower; none of this has run
on one. You can steer, but with seconds between pictures it is not really playable.

`make bootmii WATCH=1` logs every draw and checks the shader compiler against
the interpreter.

## Build

    make            # devkitPPC, libogc 3, libfat, ppc-zlib, wut headers -> boot.dol
    make bootmii    # ppcboot.elf + starlet/armboot.bin (devkitPPC and devkitARM)
    make test-disk test-swap      # ppcboot.elf replacements that test the drivers and the swap
    make -C tests/bigmem          # title that uses more memory than a Wii has
    make PROF=1     # adds a sampling profiler to the log
    make CORES=1    # logs where the time of the three cores goes
    make -C tests/cores   # three-core test title (needs all of wut)

## Limits

- Tested in emulators only, never on a real Wii: Dolphin, and Dolphin + ironic
  for the no-IOS build (`tools/pair`).
- For homebrew, GX2 covers what SDL2's 2D renderer uses. Custom shaders and 3D
  only work through the software GPU, which is for unpacked retail titles.
- No networking, no Wii U Pro Controller.
- Space Game's current source draws no stars or enemies (upstream swapped its
  0..1 random function for C's `rand()`); `patches/space-game-rand.patch` fixes it.

Games are not included and keep their own licences.

`starlet/` contains code from [mini](https://github.com/fail0verflow/mini), GPL v2 (`starlet/COPYING`).
