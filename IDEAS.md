# Making the three cores easier for the Wii

Each Wii U core is a virtual core with its own threads; the one real CPU goes round them
(`sched.c`). `make CORES=1` logs every 5 s where the time went.

## Measured (0.7, New Super Mario Bros. U)

- Core 1 does nearly all the work; cores 0 and 2 use about 1-2 %. Nothing spins on locks.
  So ideas 1 and 3 below would gain nothing for this game.
- The CPU was idle for 15-55 % of the time although the game was late: it waited for the
  TV after every slow picture.

## Done in 0.7

- **Catch-up**: a title that is late does not wait for the TV as well (`sched_vsync`).
  Not while it reads files. A loading screen that only computes is not recognised: it is
  redrawn more often and stays about 7 s longer (58 instead of 51 s before a level).
- **Longer turns** (idea 2): 3 ms for cores that stay busy.
- **Cheaper timer**: it looks at the threads of each core only, not at all 64 slots.

## Left

1. **Give the slice away when a core only waits.** For titles that spin on `OSGetTime` or
   a flag; none of the tested ones does.
3. **Workers on demand**: run cores 0 and 2 only when the main core blocks.
4. **Do not save the float registers of threads that do not use them** (32 x 16 bytes).
5. **Use the Starlet ARM as a real extra core.** Without IOS it is ours and mostly idle
   (243 MHz). It could pack pages for the swap, unpack `.szs` files or mix sound while
   Broadway runs the game.
6. **Skip what nobody sees.** On frames that are not drawn, the worker cores still build
   the draw lists. Leaving out known drawing jobs would free most of their time.
7. **Own versions of hot functions**: copies, matrix and vector routines, decompression,
   with paired singles and `dcbz`, patched in when the title is loaded.

# Making the pictures cheaper

## Done in 0.8

- The Wii's GPU draws the big picture (`latte_gx.inc`); the CPU still runs the vertex shaders,
  and the pixel shaders at the corners of triangles.
- Clears of helper pictures are only noted down, so the scene stays in the frame buffer.
- Lighting maps whose input did not change are taken from a shelf.

## Left

1. **Keep corner colours between pictures** for draws whose constants did not change, or work out
   only every second draw anew. Corner lighting is the largest part of a picture of the map.
2. **Second texture in the TEV** instead of leaving its detail out.
3. **Matrices in the XF unit** for shaders that only multiply positions, so the CPU does not
   touch those vertices at all.
4. **Shadow maps on GX**, copied out as depth textures.
