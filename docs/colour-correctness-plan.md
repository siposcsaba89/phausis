# Plan: correct colours and quantities for professional use

Written on 2026-12-28. K1 and the white level for each camera are built, see [implementation-notes.md](implementation-notes.md). It is the result of three reviews of the raw development code: two by one
reviewer, then an independent one that judged the code first and this plan second, and a discussion of every point where they
disagreed. The code was read and the matrices and constants were calculated again; nothing was built, run or measured on photos.

The yardstick is the science, not agreement with the DNG SDK or any other program:

- linear light stays linear, and a number with a unit means that unit;
- a result does not depend on an arbitrary choice, such as the working primaries;
- a colour that fits into two output spaces comes out the same in both;
- data from a file is read as its format defines it.

There is no scientifically correct tone curve. It is a rendering for a display. What can be asked of it is the list above.

Short answer: the colorimetric core is right. Around it, black, zero, clipping and the tone step have errors, and some file
data is ignored. Almost every fix changes pictures, so all of it belongs before the first public release.

## 1. What was checked and is right

| Part | How it was checked |
|---|---|
| sRGB at D65 and D50, ProPhoto, Adobe RGB, the Bradford matrix and its inverse, the numbers in the ICC profile | Calculated again |
| Camera to XYZ: colour matrix and forward matrix path, analog balance, camera calibration, weights in 1/T, direction of every adaptation | Calculated again |
| Temperature and tint from xy and back (Robertson) | Read |
| White balance before demosaicing | Read |
| Reducing the size by area averages on linear camera values, before colour and tone | Read |
| Vignetting gain on linear values | Read |
| Hue-sat tables with linear encoding: cyclic hue, clamped saturation and value | Read, as the format defines |
| sRGB curve in kernels, shader, ICC writer and reader; luminance weights in each space | Read |
| Saturation as distance from grey at constant luminance in linear light | Read |
| From the colour step on everything is 32-bit float, the export is rounded once | Read. The photo itself and the detail work are 16-bit integers |
| JPEG 4:4:4 with profile and EXIF ColorSpace, 16-bit TIFF with profile | Read |
| The look fitter fits in display values with a robust loss | Read. Sound, but see E13 |

Not checked line by line: the index arithmetic of `demosaic_xtrans.cl`, the inside of `detail_dct.cl`, `retouch.cl`, the alignment
code of the look fitter.

## 2. Errors by the science

| # | Finding | Where | Effect |
|---|---|---|---|
| E1 | One black level for the whole sensor. Native files average the four values; DNG reads only the first value and the first entry of the row and column lists | `rawio/native_photo.cpp:185`, `rawio/dng_photo.cpp:196-200`, `CVLight/rgb_linearize.cpp:10`. The same mean is read again in `lookfit/raw_planes.cpp:48`, `analysis/sensor_cells.cpp:23`, `render/fringe_measurement.cpp:343`, `CVLight/cv_light.cpp:93` | Dark greys are not grey. Panasonic, phone DNGs |
| E2 | Two white levels. Without highlight repair the photo is scaled to the nominal white although the real clip level is known and can be lower | `render/napalm_gpu.cpp:326`, `highest_value.cpp:47` | Blown areas turn magenta. Files whose white is `2^bits - 1` |
| E3 | Exposure is not a factor of 2 per EV. Above 0 the black point is a share of the raw white, not of the exposed white: +3 is 3.05 stops and cuts 4 % of the range to black, +6 is 6.55 stops and cuts 32 %. Below 0 it is a curve without a camera look and a factor with one | `color/profile.h:51-62`, `CVLight/kernels/colour_steps.h:152`, `tone_steps.h` `exposureTone` | The number shown is not the unit shown, and the same number gives two pictures |
| E4 | The toe of the black point, the standard curve and all clips work on each channel alone: `toProPhoto` clamps to 0..1, `exposureRamp` bends each channel, `standardTone` curves each channel, `toScreenColour` clamps each channel | `colour_steps.h:479`, `tone_steps.h:63,183` | Hue and saturation change by amounts that depend on ProPhoto, an arbitrary choice. Orange moves to yellow, strong colours change hue at the edge of the output space |
| E5 | Values below black are cut right after demosaicing, before every later average and before the colour matrix | `demosaic_dfpd.cl:415`, `demosaic_xtrans.cl:251`, `detail.cl:441`, the 16-bit photo image | The mean of noise around black is no longer 0, so black is lifted and tinted. Today the black point hides it. After E3 is fixed, +3 EV at ISO 6400 shows magenta shadows |
| E6 | Blown areas are stored as white in the as-shot white balance. Another white balance with a negative exposure leaves a colour cast in them | `colour_steps.h` `clipToWhite`, `render_setup.cpp:153` | Tinted whites, about 6 % for a white balance 20 % away |
| E7 | DNG data that is not read: `GainMap` and every other opcode of lists 1 and 2, most of list 3, `AsShotWhiteXY`, `BayerGreenSplit`, a third light source. A DNG that is not scene-referred gets the scene curve | `rawio/dng_photo.cpp` | Colour shading and dark corners in phone DNGs, 5500 K for files with a white point, rendered data rendered twice. Nothing is reported |
| E8 | A DNG profile is half used: its matrices and tables, but not its tone curve and `DefaultBlackRender`. A look table is then paired with a curve it was not made for | `dng_photo.cpp` `readProfile` | Neither the maker's rendering nor a neutral one. A profile for reproduction work with a straight curve gets an S-curve |
| E9 | The "Built-in" matrix of the Canon 77D, 800D and 700D was fitted to the pictures the camera stores, not to a chart, and is marked as not approximate | `native_photo.cpp:23`, `rawdecode/cr2_colour_data.cpp:91`, `tools/profile_fit` | Canon's picture style under the name of colorimetry |
| E10 | The noise figures of the Canon 77D, by ISO number, are used for every file without a DNG noise profile | `render/noise_model.cpp:23`, `detail_settings.cpp:20` | Sensors differ by a factor of 2 and more at the same ISO, so noise reduction is too strong or too weak |
| E11 | Two filters use fixed numbers on values before exposure, so the result depends on how the photo was exposed | `light_base.cl:6`, `demosaic_xtrans.cl:21,25` | A photo three stops under and pushed gets other highlights and shadows, and coarser X-Trans detail, than the same scene exposed normally |
| E12 | Kelvin of native files. One daylight matrix for both temperatures where a listed matrix exists (NEF, ORF with a file matrix, RAF and RW2 without presets). With fewer than two presets and no listed matrix every light reads 5000 K | `native_photo.cpp:134-151` | The number is not the colour temperature of the light |
| E13 | The look fitter reads the raw file on its own path, with the mean black and the nominal white | `lookfit/raw_planes.cpp` | E1 and E2 are baked into fitted looks. They must be fitted again after K1 |
| E14 | `CCT2xy` gives (0, 0) outside 1600 to 20000 K | `color/conversion.cpp:79` | Nothing today |

Confirmed and fixed in K1: many saturated hot pixels in a long exposure could move the measured clip level above the real one, so real
blown areas go unrepaired (`highest_value.cpp`). X-Trans has no limit for hot pixels (`detail.cpp:316`).

## 3. Missing for professional work

| # | Finding |
|---|---|
| M1 | Files hold only sRGB colours, also 16-bit TIFF |
| M2 | The curves of a monitor profile are not used, only its primaries. Known as package M3 of [colour-output-plan.md](colour-output-plan.md), with three corrections in K8 |
| M3 | DNG tables with sRGB encoding are not read. Skipping them is honest, but a file with only such a profile does not open |
| M4 | No rendering without any look, and so no way to measure the colour accuracy of a camera profile |
| M5 | No dither when 8-bit values are made |

## 4. Choices of look, not errors

Listed so that nobody "fixes" them: the size of the default black point and the shape of the standard curve; the strengths of
contrast, highlights, shadows, whites, vibrance; sharpening on the root of the brightness; highlight repair and the removal of
purple fringes, which are estimates; Bradford for the change of white; light sources of calibrations as black bodies. The `chad`
tag is missing in the sRGB profile, but a version 2 profile with a D50 white and adapted primaries is consistent.

## 5. Decisions for the owner

Each has one recommendation that both reviewers agree on after the discussion.

| # | Question | Recommendation | What the owner must know |
|---|---|---|---|
| D1 | What is exposure? | A pure factor of 2 per EV on linear light, in both directions and on both tone paths | Below 0, blown areas turn grey where the photo has no data above white. A way to keep them white was looked for and rejected: any curve that does it makes the unit untrue again, and a mask of blown pixels gives a white island with a hard rim. Highlight repair is the tool |
| D2 | What is the black point? | A neutral amount of light taken away after the exposure, as a share of the exposed white: `(v - b) / (1 - b)` on all three channels. It models flare. The soft toe becomes one gain from the luminance | Taking the same amount from every channel does not depend on the working space. A gain instead would not: it keeps the colour of dark tones that flare has washed out |
| D3 | How does the standard curve treat colour? | One gain for all three channels, from the curve applied to the luminance Y. Luminance is the only brightness with a physical meaning and without primaries | Pictures get flatter in colour, because the per-channel curve added saturation in the middle tones. One fixed saturation factor in the standard rendering replaces it, set once by eye and declared a look. Strong bright colours get paler earlier: a full sRGB red comes out salmon. This needs the owner's eye more than anything else here |
| D4 | How do colours get into the output space? | Once, at the end, in the output space: less chroma at the same lightness and hue in Oklab, with a soft knee, until the colour fits. Lightness above white is white | It replaces the fade to white, the clip of each channel and the clamp in `toProPhoto`. Oklab is a fit to how hue is seen, not physics, but a line to grey in linear RGB turns blue purple. Light of blue and violet LEDs can have a luminance near 0 in a camera matrix and needs a guard, or it becomes a black hole |
| D5 | What does an embedded DNG profile mean? | Two choices, never a mix. "As its maker rendered it": matrices, both tables, its curve, its black, applied the way the format defines. "Colorimetric": matrices and the calibration table only, with our curve. The first is the default for a DNG | This is reading a file, not copying a pipeline. Some makers put look into the calibration table; that cannot be seen from outside |
| D6 | Canon 77D, 800D, 700D | Mark "Built-in" as approximate now. Replace the matrix when a chart photo exists | The camera looks of these three depend on that matrix and are fitted again then |
| D7 | Kelvin of native files | Colour matrices from the camera's tungsten and daylight presets wherever both exist. Parse the presets of Nikon files | Saved custom white balances of native files then show another picture for the same number. As-shot pictures stay the same: with a forward matrix the colour matrix cancels |
| D8 | File colour spaces | sRGB and Display P3 as planned, plus Adobe RGB, and ProPhoto for 16-bit TIFF | [colour-output-plan.md](colour-output-plan.md) left the last two out |

## 6. Packages

In this order. K1 and K3 to K6 change pictures: each raises `IMAGE_VERSION` and gets new reference images. `checks.cpp:68` accepts
only `process_version` 0 today, so nothing has to be kept.

### K1. Levels (E1, E2, E13)

**Done on 2026-12-28**, except fitting looks again. What was different from the plan:

- Most makers store the four blacks by colour (red, green beside red, green beside blue, blue), not by place. `rawdecode` puts them in place now.
- The effect of E1 is small in the files at hand: 1 to 3 raw steps between two blacks, and none in the DNG files of the owner (141 of 1687 looked at).
- `linerize()` in `CVLight/cv_light.cpp` had no caller and is removed.
- The suspicion about hot pixels at the end of section 2 is true: they hid the real clip level in 7 of 533 photos of the owner.
- Only the looks of Olympus and OM System can contain E1 or E2. The Canon CR2 and Sony ARW photos looked at have four equal blacks
  and never clip below their white level.

- `color::LinearizationInfo` gets the black of each place in the repeat pattern and the lists for rows and columns. Native files
  pass `rawdecode::Info::black`; DNG reads all of `fBlackLevel` and both lists. X-Trans needs the place of each black.
- All four lineariser kernels move each sample by its own black minus the mean, before the clamp. One scale for all channels,
  from white to the largest black. Everything behind the lineariser keeps one black.
- The four other readers of raw samples named under E1 use the same function.
- One white for both highlight paths: the smaller of the nominal white and the measured clip level.
- Fit the camera looks again: open, needs the photo database. Only Olympus and OM System, see above.
- Tests: a synthetic mosaic with four blacks and a grey scene gives equal channels. A blown area below the nominal white is
  neutral with highlight repair off.

**White level for each camera, decided and done on 2026-12-28.** Two numbers that K1 still mixed:

- **The scale S:** what counts as white. One for each camera and kind of raw file (bits), never from the content of a photo and never for
  each ISO, because the light meter puts middle grey at a fixed share of the nominal range. It is the lowest level at which the camera is known to
  clip, measured from sample files, else the white level of the file.
- **The threshold T:** what counts as blown. Measured in each photo for each colour of the mosaic, and the lowest one is used for all.
- When T is below S, the camera is not in the list or the list is wrong. Then this photo is scaled to T, and the log says so. This is
  the only place where the brightness of a photo depends on its content.

### K2. A straight rendering and the chart check (M4)

Before the rest, because it measures the rest.

- A rendering for developers: matrices only, no tables, no black, no curve, no baseline exposure, float XYZ read before any fit
  to an output space.
- A tool in `tools/reference` reads the 24 patches of a ColorChecker photo, fits one exposure factor, and reports Delta E 2000
  for each patch against the published values.
- It is a check with a tolerance, not a proof: it measures the profile, the lens and the light together. A matrix profile reaches
  a mean of about 3. Gross errors show clearly.
- It is invalid when: the patches are read from sRGB values (cyan is outside sRGB); the chart is lit unevenly or has flare; the
  reference values are for the other chart version (before or after 2014); the white patch is clipped; vignetting is not
  corrected. It tests daylight only.
- Needs from the owner: one chart photo per camera, in even daylight.

### K3. Exposure, black and zero (E3, E5, E6; D1, D2)

One package, because fixing the exposure is what makes E5 visible.

- Exposure is `2^exposure` on the linear colour, on both tone paths. `exposureTone` and `exposed` go away.
- Black as in D2, after the exposure. `calculateBlack` no longer depends on the white of the ramp.
- The baseline exposure of a file is limited to what the photo has above white. It is a hint without a unit, so no number shown
  becomes untrue, and files do not open with grey blown areas.
- The photo image and its halves keep a black level P: they store `P + (1 - P) * value`. Written by the two demosaic kernels,
  `detail_finish` and `half_size_kernel`; taken off at every read in `colour_steps.h`, in `light_base_reduce`, in the probe of the
  white balance picker and in `detail.cl`'s clamp. P is 0 for linear DNGs. Read `retouch.cl` first: if it matches by ratios it
  needs P taken off too.
- The alpha of the photo image, always 1 today, holds how much of a pixel is blown. Highlight repair already calculates it.
  It makes blown pixels neutral in the white balance of the render, and it can drive a clipping display. It is never used to
  keep them white.
- The description of `exposure` in `core/param_list.cpp`: stops of light, +1 doubles it.
- Tests: a grey ramp has twice the linear value at +1 and half at -1, with and without a look and with any black. A dark flat
  area with noise has the same mean at 100 % and reduced to a quarter.

### K4. Tone curve and one way into the output space (E4; D3, D4)

- `standardTone`: gain = curve(Y) / Y, on all three channels. The fixed saturation factor of D3 through `withSaturation`.
- One function replaces `fadeToWhite`, the clamps of `toScreenColour` and the clamp of `toProPhoto`: to the output space, from
  D50 to D65 with Bradford, to Oklab, chroma down with a knee until it fits, back. With the guard of D4.
- `applyLight` uses the same brightness, so contrast and whites agree with the curve.
- The user's curve stays last and per channel on the encoded values. It is the user's own tool.
- The camera looks are fitted to today's steps before the look curve. Check on the look photos whether the fit holds, or fit again.
- By eye: twelve photos before and after. Skin, sky, sunsets, strong single colours, and a photo of stage light.
- Tests: patches of one chromaticity and rising brightness keep their xy up to the knee. A colour inside both sRGB and Display P3
  gives the same XYZ in both files. A colour outside comes out with the Oklab hue and lightness it went in with.

### K5. DNG files read as defined (E7, E8, M3; D5)

- `GainMap`: late, in `readCorrected` beside the vignetting gain, one gain per channel from a small float image read at the
  place of green. Detection of clipping and the noise model stay on raw values, and the 16-bit image needs no room above white.
  If the two green maps differ by more than about 0.5 %, the photo gets the note below.
- Every opcode of lists 1 to 3 that is not applied and not marked optional: a visible note on the photo. Never silently.
- `AsShotWhiteXY`. Not scene-referred: no curve, no black.
- Tables with sRGB encoding: the value is encoded before the table is read and decoded after the scale.
- The two renderings of D5 as two profile entries. `CameraProfile` gets the curve, the black rule and the encoding of each table,
  all in `contentId`.
- Tests: a gain of 2 in one corner doubles the linear value there. One DNG per kind of data.

### K6. Numbers that must be honest (E9, E10, E11, E12, E14; D6, D7)

- The three Canon models: approximate.
- Noise: figures per camera where the file has none, at least per sensor size, from the noise that `render/noise_model.cpp`
  can measure on the photo itself. Until then the description says the figures are those of one camera.
- `SMALLEST_VARIANCE` of the light base and the two noise numbers of the X-Trans demosaic take the exposure and the noise model
  of the photo instead of fixed numbers.
- Kelvin as in D7. `CCT2xy` clamps its range.
- Test: the daylight and tungsten presets of a sample file come back as their temperatures.

### K7. Colour spaces of files (M1, M5; D8)

Packages W1 and W2 of [colour-output-plan.md](colour-output-plan.md), wider:

- The request names the space: a matrix, an encoding curve, luminance weights. Display P3 uses the sRGB curve, Adobe RGB a
  power of 563/256, ProPhoto a power of 1.8 with its linear start. K4's function works for each.
- The ICC writer takes primaries, white and curve, and writes the `chad` tag.
- ProPhoto only as 16-bit TIFF. Photos with a camera look stay sRGB and say so.
- Dither for 8-bit files.
- Test: each profile read back has its primaries; a strong red differs between the spaces and a grey does not.

### K8. Curves of the monitor (M2)

Package M3 of [colour-output-plan.md](colour-output-plan.md), with three corrections to its description:

- The shortcut for greys in `to_screen.glsl` must go. With the curves of a profile a grey changes its numbers, and leaving it
  gives a jump between grey and nearly grey pixels. "Greys keep exactly their numbers" is then no longer true.
- A table of 1024 values indexed by linear light is too coarse near black: for gamma 2.2 its first step spans 11 of 255 codes.
  Index it by the square root, or calculate parametric curves directly.
- Dither is needed, not optional: 8 bits in and 8 bits out through another curve gives bands in the shadows.

## 7. Order and size

| Package | Size | Needs |
|---|---|---|
| K1 | Small | Done |
| K2 | Small | Chart photos from the owner |
| K3 | Medium | D1, D2 |
| K4 | Medium in code, large in looking | D3, D4. Right after K3, one round of new reference images for both |
| K5 | Medium | D5, sample DNGs with gain maps |
| K6 | Medium | D6, D7 |
| K7 | Large | D8, after K4 |
| K8 | Small | After K7 or alone |

## 8. Open questions

- How often do the owner's files have a negative baseline exposure?
- Do hot pixels really reach above the white level? Yes, see K1.
- Which white balance presets does each file parser deliver?
- Is the zero bias of E5 visible at high ISO on a real photo once K3 is in? The calculation says yes at +3 EV and ISO 6400
  without noise reduction, and no at ISO 100.
