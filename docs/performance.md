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
- `NapalmGpu::calculate` waits three times for each strip when it counts the histogram.
- `LosslessJpeg::decode` uses one thread.
- At rest in the gallery the program woke 191 times in 135 s before these changes, and 55 and 337 times in two runs after them, without a frame.
  The cause is not known.
- `pixellight_dev.exe --fake-renderer --check` fails at two checks and then hangs, before these changes too.
- `--graphics-memory` tells the program about less memory, but allocations do not fail.
- Never tested: full graphics memory, few processor cores, energy in watts.

## Copies on graphics chips that share the main memory

Nothing of this is built. **The numbers for "Picture into the window" are not reliable and decide nothing**: the test never filled the buffer it copied from,
it ran the copy alone and many times in a row, and it left out the other steps that writing straight into the image could save. To be measured again inside
PixelLight, for each slider step, in time and energy. A separate test program made only the copies, on a laptop with both chips, on
battery, three runs of 40 rounds (December 2026, medians in ms):

| Copy | Intel Arc Pro 140T | NVIDIA RTX PRO 1000 |
|---|---|---|
| Picture into the window, 1920 x 1200 / 4K, time of the chip | 0.3 / 0.9 | 0.13 / 0.5 |
| Opening, 48 MB: processor to staging + chip to its memory | 5.5-5.9 + 2.5 | 4.0-5.4 + 2.6 |
| Opening, processor straight into the memory of the chip | 4.7-6.3 | 7.5-7.7 |
| Export, 72 MB: chip to staging + processor to main memory | 3.7-4.3 + 7.0-7.5 | 4.7-4.9 + 7.5-7.9 |
| Export, processor straight from the memory of the chip | 7.2-7.5 | not possible |

- Intel's chip writes 48 MB in 2.0 ms instead of 0.6 ms into memory that the processor can read quickly (cached), so export would lose part of the 4 ms again.
- Not measured: energy, and kernels that write straight into the image of the window.

The ideas:

- **Every new picture**: the kernels write `m_pixels`, and `copyToImage()` copies it into the image of the window, 33 MB at 4K. Writing straight into a storage
  image, or a window that reads the buffer, would save this copy at each slider step and on every kind of chip. Probably the most useful one for energy.
- **Opening**: the processor copies the decoded sensor data (48 MB for 24 MP) into staging memory (`VulkanImage::write`), and the chip copies it into the image
  `mosaic`, which only `linearize()` reads. With shared memory the decoder could write into a mapped buffer that `linearize()` reads. This saves both copies,
  once for each opened photo.
- **Export and small pictures**: `m_pixels` goes to staging and then to main memory. A result buffer that the processor can read would save one copy.
- The photo and the images between the steps should stay images with optimal tiling. Reading neighbours is faster that way, also with shared memory.
