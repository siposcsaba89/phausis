# Plan: contrast, highlights, shadows, whites, blacks, vibrance, saturation (package B11)

Since package K3 of [colour-correctness-plan.md](colour-correctness-plan.md) the exposure is one factor on both tone paths, applied before the black
and before the steps of this plan. What is written here about the exposure ramp and about negative exposure in the tone kernels is history. Whites above 0 reaches further below exposure 0.

Written on 2026-12-23 as a design and built the same day, see "What was built, and what differs". The formulas were tried in Python on seven photos of the 77D (`build/light_colour`, outside git).
What the prototype did not cover is listed under "Open risks".

## What was built, and what differs

Built on 2026-12-23. Where this section and the rest of the plan differ, this section is right. The code is in `CVLight/kernels/tone_mapping.cl`
(`applyLight()`), `light_base.cl`, `hsv_map_correct.cl` (`readBase()`) and `render/src/render_setup.cpp`.

| Plan | Built | Reason |
|---|---|---|
| `darken` in the curves, the kernels darken later | The curves act after the exposure that is still left has been applied | Exact on both tone paths, also where negative exposure is a curve |
| `limit = photo_headroom ^ recover` | `limit = darker * (room / darker) ^ recover`, where `darker` is what negative exposure already uses. The exposure ramp gets `white * darker / limit` and `black / limit` | Negative exposure and highlights share the same room, and the rest of the picture keeps its brightness exactly |
| Clip each channel at the end | A result above white fades to white and keeps its hue, as in B14 | The same highlights would otherwise change their hue |
| Base from the camera values | Scaled with `scales()` so that 1 is the white as shot, unclipped with `highlight_repair`, clipped at 1 without it. Its brightness also gets the gain of the vignetting correction | The stored numbers changed with B14, and corrected corners must count as bright as they look |
| Special case for `u` near 0 | None, the cube root has a lower limit | Shorter, same result |
| Halves with a flag of their own | Remade when highlights below 0 moves | 2.7 ms per step on a GTX 1080, not noticeable |
| `KNEE` 0.8 | 0.45, where highlights begins | With 0.8 clouds near white hardly came back at exposure 0 |
| `CONTRAST_RATE` 0.85 | 0.7 | +100 made dark photos nearly black |
| `BASE_EPS` 0.01 | 0.003 | 0.01 left a faint bright rim round a tower on an evening sky. Local contrast looks the same with both |

### Measured, 24 MP on a GTX 1080

Slider steps with the copy to main memory, which the window does not need; median of 60 steps, two runs. "Before" is the state before B11.

| What | Before | After |
|---|---|---|
| Exposure, 1500 x 1000 | 13.4 to 13.6 ms | 13.7 to 14.1 ms |
| Exposure, 2400 x 1600 | 25.3 to 26.5 ms | 26.4 to 30.1 ms |
| Exposure, 6000 x 4000 | 178 to 180 ms | 182 to 184 ms |
| Contrast, 1500 / 2400 / 6000 wide | | 14 / 26 to 29 / 180 ms |
| Shadows, 1500 / 2400 / 6000 wide | | 14 / 27 to 28 / 184 to 186 ms |
| Highlights below 0, 1500 / 2400 / 6000 wide | | 15.5 / 28 / 185 to 213 ms |
| All seven, 2400 wide | | 28 ms |

The render alone, 1500 x 1000, with a small copy: 1.8 ms without the settings, 2.5 ms with shadows. Building the base adds 5 to 7 ms once per photo and
detail image. No integrated graphics chip was measured.

### Seen in the pictures

Twelve photos of the 77D, with and without the camera look. No halos and no banding with shadows +100 and highlights -100. Clouds and blue sky come back, neither
grey nor cyan. Weak points:

- Very dark areas lifted with shadows +100 show grain and too much red.
- The sun gets a dark red and yellow rim with highlights -100, and stays a white disc.
- Snow and a pale evening sky get a little grey with highlights -100.
- Saturation +100 turns skin and walls yellow-orange. Vibrance does it much less, but with a camera look skin still gets a little warmer.
- Blacks at -100 and +100 are extreme, because saved edits need the old range.

## Decisions

| Question | Decision | Reason |
|---|---|---|
| Where the controls work | On linear ProPhoto, at the start of the tone kernels, before the standard curve or the curve of the look | Both tone paths get the same input there, so the controls behave alike. The user's curve stays last |
| Highlights and shadows | Local: a gain that depends on a smooth "base" brightness of the place, not on the pixel | Keeps local contrast. A global curve was flatter in the prototype |
| The base | Guided filter of the square root of the camera brightness, as two numbers (a, b) per place in about 1/8 of the photo. Made once per photo, never by a slider | No halo in the prototype, one small image, pixel-exact edges at 100 %. A Gaussian base gave clear halos, a bilateral grid gave red lines along thin branches |
| Today's `shadows` | It is the black point of the DNG method. It becomes **Blacks**, with the sign turned and a finer scale near 0. The name `shadows` goes to the new local control | It already sets the end point, on both paths, at no cost |
| Whites | A gain that grows with the brightness of the pixel | Positive exposure already owns the white point of the exposure ramp |
| Contrast | S-curve around display middle with fixed ends, on the brightness of the pixel | Ends stay, and -100 is the exact inverse of +100 |
| How tone is applied | One factor for all three channels | No hue shift from the controls themselves |
| Saturation, vibrance | Scale the distance from grey in linear light, limited so that no output channel leaves 0 to 1 | No clipping from the control itself |
| Clipped highlights | Negative highlights bring back what positive exposure pushed over white. With B14 the same way reaches data above camera white | "Exposure up, highlights down" must work |
| Automatic values | Not in the first version | Cheap to compute, but the targets need the owner's eye |
| `process_version`, `IMAGE_VERSION` | Both stay as they are | No photo without the new settings changes |

## Parameters

All are numbers from -100 to 100 with 0 decimals, default 0, `DefaultRule::Fixed`.

| Name in core | English | Hungarian | Section | `description` for `list_params` |
|---|---|---|---|---|
| `contrast` | Contrast | Kontraszt | light | above 0 makes dark tones darker and bright tones brighter, black and white stay |
| `highlights` | Highlights | Csúcsfények | light | below 0 darkens bright areas and keeps their detail, also what a positive exposure made white |
| `shadows` | Shadows | Árnyékok | light | above 0 brightens dark areas and keeps their detail. Black stays black, see blacks |
| `whites` | Whites | Fehérek | light | above 0 makes more of the brightest tones white, below 0 makes white grey |
| `blacks` | Blacks | Feketék | light | below 0 makes more of the darkest tones black, above 0 makes black grey |
| `vibrance` | Vibrance | Élénkség | colour | like saturation, but weak on skin and on colours that are already strong |
| `saturation` | Saturation | Telítettség | colour | -100 is black and white |

`ParamId` order: `..., tint, vibrance, saturation, exposure, contrast, highlights, shadows, whites, blacks, tone_curve, ...`. Check with a search that no
`ParamId` is stored as a number before inserting.

`model/edit.h`:

```cpp
struct Tone { float exposure = 0, contrast = 0, highlights = 0, shadows = 0, whites = 0, blacks = 0; color::ToneCurve curve; };
struct Colour { float vibrance = 0, saturation = 0; };   // new member EditState::colour
```

Panel (`SECTIONS` in `controls.cpp`), the order of Lightroom:

- `light`: exposure, contrast, highlights, shadows, whites, blacks
- `colour`: white_balance_mode, temperature, tint, vibrance, saturation

No new section. At 1600 x 900 the histogram, profile, light and colour need about 780 dp (11 sliders of about 46 dp, 2 rows, 4 titles), so they fit
without scrolling when the curve below them is reached by scrolling or folding, as today. Texts: `setting.<name>` in `en.json` and `hu.json`.

## Saved edits

Today every saved state has `"shadows"` with the DNG meaning (default 5, more is darker). New files have `"blacks"` and `"shadows"` with the new meaning.

- `toState()` in `edit_format.cpp`: when the state has **no `"blacks"`**, it is from before B11. Then `tone.blacks = blacksFromOldShadows(value of "shadows", or 5)`
  and `tone.shadows = 0`. Otherwise both are read as they are. This is the pattern of `BEFORE_DETAIL`; the other five need nothing, because their old
  look is their default 0. States in the history go through the same function.
- Black point, used by `prepareRender()` in place of `tone.shadows`:

  ```
  f(b) = b * (0.3 + 0.7 * (b / 100)^2) * (b > 0 ? 1.05 : 0.95)
  color_params.shadows = 5 - f(blacks)          // blacks 0 -> 5, +100 -> -100, -100 -> +100, the old range exactly
  ```

  `blacksFromOldShadows(s)` solves `f(b) = 5 - s` by bisection on -100 to 100 (f is monotone). Put both functions in `model` (`model/tone.h`), with a test
  that old values 5, 40, -100 and 100 come back within 1e-4. Old looks then differ by rounding only (black moves by less than 1e-8).
- `color::ColorParameters::shadows`, `black()` and the kernels of the black point do not change.
- An older build reads a new file's `shadows` as a black point and shows it wrongly. Accepted, as before the first release.
- `tools/reference/reference_render.cpp`: the case `shadows` sets `tone.blacks = blacksFromOldShadows(40)`. Its images must stay within the tolerance.
- History steps `set:shadows` of old files keep their stored label.

## Order of steps for a pixel

Colour kernel (`hsv_map_correct.cl`), per output pixel:

1. `readPhoto()` as today. New: it also gives the place on the sensor (of green), in pixels of the image it read.
2. Base value (only when highlights or shadows is not 0), see below. Result `n_base`.
3. `toProPhoto`, hue and saturation map, exposure ramp, look table as today, but the upper limit of the ramp and of the last clamp is `headroom`
   instead of 1. The look table gets `rgb / m` with `m = max(1, largest channel)` and its result is multiplied by `m`.
4. Write `(rgb, n_base)`. Alpha was always 1 and is not read by anything else.

Tone kernel (`tone_mapping.cl`):

5. `applyLight()`: local gain, contrast, whites, then saturation and vibrance. Result clamped to 0..1 per channel.
6. Everything as today: negative exposure, standard curve or look, user's curve.

With all seven settings at 0, `RenderSetup::light` is empty, `headroom` is 1, alpha is 1 and today's two tone kernels run. With headroom 1 every
changed line of the colour kernels gives the same bits as before (`min(x, 1.0f)`, division by 1). So today's reference images must stay bit-identical.

## Formulas

Constants:

```
NORM_MAX 0.5      V_SHADOW 0.55      V_HIGH 0.45      KNEE 0.8      PIVOT 0.5
SHADOW_UP 0.66 (1.2 * V_SHADOW)      SHADOW_DOWN 0.385 (0.7 * V_SHADOW)
HIGH_DOWN 1.86    HIGH_UP 1.2        CONTRAST_RATE 0.85
WHITES_UP 0.20    WHITES_DOWN 0.30   MAX_HEADROOM 8
SKIN_CENTRE 0.27  SKIN_WIDTH 0.25    SKIN_PROTECTION 0.75
BASE_SIDE 768     BASE_RADIUS 8      BASE_EPS 0.01
```

Sliders are divided by 100: `c, h, s, w, vib, sat` in -1..1. Curves work on the cube root of linear values, where display middle (0.5 after the
standard curve) is near 0.48.

```
norm(rgb) = 0.5 * (0.2880 r + 0.7119 g + 0.0001 b) + 0.5 * max(r, g, b)      // brightness of a ProPhoto pixel
darken    = 2^min(exposure, 0)            // exposure() of UserCameraProfile; the kernels darken later, the curves must see it now
recover   = max(-h, 0)
headroom  = min((1 - black) / (white - black), MAX_HEADROOM) ^ recover       // white, black: of the exposure ramp. 1 without positive exposure
top       = cbrt(headroom * darken)
```

Local gain (highlights, shadows), from the base `u = cbrt(n_base * darken)`:

```
x = u
if top > 1 and u > KNEE:                       // brings 0..top into 0..1, slope 1 at the knee
    t = (u - KNEE) / (1 - KNEE);  t_top = (top - KNEE) / (1 - KNEE)
    x = KNEE + (1 - KNEE) * t / (1 + t * (t_top - 1) / t_top)
x = min(x, 1)
t = clamp(1 - x / V_SHADOW, 0, 1);            x1 = x  + s * (s > 0 ? SHADOW_UP : SHADOW_DOWN) * t^2 * (1 - t)
t = clamp((x - V_HIGH) / (1 - V_HIGH), 0, 1); x1 = x1 + h * (h > 0 ? HIGH_UP : HIGH_DOWN) * t^2 * (1 - t)^2
local = u > 1e-4 ? x1 / u : 1 + s * (s > 0 ? SHADOW_UP : SHADOW_DOWN) / V_SHADOW
```

Shadows +100 is about +3.4 EV at black, +1 EV at display 0.2 and nothing above display 0.6. Highlights -100 is about -0.75 EV at display 0.85; white
and black keep their place and their slope stays between 0.35 and 2.2.

Pixel (contrast, whites), with `v = cbrt(norm(rgb) * darken) * local`:

```
r = 2^(CONTRAST_RATE * c)
if v < PIVOT:   t = v / PIVOT;               k = 1 / (t + (1 - t) * r)
else if v <= 1: t = (1 - v) / (1 - PIVOT);   k = (1 - (1 - PIVOT) * t / (t + (1 - t) * r)) / v
else:                                        k = (1 + (v - 1) / r) / v
v = v * k
k_w  = 1 + w * (w > 0 ? WHITES_UP : WHITES_DOWN) * min(v, 1)^2
gain = (local * k * k_w)^3
rgb  = rgb * gain
```

Saturation and vibrance, on the result. `out = T_Final_RGB * rgb` is linear sRGB and is used only to measure:

```
lum = 0.2880 r + 0.7119 g + 0.0001 b
mx, md, mn = largest, middle, smallest of out
grey = sqrt(max(mn, 0) / max(mx, 1e-6))                   // 1 for grey, 0 for a pure colour
wanted = 1 + sat
if vib > 0:
    q = (md - mn) / max(mx - mn, 1e-6)
    skin = (out.r is mx and out.b is mn) ? clamp(1 - ((q - SKIN_CENTRE) / SKIN_WIDTH)^2, 0, 1)^2 : 0
    wanted *= 1 + vib * grey * (1 - SKIN_PROTECTION * skin)
if vib < 0:
    wanted *= 1 + vib * (0.3 + 0.5 * (1 - grey))
room  = max(min(lum / max(lum - mn, 1e-6), (1 - lum) / max(mx - lum, 1e-6)) - 1, 0)
boost = wanted - 1
if boost > 0: boost = boost * room / max(boost + room, 1e-6)
rgb = lum + (1 + boost) * (rgb - lum);   rgb = clamp(rgb, 0, 1)
```

## The base for highlights and shadows

Built from the full detail image (camera colours, 16 bit), in the places of the sensor. It depends on the photo and on the detail settings only.

```
gw    = (0.25 m_r, 0.5 m_g, 0.25 m_b)        // m = demosaicMultipliers(photo)
guide = sqrt(max(dot(camera rgb, gw), 0))
F     = max(1, ceil(longer side / BASE_SIDE))        // 8 for 6000 x 4000 -> 750 x 500
```

1. `light_reduce_kernel`: for each block of F x F pixels the mean of `guide` and of `guide^2`. Size `ceil(w / F) x ceil(h / F)`, a part block averages what it has.
2. Smooth both with a triangle of 33 taps (a box of 17 applied twice, `BASE_RADIUS` 8), across then down, clamped at the border.
3. `var = max(mean2 - mean^2, 0)`, `a = var / (var + BASE_EPS)`, `b = mean * (1 - a)`.
4. Smooth a and b the same way. Store as one RGBA 32-bit float image `(a, b, 0, 0)`.

Reading it in the colour kernel, at the sensor place `p` of the pixel (pixels of the image that was read, which may be a halved one):

```
q = p * (2^halvings / F) - 0.5               // four nearest reads and own bilinear weights, clamp to edge
B = clamp(a(q) * sqrt(max(dot(read rgb, gw), 0)) + b(q), 0, 1)
n_base = clamp((B^2 * base_scale - black) / (white - black), 0, headroom)
base_scale = norm(camera_to_pro_photo * (1 / m_r, 1 / m_g, 1 / m_b))        // on the CPU: a grey of camera brightness 1
```

Why this gives the same picture everywhere:

- The base belongs to the sensor place, not to the output. 100 % view, fit view, thumbnail, a zoomed region, a crop and each export strip read the same
  a and b for the same place. Nothing at render time looks at a neighbour pixel, so strips need no margin. In the prototype a strip was bit-equal
  to the same rows of the whole picture.
- Geometry: the place is the one `readPhoto()` already computes for green, after turn, crop, angle and lens distortion. The crop does not change the
  base: it is always that of the whole photo.
- Smaller pictures read an averaged pixel as the guide. Measured: see the prototype.

Data flow and caching:

- `NapalmPhoto::light_base`, made lazily in `calculate()` when `setup.light` uses it, like the halves. Dropped where `finished_halves` is set to 0
  for a new detail image (not for a new white balance: it does not depend on it).
- Sliders of light and colour never rebuild it. White balance, exposure and profile reach it only through `base_scale`, `white`, `black`.
- Memory for 24 MP: 750 x 500 x 16 bytes = 6 MB with the photo, and one scratch image of 6 MB in `NapalmGpu`. Add `pixels / F^2 * 16` to `bytesOnGpu()`.
- No new stage image: the base value travels in the alpha of the colour image.

Kernel rules: no local memory and no groups are needed, all loops have fixed small bounds (F^2 up to 256 reads, 33 taps), images are 32-bit
float, helper functions that get the `light` buffer or `T_Final_RGB` are `always_inline`.

## Expected times (estimates before it was built)

| Work | GTX 1080 | When |
|---|---|---|
| Build the base, 24 MP | 3 to 6 ms (one read of the photo, like making the halves, plus 4 small passes) | Once per photo and detail image, at the first render with highlights or shadows |
| Colour kernel | +4 small reads and about 20 operations per pixel | Only when the base is used |
| Tone kernel | 2 cube roots, 1 `pow`, about 80 operations per pixel | When any of the seven is not 0 |
| Slider move, whole chain | about 30 ms -> at most 35 ms expected | |

Integrated graphics: the build may take 30 to 60 ms once. If the tone kernel costs more than 20 % of a strip there, put the local curve and
contrast + whites into two tables of 1025 values over `u` and `v`.

## What B14 must provide

The design works without B14: then `headroom` comes only from positive exposure. To reach rebuilt data above camera white it needs:

1. A number per photo, `photo_headroom >= 1` (1 = none): up to which multiple of camera white the detail image holds real values, and the scale
   of the stored numbers if it changes.
2. `readPhoto()`, `toProPhoto()` and `half_size_kernel` clip at `camera_white * limit`, with `limit` as an argument. B11 sets
   `limit = photo_headroom ^ recover`, so highlights 0 is today's picture.
3. Then `headroom = min(photo_headroom * (1 - black) / (white - black), MAX_HEADROOM) ^ recover`, nothing else changes.
4. The halves must not depend on the slider: clip them at `camera_white * photo_headroom` whenever `recover > 0` and at `camera_white` otherwise, and
   do the final clip at reading. The key of the halves gets this one flag.
5. The base is built from the unclipped detail image, so B14 must set `light_base` invalid when it replaces that image.

## Automatic values

Cheap: a 300 px render with neutral settings and its histogram (both exist) give exposure from the median, blacks and whites from the 0.1 % and
99.9 % points, shadows and highlights from the spread. Like automatic white balance it would write plain numbers. Not in B11: the targets decide
whether it looks good and need comparing by the owner.

## Files that change

| File | Change |
|---|---|
| `model/edit.h`, new `model/tone.h` | Fields, `ParamId`s, `blackPointOf()`, `blacksFromOldShadows()` |
| `core/param_list.cpp`, `edit_rules.cpp`, `edit_format.cpp`, `commands.cpp` | Seven entries each; the rule for old files |
| `render/render_setup.*` | `std::optional<LightSetup> light` (the amounts above, `top`, `darken`, `base_scale`, `uses_base`), `headroom`; black from `blacks` |
| `render/checks.cpp` | Finite check of the new numbers |
| `render/napalm_gpu.*`, `scheduler.cpp` | Base image, its build, upload of the `light` buffer, choice of kernels, `bytesOnGpu()` |
| `CVLight` `hsv_map_correct.cl` | Place from `readPhoto()`, base value in alpha, `headroom`, in all four kernels |
| `CVLight` `tone_mapping.cl` | `applyLight()`, kernels `light_tone_kernel_sRGB` and `light_look_kernel_sRGB` (today's bodies after it, always with the user's table) |
| `CVLight` new `light_base.cl`, `cv_light.h` | Reduce, triangle, coefficients; SPIR-V files |
| `clients/desktop` `controls.cpp`, `en.json`, `hu.json` | Sections and texts |
| `tools/reference/reference_render.cpp` | Old case `shadows`; new cases |
| `docs` | `implementation-notes.md`, `image-quality-plan.md`, `work-packages.md` |

## Work steps

1. Model, core, saved files, panel and texts. Blacks works at once, the other six change nothing yet. Reference images bit-identical, old case within tolerance.
2. `applyLight()` without the base: contrast, whites, saturation, vibrance, on both tone paths. Compare a few values with `build/light_colour/lc.py`.
3. `headroom` in the colour kernels, still unused (1). Reference images bit-identical.
4. Base build and reading, highlights and shadows, alpha.
5. Recovery: `headroom` from exposure and `recover`.
6. Measure times on the GTX 1080 and, when possible, on integrated graphics. New reference images, notes.

## Tests worth writing

- No GPU: old file with `shadows` 5, 40, -100 loads to the same black point; a new file round-trips; every new parameter changes the state.
- No GPU: `prepareRender()` gives no `light` when all seven are 0.
- GPU: all settings 0 is bit-identical to today (the existing reference images).
- GPU: a 100 % region, an export in strips and the whole picture agree bit for bit at shadows 100, highlights -100.
- GPU: fit view against the reduced 100 % picture within a tolerance on a clean photo.
- GPU: grey ramp: contrast -100 after +100 curve values are inverse; white and black unchanged by contrast, highlights, shadows.
- GPU: saturation +100 on a colour chart puts no channel at 0 or 1 that was inside before the tone curve.
- GPU: the slider values highlights -1 and 0 differ by less than 0.01 of full scale anywhere at exposure +2 (no jump when the headroom opens).

## Result of the prototype

`build/light_colour/lc.py` (formulas as above), `t2.py` to `t4.py`. Photos through rawpy at half size, no noise reduction, standard curve only.

- Halos, shadows +100 and highlights -100: none seen around a dark head on a bright wall, a tower on a sunset sky, a window frame, a horizon with the sun.
  The same pictures with a Gaussian base show a bright rim.
- Windows that exposure +1 had made white came back with highlights -100, with their curtain folds.
- Fit view against reduced 100 % view (display values 0 to 1): mean difference 0.013 at 1/4 on an ISO 3200 interior, against 0.009 without the controls;
  0.0010 against 0.0003 on an ISO 100 photo. The difference is noise in lifted dark areas, not edges.
- Weak: lifted shadows show strong noise and look more saturated; what the default black point cut stays black until Blacks is raised, which looks foggy.
- Weak: saturation +100 turns bright skin yellow, because the standard curve works per channel afterwards. Vibrance +100 left skin nearly as it was.
- Weak: whites -100 and highlights -100 make clipped white and snow grey; a sun that is clipped in the raw file stays a white disc with highlights.

## Open risks

- Patents on the guided filter are not checked (already in the licence list of `image-quality-plan.md`). The replacement would be the edge-avoiding
  wavelet of the colour noise, reduced to brightness; only the build and the reading of the base would change.
- All constants come from seven photos of one camera and one evening of looking. The owner should judge the strengths, most of all shadows.
- No time was measured on an integrated graphics chip.
- Contrast does not raise saturation, as per-channel contrast in other programs does. Add a small coupling only if the owner misses it.
