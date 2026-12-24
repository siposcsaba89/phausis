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

## Reading ahead: a design, not built

After an arrow key the next photo takes 285 ms to the first picture and 668 ms until it is finished. 190-250 ms of it is reading and decoding the file. A
draft needed about 300 lines, more than the limit of 200, so it was left out. The scheduler would not change:

- `ReadAhead` wraps the `model::PhotoSource` that the renderer reads from. It can hold one decoded photo (about 48 MB for 24 MP). Who asks for this photo gets
  it at once, once, if size and time of the file are the same. Everybody else goes to the wrapped source. Nobody waits for work that is not done.
- `NextPhoto` decides: after an arrow key, when the visible photo is finished and no job runs, it decodes the neighbour in the same direction on the background
  threads. It drops the photo in the gallery, in the other direction, when the filter or the folder gives another neighbour, and below 1 GB of free memory.
  It starts nothing without a power cable, which `idle_thumbnails.cpp` already asks.
- A key pressed while the neighbour is still being decoded decodes it a second time. That is the price of never waiting.
- Not measured yet: the gain, and the energy for photos that nobody opens.

## Open

- The colour fringes are measured before the first picture, 29-44 ms on 32 threads. Small processors need far longer.
- `NapalmGpu::calculate` waits three times for each strip when it counts the histogram.
- `LosslessJpeg::decode` uses one thread.
- At rest in the gallery the program woke 191 times in 135 s before these changes, and 55 and 337 times in two runs after them, without a frame.
  The cause is not known.
- `pixellight_dev.exe --fake-renderer --check` fails at two checks and then hangs, before these changes too.
- `--graphics-memory` tells the program about less memory, but allocations do not fail.
- Never tested: full graphics memory, integrated chips, few processor cores, energy in watts.

## Copies on graphics chips that share the main memory

Nothing of this is built. Measure on a laptop with an integrated chip first. How long `copyToImage` takes is not measured.

- **Every new picture**: the kernels write `m_pixels`, and `copyToImage()` copies it into the image of the window, 33 MB at 4K. Writing straight into a storage
  image, or a window that reads the buffer, would save this copy at each slider step and on every kind of chip. Probably the most useful one for energy.
- **Opening**: the processor copies the decoded sensor data (48 MB for 24 MP) into staging memory (`VulkanImage::write`), and the chip copies it into the image
  `mosaic`, which only `linearize()` reads. With shared memory the decoder could write into a mapped buffer that `linearize()` reads. This saves both copies,
  once for each opened photo.
- **Export and small pictures**: `m_pixels` goes to staging and then to main memory. A result buffer that the processor can read would save one copy.
- The photo and the images between the steps should stay images with optimal tiling. Reading neighbours is faster that way, also with shared memory.
