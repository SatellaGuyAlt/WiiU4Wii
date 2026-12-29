# WiiU4Wii

Runs Wii U software and games on an original Wii. The Wii U's main CPU is from the same PowerPC family as
the Wii's, so game code runs natively instead of being interpreted; the operating system, the
other two CPU cores and the graphics chip are emulated.

Current version: **alpha 0.001**. Download: [Releases](https://github.com/geoticraft-cyber/WiiU4Wii/releases)

| | |
|---|---|
| ![World map](screenshots/nsmbu-map.png) | ![Acorn Plains-1](screenshots/nsmbu-level-1.png) |
| ![Dynamismal](screenshots/dynamismal-2-level1.png) | ![Space Game](screenshots/spacegame-2-play.png) |

## FPS

| Game | FPS | State |
|---|---|---|
| Dynamismal (homebrew) | **60** | playable |
| Space Game (homebrew) | **30** | playable |
| New Super Mario Bros. U, first level | **1.8** | runs, too slow to play |
| New Super Mario Bros. U, world map | **0.5** | runs, too slow to play |

Measured in a custom build of the Dolphin emulator (with ironic, a Starlet emulator). It has not been
tested on a real Wii yet: that will probably be slower, and it may not start at all.

## New in 0.001

- Fixed wrong colours (cyan rocks, wrong rings, grey-green faces) and lighting that was too dark and flat.
- The world map shows open levels in red and locked roads see-through, as it should.
- The world map draws about 10% faster: 0.69 s for a picture instead of 0.76 s.
- 2.9 MB more RAM for games.
- The slow software drawing option is gone: retail games are always drawn by the Wii's GPU (shadows and reflections are still worked out on the CPU).
- New compression: pages come out about 1-2% smaller, packing is 6-13% faster and unpacking 4-5% faster.
- Large writes to the swap file are 12-27% faster. Reads are not faster.

## What you need

- A Wii with [BootMii](https://bootmii.org/) and an SD card
- A GameCube controller (Wii Remotes do not work in this version)
- For retail games: a USB 2.0 drive with more than 1 GB free, and a decrypted copy you made of a game
  you own. No games, keys or Nintendo files are included.

## Install

1. **Back up** `armboot.bin` and `ppcboot.elf` from `sd:/bootmii/`, if they are there.
2. Copy the two files from the release to `sd:/bootmii/`. Always use both from the same version.
3. Put titles in `sd:/wiiu/apps/<name>/`: a `.wuhb` or `.rpx`, or for retail games the folders `code`,
   `content` and `meta`. `tools/wua.py game.wua -x out` unpacks a `.wua`.
4. Create `sd:/wiiu/save/` for saves.
5. Start BootMii. For retail games press **Y** in the menu to make the swap file (1024 MB, on USB).

To get BootMii's own menu back, restore your two files. Use this at your own risk: if BootMii is only
installed as an IOS, keep the Homebrew Channel as your way back. Swapping wears flash drives.

## Controls

| | GameCube pad |
|---|---|
| A, B, X, Y, D-pad, stick | the same |
| + | Start |
| Switch TV / GamePad picture | Z |
| Quit | Start + Z |

In the menu: D-pad and A to choose, B to go back, X for SD / USB, Y for the swap file, L + R to exit.

## Options

Kept for each title. The defaults are fine for most.

| Option | |
|---|---|
| DRAW | how often a picture is drawn; the game goes on in between |
| RESOLUTION | of shadows and reflections |
| SWAP | off, auto or force |
| CATCH UP | a title that is late does not also wait for the TV |
| SHOW FPS | game frames per second, including those that are not drawn |

## How it works

| Wii U part | Here |
|---|---|
| Main CPU core | Runs natively on the Wii's CPU |
| Other two cores | Take turns on the same CPU (`sched.c`) |
| Operating system | About 300 calls rewritten (`hle_*.c`) |
| Graphics, homebrew | Mapped straight to the Wii's GPU (`hle_gx2.c`) |
| Graphics, retail games | Vertices and lighting on the CPU, with shaders compiled to PowerPC code (`latte.c`, `latte_jit.inc`); triangles and textures on the Wii's GPU (`latte_gx.inc`) |
| Memory | `armboot.bin` replaces Nintendo's IOS, which leaves 87 of the Wii's 88 MB free. The rest is compressed in RAM and swapped to USB (`vm.c`, `cpage.c`) |

## Limits

- Lighting in retail games is worked out at the corners of triangles, so fine light effects are missing.
- New Super Mario Bros. U (EU) is the only retail game tested. The first level has not been finished.
- Entering a level takes 30 to 40 s, and the screen can be grey for a moment.
- No networking, no GamePad picture in retail games, hardly any audio there.

## Build

Needs devkitPPC, devkitARM, libogc 3, libfat, ppc-zlib and the wut headers.

    make bootmii    # ppcboot.elf + starlet/armboot.bin
    make            # boot.dol: for the Homebrew Channel, with Wii Remotes, homebrew only
    make bootmii SOFTDRAW=1    # development: adds software drawing, a slow reference picture (make clean first)

Tests are in `tests/`, the emulator setup in `tools/pair`.

## Credits

- The menu follows [nullDC4Wii](https://github.com/BenoitAdam94/nullDC4Wii) (MIT, (c) BenoitAdam94).
- `starlet/` contains code from [mini](https://github.com/fail0verflow/mini), GPL v2 (`starlet/COPYING`).
