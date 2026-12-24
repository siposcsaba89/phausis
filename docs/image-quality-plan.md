# Plan: noise, sharpness, lenses and the missing controls

Written on 2026-12-23 after a review. The new demosaic, noise reduction and sharpening are built. Times are estimates, unless the text says measured.

## One image with all detail work

Built. How it works in detail is in `implementation-notes.md`.

Order: repair hot pixels on the mosaic, demosaic, brightness noise, colour noise, sharpening, grain. The result is stored as the one full-size 16-bit
image that before held the demosaiced photo, and the halves are made from it. Colour, tone and export strips stay as they are.

- The small preview, the 100 % view and the export read the same pixels, so they agree without a second, weaker effect.
- Moving a slider for light or colour does not repeat the detail work. Changing a detail setting starts again from the linear mosaic, which stays on
  the GPU, so the file is not read again.
- Only the making of this image uses tiles, with a margin of 96 pixels for the block filter and the fine colours. The coarse colours are smoothed on
  an image of the whole photo in 1/8 of its size.
- Each tile is a step of its own, so the preview can run in between.
- A photo is first shown without the detail work, then replaced by the finished picture. Exports wait for it. Thumbnails take what is there.
- The memory on the GPU grows by 2 bytes for each pixel, and by about 420 MB while the work runs (measured for 24 MP).

## Noise reduction

Built.

- After the demosaic, in camera RGB, split into brightness and two colour differences with the as-shot multipliers. So the image does not depend
  on the white balance of the user.
- Brightness first: overlapping blocks of 8 x 8 pixels with a cosine transform (DCT) in two passes, on the square root of the brightness, in three
  sizes. It replaced the wavelet of the first plan, because the prototype was better with it. A part of the removed noise comes back as fine grain.
- Colour second, because it uses the cleaned brightness: edge-avoiding wavelet with seven levels. Own code.
- Values below black stay until the noise is reduced.
- The strength follows the noise of the sensor: `NoiseProfile` of a DNG, else a table for the ISO measured on the 77D, which is also the general
  curve for other cameras. What the demosaic makes of this noise is measured when it is first needed, by sending flat noisy patches through the
  real kernel.
- Settings: mode (automatic, own values, off), brightness, colour.
- Measured: 0.42 s for 24 MP on a GTX 1080, about half of it in the block filter. Integrated graphics were not measured.

An AI version may come later. It also runs once per photo, only when the user asks for it, and its result takes the
place of the normal noise reduction in the detail image. It can take minutes, so unlike the detail image its result
is stored on disk, with the version of the model.

### Result of the prototype (P1, 2026-12-23)

Tried on crops of eight photos of the 77D, ISO 100, 3200 and 6400, against the JPEG of the camera. Colour noise was at or below the JPEG in nearly
all, fine detail about equal or better where it was measured. Brightness noise was about equal at ISO 6400; at ISO 3200 one photo was better and one
(1369) worse, so P1 did not pass there. Open: single dark specks in skin and dark areas, to be solved in B9. Not tried: other cameras, ISO 200 to
1600, whole photos, strongly brightened shadows, the speed on a GPU. Formulas, values and pictures are in `D:\Projects\noise_test` (`report.md`,
`nr2.py`, `core.py`, `cmp.py`), outside git because of the private photos.

## Sharpening

- Built: unsharp mask on the clean brightness with a small radius, less in flat areas, without halos (limited to the values around).
- Setting: the amount. Its default is weaker at high ISO. Radius and masking are constants, sliders for them would crowd the panel.
- Output sharpening for the size of an export comes later.

## Lens corrections

- Distortion and colour fringes are part of `Geometry`, so the photo is still resampled only once. The crop shrinks to the valid area.
- Vignetting is a gain by the distance from the centre. White stays white, because the final clip comes after it.
- Sources: first the opcodes in a DNG, then for the fringes a measurement on the edges of the photo itself, then the Lensfun data. Data embedded by
  Sony comes later.
- A switch for each correction, on when there is data for the lens.
- Built. How it works, measurements and limits are in `implementation-notes.md`.

## Demosaic

Built. Measurements are in `implementation-notes.md`. Decided by the owner on 2026-12-23 after a comparison of methods: DFPD stays, with two changes.

- The mosaic is multiplied by the as-shot multipliers before the demosaic, and they are divided out before writing. Never the white balance of
  the user, so the demosaic still runs once per photo. The largest multiplier is scaled to 1, because the local values are 16-bit integers.
  A photo without as-shot values uses the daylight of its own profile.
- The hard choice between the two directions becomes the weight dv^2 / (dv^2 + dh^2). It fits into the memory of the mask.

Measured in Python on two ISO 100 photos of the 77D, halved and made into a mosaic again, with added noise (PSNR clean / ISO 3200 / ISO 6400):
42.0 / 31.6 / 28.8 today, 48.1 / 34.2 / 31.3 with both changes. RCD was about 0.5 better with noise, but its known code is GPL-3, so it is
not used. There is no refining step: after the noise reduction it made no difference.

The noise at green and at red and blue sites changed with it, so the noise model must be measured with the new demosaic. Still to check: photos of
other cameras, speed on integrated graphics.

## Saved edits and reference images

- The new demosaic replaces the present one without a switch and gets its own commit and its own new reference images, as the image fixes did.
- Each stage after it can be switched off. With all of them off, the reference images of the new demosaic must stay bit-identical.
- An edit that was saved before the detail settings existed has none of them, and is loaded with all of them off. A photo without edits gets the
  defaults. `process_version` stays 0 for this: the architecture keeps 1 for the first public release, and older builds refuse other numbers.
- The new demosaic changes old edits too, because it has no switch.

## Licences

- Lensfun library: LGPL 3. We read the data with our own code and do not use the library.
- Lensfun data: CC BY-SA 3.0. Ship the XML files unchanged, with attribution and licence, and without technical protection.
- DNG: a notice about the Adobe licence is required in the program and the documentation.
- Adobe LCP files: no permission to pass them on was found. Not used.
- From memory only, to be checked before use: patents on the guided filter and on PatchMatch.
- Before selling, a lawyer should check all of this.

## Packages

| # | Package | Depends on |
|---|---|---|
| P1 | Prototype of noise reduction and sharpening on the CPU in Python, compared with the JPEG of the camera | |
| A9, partly built | `rawio` reads `NoiseProfile`, opcodes and lens identifiers. Built: `NoiseProfile`, the opcode `WarpRectilinear`, the name of the lens, the opcode `FixVignetteRadial` | |
| A10, built | Tool that measures the noise of a camera, table for the 77D, detection of hot pixels | P1 |
| A11, built | Reader for the Lensfun data | |
| B7, built | The detail image, switches, progressive preview | P1 |
| B8, built | Colour noise | B7, A10 |
| B9, built | Brightness noise. First one shared layout for the sliders of the panel and of the crop tool | B8 |
| B10, built | Capture sharpening with its default | B8 |
| B11, built | Contrast, highlights, shadows, whites, blacks, saturation, vibrance. Design and result in `light-colour-plan.md` | B14 for data above white |
| B12, built | Distortion and colour fringes, bicubic resampling | A9, A11 |
| B13, built | Vignetting | B12 |
| B14, built | Rebuilding clipped highlights before the demosaic, exposure below 0 uses them | |

P1 passes when, for a photo at high ISO, noise in flat areas is at or below the JPEG of the camera and fine detail is at or above it.

## Also missing

Needed before serious use by others: the packages above, colours for the profile of the monitor, before/after view, presets, removing dust
spots, NEF files with High Efficiency compression, lens names of Nikon F lenses. The JPEGs of cameras are also changed by Canon's Highlight Tone Priority and Auto Lighting Optimizer and by
Sony's DRO. A photo taken with them does not match its JPEG yet.

Clearly better: gradients, radial areas and brushes, single colours, clarity, dehaze, black and white, colour grading, vignette, grain, virtual
copies, comparing two photos, search and filters, keywords and copyright, X-Trans, correcting falling lines.

Later or never: AI masks, soft proof, printing, watermark, GPS, tethering, HDR merge, panorama.
