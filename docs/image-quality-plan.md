# Plan: noise, sharpness, lenses and the missing controls

Written on 2026-12-23 after a review. Nothing here is built yet. Times are estimates, not measurements.

## One image with all detail work

Order: repair hot pixels on the mosaic, demosaic, noise reduction, capture sharpening. The result is stored as the one full-size 16-bit image
that today holds the demosaiced photo, and the halves are made from it. Colour, tone and export strips stay as they are.

- The small preview, the 100 % view and the export read the same pixels, so they agree without a second, weaker effect.
- Moving a slider for light or colour does not repeat the detail work. Changing a detail setting starts again from the demosaic.
- Only the making of this image needs tiles with a margin (64 pixels for five levels).
- A photo is first shown without the detail work, then replaced by the finished picture.
- The memory use on the GPU does not grow.

## Noise reduction

- After the demosaic, in camera RGB, split into brightness and two colour differences with the as-shot multipliers. So the image does not depend
  on the white balance of the user.
- Edge-avoiding wavelet with four or five levels, own code. Colour noise is smoothed strongly, brightness with soft thresholds.
- The strength follows the noise of the sensor: `NoiseProfile` of a DNG, else a table for camera and ISO measured once, else a general curve.
- Settings: mode (automatic or own values), brightness, colour. Automatic: colour always, brightness only from about ISO 800.
- Estimate: 50 to 100 ms for 24 MP on a GTX 1080, 0.5 to 2 s on integrated graphics, once for each photo and change of a detail setting.

An AI version may come later. It also runs once per photo, only when the user asks for it, and its result takes the
place of the normal noise reduction in the detail image. It can take minutes, so unlike the detail image its result
is stored on disk, with the version of the model.

## Sharpening

- Unsharp mask on the brightness with a small radius, less in flat areas, without halos (limited to the values around).
- Settings: amount, radius, masking. A modest default, because the JPEGs of cameras are sharpened too.
- Output sharpening for the size of an export comes later.

## Lens corrections

- Distortion and colour fringes are part of `Geometry`, so the photo is still resampled only once. The crop shrinks to the valid area.
- Vignetting is a gain by the distance from the centre, after clipping to white.
- Sources: first the opcodes in a DNG, then the Lensfun data. Data embedded by Sony comes later.
- Three switches, on when there is data for the lens.

## Saved edits and reference images

- Each new stage can be switched off. With all of them off, the present reference images must stay bit-identical.
- A saved edit keeps the defaults of its version (`process_version`). A photo without edits gets the newest ones.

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
| A9 | `rawio` reads `NoiseProfile`, opcodes and lens identifiers | |
| A10 | Tool that measures the noise of a camera, table for the 77D, detection of hot pixels | P1 |
| A11 | Reader for the Lensfun data | |
| B7 | The detail image, switches, progressive preview | P1 |
| B8 | Colour noise | B7, A10 |
| B9 | Brightness noise. First one shared layout for the sliders of the panel and of the crop tool | B8 |
| B10 | Capture sharpening with its default | B8 |
| B11 | Contrast, highlights, whites, blacks, saturation, vibrance | |
| B12 | Distortion and colour fringes, bicubic resampling | A9, A11 |
| B13 | Vignetting | B12 |
| B14 | Rebuilding clipped highlights | |

P1 passes when, for a photo at high ISO, noise in flat areas is at or below the JPEG of the camera and fine detail is at or above it.

## Also missing

Needed before serious use by others: the packages above, colours for the profile of the monitor, before/after view, presets, removing dust spots, CR3
and NEF files, 16-bit TIFF export. The JPEGs of cameras are also changed by Canon's Highlight Tone Priority and Auto Lighting Optimizer and by
Sony's DRO. A photo taken with them does not match its JPEG yet.

Clearly better: gradients, radial areas and brushes, single colours, clarity, dehaze, black and white, colour grading, vignette, grain, virtual
copies, comparing two photos, search and filters, keywords and copyright, X-Trans, correcting falling lines.

Later or never: AI masks, soft proof, printing, watermark, GPS, import from a card, tethering, HDR merge, panorama.
