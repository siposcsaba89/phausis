# Performance

Measured on 2026-12-24 with a GTX 1080 (8 GB), a Ryzen 5950X (32 threads) and a 60 Hz screen, with a hidden window. Other builds ran on the computer at
times; runs began only below 25 % processor load. Medians, with the range in brackets.

| What | Before | After |
|---|---|---|
| Export of 12 CR2 photos as JPEG, 5 runs | 10.32 s (10.26-11.08) | 6.55 s (6.48-6.79), the same files byte for byte |
| The same some hours later, old and new in turn, 4 runs each | 11.1 s (10.8-11.9) | 7.4 s (6.7-8.2) |
| Private memory during this export | 956-974 MB | 1,279-1,311 MB |
| Frames for each slider step, 1600x900 (picture ready after 3.7 ms) | 1.00 | 1.00 |
| Frames for each slider step, 2300x1300 (about 11 ms) | 2.00-2.13 | 1.05-1.63, with pauses 1.07-2.00 |
| Time of a slider step, 2300x1300 | 33 ms | 33 ms |
| Slider step, 2560x1440 (about 17 ms) | 2 frames, 50 ms | the same |
| First photo of a start, Enter right after it was selected | 418 ms (417-502) | 352-368 ms in two series (334-535) |
| First photo of a start, selected 1.5 s before | 335 ms | 335 ms |
| Graphics memory after two minutes in the gallery | 467 MB | 181 MB |
| Private memory after two minutes in the gallery | 609 MB | 326 MB |
| From the gallery back to the finished picture after that, 1 run | 139 ms | 707 ms |

## Decided

- **Export** writes two photos at once, and one when the graphics memory is shared or below 4 GB (`model::Renderer::hasLittleMemory()`). Three gave no more.
  Photos whose names could collide go one after the other. `ExportFiles::write` reserves the name and encodes without the lock.
- **Slider**: the old picture is drawn only when the new one needs more than 72 % of the time between two images of the screen, 12 ms at 60 Hz. This saves
  frames, not time, and only for pictures that need 8 to 12 ms.
  Until 2026-12-28 a picture that arrived during this wait was drawn twice, because its arrival also asked for another frame. The measurement missed it: it
  counted before the pause between two steps. With a pause of 20 ms, frames for each step, old and new in turn: Intel Arc Pro 140T 2.02 -> 1.03, NVIDIA RTX
  PRO 1000 2.02 -> 1.12-1.18. The median time from the input to the picture stayed the same.
- **Lens data** is read on a low-priority thread after the first frame. Who needs it earlier waits for it or reads it, once.
- **Gallery**: the open photo leaves the graphics memory after two minutes, or after 20 s when `hasLittleMemory()`. The document, its edits and the undo stay.
  The rest of the 181 MB, against about 104 MB for a gallery that never had an open photo, was not looked into.

## Reading ahead

When the open photo is finished and nothing else is to do, its neighbour is read, decoded and measured on a background thread, in the direction the user
went last, at first the next one. Measured with `--measure-next-photo` and 13 CR2 photos of 24 MP, 1.5 s on each photo, a hidden window, below 12 % processor
load at the start. Two runs each, old and new in turn:

| What | Before | After |
|---|---|---|
| Arrow key to the first picture, forward (medians of 8) | 340, 338 ms | 118, 117 ms |
| The same back; the first one after turning round is not read ahead (302-311 ms) | 331, 377 ms | 125, 125 ms |
| Arrow key to the finished picture, forward | 712, 781 ms | 508, 487 ms |
| The same back | 670, 767 ms | 498, 483 ms |
| 5 keys, one every 100 ms, from the end to the finished picture (medians of 3) | 664, 802 ms | 659, 673 ms |
| Private memory with a photo read ahead, at the end | 834, 583 MB | 884, 881 MB |
| 20 s at rest | 1 step, 0 frames, 0-16 ms of processor time | 1 step, 0 frames, 16-31 ms |

The processor clock counts in steps of 16 ms, so the times at rest are the same. The private memory changes by up to 250 MB between runs of the same
program, so only the 48 MB of the photo are sure. What remains of the 118 ms: about 10 ms of freeing the old photo, 55 ms of loading
and demosaicing on the graphics chip, 10 ms for the picture, the rest for the window.

- `logic/read_ahead.h` wraps the `model::PhotoSource` that the renderer reads from. It holds one decoded photo. Who asks for it takes it away, if size and time
  of the file are the same. Reading the sensor data of any other photo drops it, also for an export or a thumbnail.
- Nobody waits for work that is not done: a key pressed while the neighbour is still being decoded decodes it a second time. The decoding cannot be
  stopped, but its thread has the lowest priority.
- `app/next_photo.h` decides. Nothing is read ahead in the gallery, during a job, for JPEGs, below 1 GB of free memory, without a power cable and while Windows
  saves energy (`system::hasSparePower()`, also used for the thumbnails out of sight). The gallery drops the photo.
- `render::measureLens()` finds the colour fringes, 42-55 ms here. The renderer does it too, unless it was done ahead. It starts four threads of
  its own for this moment, as before.
- The log says "was read ahead" after such a photo was opened.
- Not measured: the energy for photos that nobody opens (about 0.25 s of one core each), and small processors.

## Open

- The colour fringes are measured before the first picture when the photo was not read ahead, 29-44 ms on 32 threads. Small processors need far longer.
- `NapalmGpu::render` waits twice for each strip when it counts the histogram.
- `LosslessJpeg::decode` uses one thread.
- At rest in the gallery the program woke 52 times in 135 s, but only at three moments, for its own timers in the first 20 s. Then it slept 115 s without a
  break. Windows ends a wait up to 1 ms too early, and until the timer is due the main loop goes round without sleeping, up to 45 times within 1 ms. The higher
  counts from before (55 to 337) were not traced, but probably have the same cause. Not worth a change.
- `pixellight_dev.exe --fake-renderer --check` fails at two checks and then hangs, before these changes too.
- `--graphics-memory` tells the program about less memory, but allocations do not fail.
- Never tested: full graphics memory, few processor cores, energy in watts.
- **A slowed-down NVIDIA chip loses the device.** Seen on 2026-12-28 with the command line tool, on battery at 13 % with the battery saver on: its power limit
  held the RTX PRO 1000 at 367 of 3090 MHz (`nvidia-smi`, reason 0x4). Pictures of an ORF and a NEF failed in all four tries with "the connection to the graphics
  device was lost", and Windows logged `nvlddmkm` 153 each time. The same ORF worked on the Intel chip, and so did a linear DNG on NVIDIA, which has no detail work.
  Probably one step of the calculation takes longer than Windows allows. Not confirmed: which step, and that it works again on mains. The idea is to choose the
  size of the steps from their measured time. The window takes the integrated chip on battery, so it is concerned only when the user has chosen NVIDIA.

## Energy on battery

Measured on 2026-12-28 on a laptop whose screen is wired to the Intel chip, before the second frame of each slider step was removed. Two rounds of about 50 s
for each case, the second in the opposite order, taken from the charge that Windows reports. It changes in coarse steps, so only the direction is certain:

| Taken from the battery | Intel Arc Pro 140T | NVIDIA RTX PRO 1000 |
|---|---|---|
| Slider, 30 steps each second | 156 and 94 mWh | 250 and 265 mWh |
| Open photo at rest | 62 and 93 mWh | 234 and 171 mWh |

So the automatic choice of the graphics chip takes the integrated one when the program starts on battery or while the system saves energy. The chip does not
change while the program runs.

Reading code on the same computer disturbed the start of the first round, mostly the slider on Intel. The values without PixelLight were not usable.

## Copies on graphics chips that share the main memory

The goal is no copy wherever the memory is shared, also where this computer gains little: other systems, Android above all, can gain more, and each copy that is
left out saves its memory. Opening 24 MP needs 48 MB less, a picture for the window up to 32 MB. A way that is slower on a chip is not used there.

### Pictures for the window: built

The tone kernels write 8-bit values straight into the image of the window (`napalm::vulkan::borrowImage`), and the histogram and the clipped count read that
image. Before, the tone went into an image with 16 bytes for each pixel, from there into a buffer and from there into the image of the window. The pixels are the
same, which `GpuWindowImage.IsTheSamePictureAsWithoutAWindow` checks on every chip of the computer. Exports keep the way with full precision.

Laptop with both chips, on mains, December 2026, medians in ms, old -> new:

| | Intel Arc Pro 140T | NVIDIA RTX PRO 1000 |
|---|---|---|
| Calculation with histogram, 1824 x 1044 | 3.9 -> 2.6 | 2.0 -> 1.7 |
| Calculation with histogram, 3200 x 2136 | 15.5 -> 11.3 | 8.0 -> 6.5 |
| Calculation with histogram, 3840 x 2160 | 22.4 -> 16.6 | 9.8 -> 7.9 |
| Slider step in PixelLight without the screen, 1920 x 1200, four pairs of runs | 13.2 -> 12.0 | 5.8 -> 5.6, not clear |
| The same, 3840 x 2160 | 23.7 -> 21.8 | 9.1 -> 8.6, one pair of four was slower |

- The first three rows changed between old and new at each step, with 40 steps each. The gain in the whole program is smaller than there.
- Two long runs of each version showed no gain on Intel, because two runs of the same version differed by up to 3.5 ms.
- Not measured: energy.

Then the colour and the tone kernel became one (`cvl::Picture`), without the image of 16 bytes for each pixel between them. The pixels are the same. Medians in ms,
two kernels -> one:

| | Intel Arc Pro 140T | NVIDIA RTX PRO 1000 |
|---|---|---|
| Calculation with histogram, 1920 x 1200 | 3.4 -> 2.9 | 1.8 -> 1.8 |
| Calculation with histogram, 3840 x 2160 | 11.0 -> 9.4 | 7.1 -> 6.9 |
| Slider step in PixelLight without the screen, 3840 x 2160, four pairs of runs | 23.4 -> 23.4 | 7.4 -> 7.1 |

The calculation is only a part of a slider step. The whole window is drawn again after it, and on Intel that costs more than the calculation. One step of
3840 x 2160 without the screen, in another run without pauses:

| ms | Intel | NVIDIA |
|---|---|---|
| Calculation | 5.2 | 3.6 |
| Waiting for the window to be drawn | 7.3 | 1.2 |
| All | 15.4 | 7.2 |

The times on Intel depend on the run: 15 to 25 ms for the same step, and more with pauses between the steps.

### Opening: built, export: not worth it

`linearize()` reads the decoded sensor data where the decoder put it (`napalm::vulkan::borrowMemory`, with VK_EXT_external_memory_host). Chips without that extension
get a copy as before. `GpuBorrowedMemory.GivesTheSameResults` checks that both ways give the same. `NapalmGpu::load` for 24 MP: Intel 33.9 -> 28.6 ms,
NVIDIA 23.0 -> 20.3 ms.

The same for the finished pixels of an export was tried and removed: no gain on Intel and twice as slow on NVIDIA, also when the memory was reserved only once
for the whole picture. One block that stays reserved, from which the encoder reads, was not tried.

Measured before that:

A separate test program made only the copies, on battery, three runs of 40 rounds (medians in ms). It did not fill the buffers it copied from, so the numbers are
too small rather than too large:

| Copy | Intel Arc Pro 140T | NVIDIA RTX PRO 1000 |
|---|---|---|
| Opening, 48 MB: processor to staging + chip to its memory | 5.5-5.9 + 2.5 | 4.0-5.4 + 2.6 |
| Opening, processor straight into the memory of the chip | 4.7-6.3 | 7.5-7.7 |
| Export, 72 MB: chip to staging + processor to main memory | 3.7-4.3 + 7.0-7.5 | 4.7-4.9 + 7.5-7.9 |
| Export, processor straight from the memory of the chip | 7.2-7.5 | not possible |

- Intel's chip writes 48 MB in 2.0 ms instead of 0.6 ms into memory that the processor can read quickly (cached), so export would lose part of the 4 ms again.
- With memory that both use, filled once by the processor and read by a kernel straight from there, Intel needed 98 instead of 182 ms for 1 GB and 4.8 instead
  of 8.6 ms for 48 MB. NVIDIA needed 1458 instead of 184 ms for 1 GB over the bus, so one copy has to stay there.

The ideas:

- **Export and small pictures**: `m_pixels` goes to staging and then to main memory. A result buffer that the processor can read would save one copy.
- The photo and the images between the steps should stay images with optimal tiling. Reading neighbours is faster that way, also with shared memory.
