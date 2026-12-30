# Plan: correct colours and quantities for professional use

Written on 2026-12-28. K1, the white level for each camera, K3 and K6 are built, see [implementation-notes.md](implementation-notes.md). It is the result of three reviews of the raw development code: two by one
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
| M5 | No dither when 8-bit values are made. Done on 2026-12-30, see K7 |

## 4. Choices of look, not errors

Listed so that nobody "fixes" them: the size of the default black point and the shape of the standard curve; the strengths of
contrast, highlights, shadows, whites, vibrance; sharpening on the root of the brightness; highlight repair and the removal of
purple fringes, which are estimates; Bradford for the change of white; light sources of calibrations as black bodies. The `chad`
tag is missing in the sRGB profile, but a version 2 profile with a D50 white and adapted primaries is consistent.

## 5. Decisions for the owner

D1 and D2 were accepted on 2026-12-28, as changed by a review of the same day. D3 and D4 were tried and rejected on the same day, see K4. D5 to D8 were accepted as recommended, also on 2026-12-28.

Each has one recommendation that both reviewers agree on after the discussion.

| # | Question | Recommendation | What the owner must know |
|---|---|---|---|
| D1 | What is exposure? | A pure factor of 2 per EV on linear light, in both directions and on both tone paths | Below 0, blown areas turn grey where the photo has no data above white. A way to keep them white was looked for and rejected: any curve that does it makes the unit untrue again, and a mask of blown pixels gives a white island with a hard rim. Highlight repair is the tool. **Accepted.** Exposure below 0 still uses the light above white first. No shoulder comes by itself. The slider Whites brings grey blown areas back to white, see K3 |
| D2 | What is the black point? | A neutral amount of light taken away after the exposure, as a share of the exposed white: `(v - b) / (1 - b)` on all three channels. It is a black of the display, not a model of flare. Near black it becomes a soft toe with one gain, see K3. **Accepted** | Taking the same amount from every channel does not depend on the working space. A gain instead would not: it keeps the colour of dark tones that flare has washed out |
| D3 | How does the standard curve treat colour? **Stays on each channel as it is, see K4** | One gain for all three channels, from the curve applied to the luminance Y. Luminance is the only brightness with a physical meaning and without primaries | Pictures get flatter in colour, because the per-channel curve added saturation in the middle tones. One fixed saturation factor in the standard rendering replaces it, set once by eye and declared a look. Strong bright colours get paler earlier: a full sRGB red comes out salmon. This needs the owner's eye more than anything else here |
| D4 | How do colours get into the output space? **Stays as it is, see K4** | Once, at the end, in the output space: less chroma at the same lightness and hue in Oklab, with a soft knee, until the colour fits. Lightness above white is white | It replaces the fade to white, the clip of each channel and the clamp in `toProPhoto`. Oklab is a fit to how hue is seen, not physics, but a line to grey in linear RGB turns blue purple. Light of blue and violet LEDs can have a luminance near 0 in a camera matrix and needs a guard, or it becomes a black hole |
| D5 | What does an embedded DNG profile mean? | Two choices, never a mix. "As its maker rendered it": matrices, both tables, its curve, its black, applied the way the format defines. "Colorimetric": matrices and the calibration table only, with our curve. The first is the default for a DNG | This is reading a file, not copying a pipeline. Some makers put look into the calibration table; that cannot be seen from outside |
| D6 | Canon 77D, 800D, 700D | Mark "Built-in" as approximate now. Replace the matrix when a chart photo exists | The camera looks of these three depend on that matrix and are fitted again then |
| D7 | Kelvin of native files | Colour matrices from the camera's tungsten and daylight presets wherever both exist. Parse the presets of Nikon files | Saved custom white balances of native files then show another picture for the same number. As-shot pictures stay the same: with a forward matrix the colour matrix cancels |
| D8 | File colour spaces | sRGB and Display P3 as planned, plus Adobe RGB, and ProPhoto for 16-bit TIFF | [colour-output-plan.md](colour-output-plan.md) left the last two out |

**D5, "Natural", accepted and built on 2026-12-28.** Every profile of a DNG file without a ProfileToneCurve gets a second entry "Natural": the same colours, but no tone
curve and no default black. The standard look stays the default, except for the Pro mode of Samsung phones: Make is samsung, LinearRaw with three values per pixel, no
ProfileToneCurve, no ProfileGainTableMap and a total BaselineExposure of 0. The number of values per pixel alone never decides.
**This rule is provisional** until 8 to 10 varied photos in daylight confirm it; so far it rests on one photo in artificial light. It is `startsNatural()` in `rawio/src/dng_photo.cpp`.
Applying the file's own curve is another step.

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

**Done on 2026-12-28.** The rules:

- **Exposure** is `2^exposure` on the linear colour, on both tone paths. Negative exposure still opens the light above white that highlight
  repair has rebuilt (`darker` and `limit` in `whiteSetup()`), so rebuilt areas become white before they become grey.
- **The baseline exposure of a file** can make a photo darker only as far as repaired highlights can reach above white. This room comes from
  the as-shot multipliers alone. It does not depend on the content, on the white balance of the edit or on whether the repair is on,
  because none of them may change the brightness.
- **One number**, `RenderSetup::blown`: where the white of the camera lies after S, baseline and exposure. `clipToWhite` uses it.
  A display of blown areas must use it too.
- **Black** `b` is a share of the exposed white and is taken from all three channels alike: `out = k * (c - a)`, with
  `n` the amount of light, `r = min(b / 2, (1 - b) / 16)`, `t = (n - b + r) / 2r`, `a = b * smoothstep(t)`,
  `toe = r * t^2 / (1 - b)` and `k = toe / (n - a)`. From `n = b + r` up this is exactly `(c - b) / (1 - b)`, below `b - r` it is 0. Value and
  slope fit at both ends. `n - a` is never 0 between them, and `b <= 0` never goes that way. A negative `b` (Blacks above 0) adds
  the same light to every channel.
- `n = (X / Xw + Y + Z / Zw) / 3` with the white of ProPhoto, not Y, because Y makes dark blue black. It is calculated without negative
  channels: sodium light has such a strong negative blue in ProPhoto that lamps turned black.
- The brightness of the area around, for highlights and shadows, goes through the same exposure and the same black.
- **Whites above 0**, decided by the owner after D1: +100 reaches at least as far as before (1.2^3), and further where exposure or a file has made
  blown areas grey, up to `1 / blown` and at most 8 (-3 EV). It is the same gain from the brightness as before,
  `whitesGain()` in `tone_steps.h`: on the cube root `1 + W * sqrt(1 + m^2) * min(v / v_blown, 1)^2` with `m = (1 / v_blown - 1) / 0.2`.
  The root of the squares makes the strength grow smoothly with the exposure and is never less than what is needed. Where blown is white already,
  `m` is 0 and the slider is the old one over its whole range. It depends on S, baseline and exposure only, not on whether a photo has
  blown pixels. Its price is in the middle tones: +100 makes middle grey 0.26 EV brighter at exposure 0, 0.78 EV at -2 EV and
  1.2 EV at -3 EV. Whites at 0 and below did not change. A curve that lifts only the brightest tones would give a hard rim.
- **The photo image** stores `P + (1 - P) * value`, P = 4096 / 65535, also in its halves. It is 0 for linear DNGs.
- **Its alpha** is the share of a pixel that has a colour, 1 minus the share that was blown in every channel. The rest becomes neutral in the
  white balance of the render, before any average.
- **Negative channels** stay up to the last step to the screen colours. The tables for hue and saturation leave them out and add them again,
  and the standard curve is mirrored for them.

Steps on a square root: `rootOfBrightness` in `detail.cl` adds the offset of the noise model before the root, so it carries negative values.
`retouch.cl` uses a root with a sign, so that a repaired spot in a dark area keeps the mean of the noise. `light_base` cuts at 0,
because it only needs the brightness of a large area, but now after the three channels are added.

What the plan had wrong:

- "Highlight repair already calculates how much is blown": it does for single raw samples only, and neither the demosaic nor the detail work can pass
  it on. `highlight_mark` calculates it for the finished photo image, with the same rule.
- "One gain from the luminance" as the toe beside the same amount above it: the chroma would jump about 3 times.
- The limit of the baseline exposure "to what the photo has above white" would have taken the content and the white balance along.
- Values below black are cut in more places than named: the clamp of `toProPhoto`, the two tables, the last clamp of the colour
  kernels, `readCubic`, `applyLight` and `withSaturation`. The step against purple needs them cut and does it for itself.
- Colours outside of ProPhoto are no longer cut per channel, because the noise needs the same way. This is why a few pixels with a camera
  look change at the defaults: lamps and the sun. The look fitter never had this cut, so both now calculate the same.

For K4: `toProPhoto`, `exposed` and `applyLight` still cut each channel at white, and `toScreenColour` and `fadeToWhite` at 0.
The mirrored standard curve goes away with a gain from the luminance.

Open after a review of the before and after pictures (2026-12-28), to do before a public release, most important first:

1. Repair off and exposure below 0 without a look: blown areas are grey with an olive rim, a blown sky drifts to teal. `clipToWhite` cuts each
   channel alone, and pixels with one or two cut channels keep a false colour. Fade them to neutral, or calculate `highlight_mark` with the
   repair off too, counting any cut channel. **Done** in the colour step, from the values themselves, so no mask is needed: see implementation-notes.md.
   The blown core of the sun gets larger, because its former olive rim belongs to it.
2. Without a look, -2 EV makes shadows darker than before: in the picture with lamps pure black rose from 6 % to 16 %. The black of 0.5 % is
   taken after the exposure, so it is 2 % of the light there. **Done:** see the first step in K4.
3. Strong negative Blacks on dark saturated red and blue: speckled edges to black, because the toe is narrow. Try a wider toe or an amount
   of light from a slightly blurred picture.
4. Whites above 0 at a negative exposure brightens the middle tones by 0.6 to 1.05 EV, nearly like the exposure slider.
5. Without a look and with the repair on, the core of the sun is a flat 242 of 255 at -2 EV.
6. Noise reduction of cameras with small pixels is a little too strong: the water in the photo of the Fujifilm X20 loses its fine ripples. Lower
   the gain for brightness detail (`noise_model.cpp`), which is about 2.9 there. A missing crop factor (-1) needs a check of its own in `lens_list.cpp`.
7. A photo brightened by 3 EV with Highlights at -100 looks a little paler and flatter in the trees since K6. Tune `SMALLEST_VARIANCE` in `light_base.cpp`.

Not judged: moderate edits (-1 EV, Blacks -20 to -30), Blacks above 0, and pictures at full size.

### K4. Tone curve and one way into the output space (E4; D3, D4)

**First step, done: the default black follows the exposure.** Without a camera look `black()` is `0.005 * min(1, 2^exposure)` plus the part of the user. Only the
exposure of the edit counts, not the baseline exposure of the file. At 0 EV and above, and with a look, nothing changes. The part of the user stays a share of the
exposed white. Pure black at -2 EV: portrait in the forest 46 % before, 3 % now; foliage 16 and 2 %; lamps 15 and 4 %.

**Tried and left out.** The first plan for D3 and D4 did not survive a study: one saturation factor cannot replace the curve on each channel (1.36 times in the dark tones,
0.46 near white), and the exact hue in Oklab halves the colour of dark blues. Two other steps were built on the branch `tone-curve`, here and in CVLight, and judged on
real photos on 2026-12-28. The rule was that only what is clearly better goes in.

- **Keeping the hue in the curve on each channel:** better only in synthetic blue and green. In photos, bright blue sky drifts to lilac with the exposure, and the glow of
  sunsets goes from golden to peach. Without the part between red and yellow the sunset stays, but the sky still drifts.
- **To white in Oklab, for colours with a channel above 1:** bright red petals turn orange, and with highlight repair off a yellow ring appears around the sun.
- **A hue correction only for strong blue and violet light** waits until there are photos that need it. Try it on bright skies first.

Open: with highlight repair, `blown_sky` at -2 EV gets a pink sky and lilac fringes on the trees. This was so before K4.

#### Orange and deep blue (2026-12-30)

- **Orange turned pink** because the fade to white adds white light, and orange with white is pink. Saturated red, orange and yellow above white
  are now cut at white in each channel instead. `warmShare` in `tone_steps.h` gives the share. Built in, `IMAGE_VERSION` 28.
- Only `fadeToWhite` does this, not `whitened` in the colours of the camera: there, green sees red light too, so every red counts as orange, and
  brightened red glass turned orange and an orange turned yellow like a lemon. Without repaired highlights, it also brought back the yellow-green sky.
- Against **violet in deep blue**, lifting green where channels are below 0 was built and **rejected**: in 8 of 9 scenes our blue was already less violet
  than the one of the camera, and the lift moved it further away. The next section has the cure.
- Compared: 123 sample photos of many cameras, 115 of them with the picture of the camera. 107 do not change, the others get as close to the
  camera or closer. Then 21 pictures with exposure up to +2.5 and with highlight repair off. Of 247 reference images, 242 are identical, and the
  others differ in the brightest red of a rose and by single steps.
- The halo of 1192 is orange now, but still redder than in the picture of the camera (hue 45 against 69 degrees, before 37).

#### Lights with a colour that does not exist (2026-12-30)

- For nearly every camera, the matrix gives a pure blue signal a brightness below 0. Cobalt glass and blue LEDs reach that. The blue panes of 1192
  were partly violet, and without saturation they were black holes.
- `toExistingColour` in `colour_steps.h` brings colours beyond the triangle of ProPhoto back to its edge, softly from a saturation of 0.97 on. The blue
  of sRGB has 0.968 and stays. Below 0.01 it does less, so that noise near black does not become brighter.
- The bright violet panes are blue now, and grey without saturation. Of 23 other photos, 20 change in less than 0.02 % of the pixels.
- A review of the whole calculation found the matrices, the adaptation, the encoding and the ICC profile right. The missing dither for 8 bits (M5)
  is done, see K7. Still open from it: the standard curve in Rec.2020 primaries as an experiment, because in ProPhoto it turns bright blue towards violet. That is a
  matter of look: it also moves a bright sky towards cyan.

#### Coloured edges on fine details (2026-12-30)

- Two causes: the lens shifts red and blue (783: up to 1.3 pixels), and the demosaicing expects colours that fit together.
- **The shift is corrected in the Bayer pattern, before the demosaicing** (`detail_move_colours`), once for each photo. `DetailSettings::fringes` says
  that it is done, and `render()` then leaves out the late correction. X-Trans, photos without noise reduction and sharpening, and the quick first
  picture keep the late one. A measured shift is stored for the late correction, with 0.75 of its size, and is taken whole here.
- **Colours that stand alone are limited** (`detail_edges_clean`) to the third lowest and the third highest of nine pixels at a distance of 2, relative
  to the brightness. A plain median removes more, but also the colour of thin lines, and the plain difference that of small lights and stars.
- Strongly coloured pixels per 10,000, before and after: 783 5.3 to 1.3, 2469 1.4 to 0.2, 4649 3.5 to 0.2, 7820 43.5 to 2.6, 7762 8.0 to 0.6. Without
  known fringes: 828 110 to 59, 5491 172 to 45. The sharpness stays within 5 %. The export of large photos takes as long as before, because steps of
  the detail work no longer calculate borders of a tile that nobody reads.
- Rejected: the same median in `picture.cl` (it runs with every change of a slider), and storing a photo with the whole lens correction (a second
  resampling and 8 bytes for each pixel).
- Known limits: the mark for blown areas does not move with red and blue. The late correction uses data from the file or the lens list with its whole
  size, although 0.75 fits better there. A flat photo at high ISO with a large shift, and real photos of stars, were not looked at.
- Checked: 247 reference images, 195 identical and 5 close, the others differ in fine details and extreme colours as intended. 124 sample photos
  against beta 3, looked at where they differ most. `IMAGE_VERSION` 29. Not measured on a tablet.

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

**Part 1, done on 2026-12-28:** gain maps, the note, `AsShotWhiteXY`, noise profiles without noise of black, and `ProfileGainTableMap`. Image version 26.

What three photos of a Galaxy S25 show (two of Expert RAW, one of the Pro mode), compared with the reference renderer of the DNG SDK:

- They were read right. White balance, matrices and levels give the same picture as the SDK, on average within 1.5 of 255, when both use the same black. All four `GainMap` opcodes of each file are 1 everywhere and marked optional.
- **Yellow, too saturated and too bright in the Pro mode is our standard curve**, on each channel alone (D3). The file has no curve of its own, and the
  SDK gives the same yellow picture with its standard curve. Without a curve the SDK comes close to the JPEG of the phone: mean chroma in Oklab 0.042 against
  0.040, with the curve 0.063. In Expert RAW the curve also raises the chroma, by 34 % and 18 %.
- **The noise of the Pro mode is in the file.** On the grey wall it is 7 to 10 % of the value in red and green and 14 to 18 % in blue, and coarse, because the
  phone has already demosaiced it. Files with finished colours got no noise reduction then; see part 2.
- The dark shadows of Expert RAW came from the `ProfileGainTableMap`, which was not read. In one photo it brightens dark areas by up to 1.43, and the mean
  brightness is now that of the phone. In the other it only darkens, by 0.95 to 0.81, so that one is a little darker than before.

Left for part 2, in the order of their effect on these photos:

1. Done on 2026-12-28 as "Natural", see D5. A rendering without our curve. "Colorimetric" of D5 as described keeps our curve, so it would not change the yellow of the Pro mode. It needs
   a straight curve as a choice, or the curve on the brightness only, which D3 rejected for all photos but not for these.
2. Done on 2026-12-28, image version 27: noise reduction and sharpening for finished colours. The kernels already take the noise per wavelet band and per frequency of a block,
   so they can work with coarse noise; only the figures had to be measured on the photo. On the wall of the Pro mode the noise falls from 7 to 10 % to 2 to 3 % in red and green, and from
   14 to 18 % to 3 to 5 % in blue. The Expert RAW photos change by 0.1 to 0.3 of 255 on average before the sharpening. Details are in [implementation-notes.md](implementation-notes.md).
3. The two profile entries, tables with sRGB encoding, and files that are not scene-referred. None of the three photos needs them.

### K6. Numbers that must be honest (E9, E10, E11, E12, E14; D6, D7)

- The three Canon models: approximate.
- Noise: figures per camera where the file has none, at least per sensor size, from the noise that `render/noise_model.cpp`
  can measure on the photo itself. Until then the description says the figures are those of one camera.
- `SMALLEST_VARIANCE` of the light base and the two noise numbers of the X-Trans demosaic take the exposure and the noise model
  of the photo instead of fixed numbers.
- Kelvin as in D7. `CCT2xy` clamps its range.
- Test: the daylight and tungsten presets of a sample file come back as their temperatures.

**Kelvin, done on 2026-12-28.** What was different from the plan:

- All makers but Nikon already had the matrices from the presets of the camera. In 100 files of 80 cameras the two presets come back as their temperatures,
  the ones between them within about 10 %, and with a tint of up to -16 for the daylight of Canon.
- NEF files of DSLR and Z cameras hold no presets. LibRaw knows none either, and in the colour balance of the D40, D90, D200, D300, D700 and D7000, once decrypted, there is only
  the balance as shot. They keep the listed daylight matrix for every light, so their Kelvin is an estimate. Only the Coolpix E8400 and E8800 have presets, which are read now.
- When another file has fewer than two presets, the listed matrix is used instead of 5000 K for every light.
- So a saved custom white balance shows the same picture as before for every camera but these two.

**Noise figures, done on 2026-12-28.** They go by the size of a pixel, not by a measurement on the photo:

- Measured in flat blocks of the photo, the factor to the figures of the 77D should be 1 for the 77D. In 14 series of it, it was 0.8 to 3, and up to 1.4 against 1.0
  inside of a series, because fine texture looks like noise. On single samples of other cameras it was off by more. So photos of a series would get different noise reduction.
- A pixel of half the area has twice the noise at the same ISO. The crop factor of the camera in the Lensfun list and the size of the photo give the area. Against the measured
  noise of 133 files the usual error falls from a factor of 1.56 to 1.39.
- The factor stays between 0.5 and 4. With fewer than 15 million pixels it is never below 1, because old sensors with large pixels are as noisy as small pixels of today:
  a Pentax K-7 at ISO 3200 got colour speckles otherwise.
- The 77D has a lower white level at some ISO speeds (8707 steps above black instead of 12290 at 320, 640, 1250, 2500 and 5000). Its noise in the file stays the same, so relative to
  white it is 1.4 times as strong. Its figures follow the white level of the file since 2026-12-30.

**Noise measured on the photo after all, done on 2026-12-30.** `mosaic_noise.cpp` measures it on the raw values, for Bayer files of ISO 800 and more without a noise profile, except for the 77D:

- In blocks of 16 x 16 pixels of one green, from the differences of neighbours. Of twelve groups of brightness the flattest tenth counts. It takes 12 ms.
- On 63 noisy photos of six cameras with a clean counterpart, the variance in dark areas was wrong by a factor of 2.16 on average by the size of a pixel, and is by 1.17 now.
- In eight series of the TZ100 it differs by 1.1 on average and 1.5 at most. That is less than the error it had before (1.4 to 1.6 too high).
- Below ISO 800 it does not work: texture made the noise of the 77D up to 9 times too high. There it still goes by the size of a pixel.
- The figure per brightness stays between 0.2 and 2 times the estimate, and the one of black between 0.02 and 4 times. Without dark places in the photo the one of black follows the other.
  Constant blocks do not count. Files whose noise was smoothed before they were written are measured too low.
- What it is worth: 0.3 dB, and 0.4 dB with +3 EV, without the grain that is given back. With the grain it is below 0.1 dB, but thin lines and cloth keep a little more detail.
- A list of cameras gains as much, but needs photos of every camera. X-Trans files are not measured yet.
- Cameras that are not in the list (such as the OM-1, E-M1X, SX70 HS, PowerShot V1) keep the figures of the 77D below ISO 800, and so do high resolution shots made of several ones.

**Demosaicing after a curve, done on 2026-12-30.** For Bayer the colours are filled in after `sqrt(x + c)` instead of on linear values, which gives fewer false colours at hard edges.
`c = 0.001 + 0.03 * (k / 3e-4)^2`, with k the noise per brightness (`demosaicCurve`). `IMAGE_VERSION` 30.

- Noise makes the mean after a root too dark, by another amount for each colour. So the curve gets straight with the noise: at ISO 3200 and more nothing changes.
- Synthetic photos with the noise reduction, displayed PSNR and with +3 EV: ISO 100 +0.26 / +0.55 dB, ISO 400 +0.15 / +0.33, ISO 800 +0.09 / +0.18, from ISO 3200 on 0.
- Drawn lines without noise: colour errors at grey and clipped edges about half. Thin red, dark and grey lines get 6 to 13 % less exact.
- The preview and the tiles with the noise reduction must use the same curve, and the bands of the noise are measured with it (`DetailNoise::demosaic_curve`).
- An export takes as long as before on the GTX 1080. Not measured on a tablet. X-Trans does not change.
- Reference images against beta 4, together with the measured noise and the faster noise reduction: 208 of 247 change, by 0.0024 at most on average. Where eight of the photos
  changed most, dotted edges and pixel patterns in strong colours are gone, and nothing is worse.

**Areas for highlights and shadows, done on 2026-12-28.** The smallest variance counts for the exposed brightness, so a dark photo with more exposure gets the same areas as a
bright one of the same scene. Nothing changes at 0 EV. The noise is left out: the mean of a cell has about a hundredth of the smallest variance at ISO 6400, and a tenth at +3 EV.

**X-Trans, done on 2026-12-28.** Greens count as similar within four standard deviations of the noise at their brightness, instead of 0.02. On six Bayer photos sampled as X-Trans
this gains 0.2 dB of brightness three stops under at ISO 200 and less than 0.1 dB elsewhere, and loses at most 0.1 dB at ISO 6400. On real photos it is hardly visible. The noise number of the direction
stays as it is: between 0.02 and 0.3 standard deviations the numbers do not change, it only keeps the division away from 0.

### K7. Colour spaces of files (M1, M5; D8)

Packages W1 and W2 of [colour-output-plan.md](colour-output-plan.md), wider:

- The request names the space: a matrix, an encoding curve, luminance weights. Display P3 uses the sRGB curve, Adobe RGB a
  power of 563/256, ProPhoto a power of 1.8 with its linear start. K4's function works for each.
- The ICC writer takes primaries, white and curve, and writes the `chad` tag.
- ProPhoto only as 16-bit TIFF.
- **Files done on 2026-12-30**, for all four spaces. `tone_wide.cl` compiles the steps of `tone_mapping.cl` again so that colours outside sRGB stay as
  numbers below 0, and `to_output_space` takes them to the space of the file. The top stays at 1, so light areas look the same in every space. Colours
  inside sRGB agree within 0.00004 of linear white on six photos, and sRGB files are the same as before, bit for bit.
- Photos with a camera look can have the spaces too, but gain little, because the looks copy the sRGB pictures of the cameras; the export dialog says so.
  Of six sample photos two have more than 0.1 % of their pixels outside sRGB.
- Saturation and vibrance stop at the limits of sRGB as before. "Share" on Android always sends sRGB. The window shows sRGB.
- Dither for 8 bits, **done on 2026-12-30** (`roundedTo8Bits` in `rounding.h`): noise of half a step, the same for all channels, made from the place in
  the picture. The window, JPEG files and the histogram use the same numbers. Exact values, such as white and black, stay as they are.
  The smooth sky of 1536 (ILCE-7) has noise of only 0.15 steps, so its steps were not hidden. The largest error of its smoothed brightness
  falls from 0.20 to 0.15 steps. A full step of noise gives 0.12, but makes that JPEG 16 % larger instead of 6 %. Pictures with 16 bits are unchanged.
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
| K3 | Medium | Done |
| K4 | Medium in code, large in looking | Done: the first step is in, the others were rejected |
| K5 | Medium | First part done: gain maps, noise reduction for linear DNG files, the look "Natural". Daylight samples from the owner are missing |
| K6 | Medium | Done |
| K7 | Large | After K6 |
| K8 | Small | After K7 or alone |

## 8. Open questions

- How often do the owner's files have a negative baseline exposure?
- Do hot pixels really reach above the white level? Yes, see K1.
- Which white balance presets does each file parser deliver?
- Is the zero bias of E5 visible at high ISO on a real photo once K3 is in? Not looked at alone, K3 fixed both together. The calculation says yes at +3 EV and ISO 6400
  without noise reduction, and no at ISO 100.
