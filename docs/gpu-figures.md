# Reading what the driver made of a compute kernel

`PALLADION_GPU_FIGURES=1` makes the Vulkan backend print one line for each pipeline as it is built, in any program that
opens our GPU layer (the daemon, the test batteries, the `*-times` programs):

```
PALLADION_GPU_FIGURES=1 PALLADION_GPU_NO_VALIDATION=1 tools/env <program> 2>&1 | grep 'figures <module> compute <entry>'
[gpu][vulkan] figures coverage2d_fine compute coverage_many: made in 412 ms of 91264 bytes; Register Count=80; Binary Size=80128; Stack Size=0; Local Memory Size=68719477776; Shared Memory Size=33792;
```

Before any of this, profile the whole film: a kernel at a tenth of the frame isn't where its time is, and in a film whose
frames wait for the processor none is.

Before the driver's own figures stand the module, the stage and entry, the constants that this pipeline fixes, how long the
driver took (nothing, where it had the pipeline in a cache of its own: `__GL_SHADER_DISK_CACHE=0`) and the module's SPIR-V.
It needs no profiler and no held clocks, only an NVIDIA driver (`VK_KHR_pipeline_executable_properties`; Metal gives none).
Being built says nothing about being used: take the figures only for a kernel whose time is known to matter.

- **Register Count**: 32-bit registers a lane holds at the kernel's fullest point. A quarter of a core of the L4 has 512 of
  them for each lane of a warp (32 lanes), and room for 8 warps: 64 or fewer fill it, 80 let 6 in, 128 four, 255 two.
- **Shared Memory Size**: bytes a group, the kernel's own `groupshared` and what the driver moved there because it did not fit
  the registers. Of a kernel without `groupshared` all of it is such a spill; over the lanes of a group it says how much a
  lane spills (33792 / 256 = 132 bytes, 33 values). One `[numthreads]` of 256 also needs its 8 warps placed at once.
- **Local Memory Size**: bytes a lane in memory, in its lower 32 bits (the higher ones are the driver's). Arrays that a
  variable indexes go there, and what else is spilled.
- **Stack Size** of 0 doesn't say that nothing is spilled: a spill goes to shared memory first.
- **Binary Size**: 16 bytes an instruction, all paths together.

**Good**: 64 registers or fewer, both memories 0 beyond what the source asks for. **Bad**: a spill in a kernel's hot loop, or 128
and more registers in one that waits for memory.

What to do about it, with what it gave in the 2D kernel that lays a tile's levels:

- 256 lanes a group to 64 (a tile in quarters): shared memory 33.8 to 5.9 KB, time -5 %.
- The spill removed (one long branch, a gradient's mean over a pixel, left out): registers 80 to 127, shared memory 0, time -10 %.
- A kernel of its own for tiles in which every draw covers every pixel: 72 registers, 4.9 KB, time -10 %.
- Constants read by one lane and handed to the others (`WaveReadLaneFirst`): time **+20 %**.
- **Code that only stands in a loop costs, taken or not.** The paints that few tiles have (images, gradients' means, lit forms)
  in the loop over a tile's layers raised its registers, and cost milliseconds in frames without one of them. A lean kernel for
  the tiles without, and the full one for the rest, gave more than all of the above. Which kernel a tile gets is told on the
  processor, or by a pass before, from the tile's list.
- **Then take the dear paints out of the loop altogether.** A pass before makes each one's colours over its tile, by a kernel for
  each class of paint, and the lean kernel reads them (`MADE_BY` in paint_layout.h, `coverage2d.make`). A paint's kernel then has
  one paint and no loop, and the tile's kernel has a loop and no paint. For a frame of painted figures at 4K the tiles took
  8.5 ms, and take 4.0 with 1.7 for the making. It writes and reads 2 KB for each paint of each tile: 60 MB each way in that
  frame. What did not help: leaving out pixels that the paint doesn't cover (32 threads wait for the one that has some), and
  making cheap paints before too, whose reading costs more than their making.
- **Lay what is even before the pixels are.** Between two rough layers of a tile (a photo, a painted form, an edge) its
  gradients, glows and grades come together to one even map of the colour below, `a + b c`. A pass before works that map out at 25
  points of the tile (`coverage_join`, coverage2d_join.slang), so a pixel walks its rough layers alone, and a further even layer
  costs it nothing. For painted figures at 4K the tiles went from 4.4 ms to 2.3, and the joining takes 1.0. Give a tile's program
  room for its worst tiles: with 10 maps for 16, the tiles along the figures' outlines stayed out, 2,500 of 32,400, and those alone
  took a third of the pass. Leave what isn't even to the pixels: laid before them too, once for each pixel, it took .7 ms at 1080p,
  where a tile holds twice as much of the drawing along each side, and saved less than that. So time such a pass at every size.
- **Watch how much group memory a kernel takes.** It decides how many groups a core has in hand, as registers do. Holding every
  even paint at its 25 points before the list was walked, instead of asking for each as it came, took 6.4 KB a group instead of 2.5
  and made the joining half again as slow. The Vulkan layers add up what *all* entry points of a module declare, and Mesa's
  software driver allows 32 KB: kernels of one file share their pools.

Time each kernel with the others switched off. Two that run side by side take each other's turns, and a gain in one shows up in
the other. And look at a pass's tail: one tile that goes through many batches can hold the whole pass while the card idles.

An L4 and an L40S don't agree on which of two kernels is faster. Decide on the card that films are drawn on, with its clocks held
(`tools/measure --hold-clocks`), and read whether they were.

## Then ask what the time is made of

The first gains above are small because this kernel is not short of threads: it runs too many instructions, and half of those it
keeps room for it never runs. Two cheap tests say whether a kernel lacks arithmetic or waits, each a build with a change that must not be optimised away, timed against the kernel as it is:

- **Add work.** 300 further float operations a layer (a chain that ends in a compare that is never true). If the time grows by
  what they cost at the device's full rate (L4: 15.1 million million lane-instructions a second), the arithmetic units are busy
  and only fewer instructions help; if it hardly grows, the kernel waits (memory, registers), and the figures above are the place
  to look. Here: 300 operations x 11 layers x 8.3 million pixels are 1.8 ms at full rate, and 1.95 ms were measured.
- **Take work away**, one part at a time and then together. A part whose loss gives nothing may still be dear: what it
  painted hid or skipped other work. So compare it with a cheap stand-in that paints as much as it did.

What one operation cost in that kernel, against one float add or multiply: a fixed-point product (`mulFixed`) 6, a shift 1.3, an
integer to float 1, a 16-byte load by address about 20.

For the cost of each part inside a kernel, read the shader clock around it (`SPV_KHR_shader_clock`, `OpReadClockKHR Subgroup`,
Vulkan alone) and write the sums where the kernel writes its pixels: shares are right, the absolute numbers hold the other
threads' turns too.
