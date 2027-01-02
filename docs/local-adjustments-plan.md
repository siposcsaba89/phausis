# Plan: linear and radial gradients (packages G1 to G5)

**State on 2027-01-02: G1 to G5 are built.** Not tried yet: a tablet, and the speed on the GTX 1080. What was built differently is under "State" in each part.

Written on 2026-12-31 from the code of `devel` (88c59dc), before anything was built.
Reviewed against the code the same day by a second model (Fable); its findings are worked in.

## Aim

Change the light and the saturation of a part of the photo: a sky that is too bright, a face in the shade, darker surroundings. The first version has two
shapes, a straight gradient and an ellipse. They need a few numbers for each edit, no picture of a mask, and work with a mouse and with fingers.

Two rules decide the design:

1. **A gradient that covers the whole photo gives the same picture as the global sliders**, within the tolerance of the reference images and at 100 %. So there is one way
   to calculate light, and it can be tested.
2. **A photo without gradients runs the same kernels as today**, unchanged.

## Decisions

| Question | Decision | Reason |
|---|---|---|
| How the picture is calculated | The settings are added up for each pixel, then the picture is calculated once with them | A picture for each gradient, mixed afterwards, costs the whole calculation again for each one, and mixing finished pictures looks different from less exposure |
| Settings | Exposure, contrast, highlights, shadows, saturation | They cover the aims above and are already in the kernels |
| Several gradients on one place | Share times value of each one is added to the global value. The sum stays inside the range of the global setting | The order does not matter, and overlapping gradients behave as expected |
| Transition | `smoothstep` of the share, which multiplies the values. For the exposure these are stops | No visible line where the transition begins or ends |
| Positions | 0 to 1 of the active area of the sensor, in the picture **after** the correction of the distortion, like the crop. Not like spots, which are on the uncorrected sensor | A straight line stays straight on the screen, and the kernel needs only a matrix. Switching the correction of the distortion moves the photo a little below a gradient, as it does below a crop |
| Where the shapes are calculated | On the processor each shape becomes a matrix from output pixels to its own unit shape | The kernel knows nothing of crop, angle, turn, zoom or halved pictures |
| Name in the code | `local_adjustments`, with the shape as a variant | A brush can become a third shape later |
| `process_version`, `IMAGE_VERSION` | Both stay | No existing picture changes |

## Model and saved edits (G1)

`model/edit.h`:

```cpp
/// Full effect at the start and before it, none at the end and after it.
struct LinearShape { Point start, end; };

struct RadialShape
{
    Point centre;
    float radius_x, radius_y; /// shares of the width of the active area, so equal numbers are a circle
    float angle;              /// degrees on the sensor
    float feather;            /// 0 to 1: the share of the radius that is transition
    bool outside;             /// works outside of the ellipse
};

struct LocalSettings { float exposure, contrast, highlights, shadows, saturation; }; // all 0, the units of the global settings

struct LocalAdjustment
{
    static constexpr size_t MAX_COUNT = 16;
    std::variant<LinearShape, RadialShape> shape;
    LocalSettings settings;
};
```

- New `EditState::local_adjustments`, `ParamId::local_adjustments` and `ParamType::LocalAdjustments`. Everything that spots pass through needs a branch:
  - `core`: `edit_rules.cpp`, `param_list.cpp`, `edit_format.cpp` (also `parsePreset`), `edit_commands.cpp`, `arguments.cpp`, `commands.cpp` (`pasteSettings`),
    `presets.cpp` (refusal and `usualPresetSettings`), `document.cpp` (`changed`)
  - `render/src/checks.cpp`
  - `clients/desktop`: `gallery.cpp` (`toText`, the key of the thumbnails), `controls.cpp` (`TOOL_SETTINGS`), `settings_tasks.cpp`, `dev/checks.cpp`
- `core::localSettings()` lists the five settings with name, label, unit and range. The commands, the sliders and the checks use this list. The local
  exposure goes from -4 to 4, the others from -100 to 100.
- Limits: positions from -1 to 2, because the end of a gradient can be outside of the photo. Radii from 0.005 to 2. Start and end at least 0.001 of the width apart.
  Everything finite.
- JSON: a list of objects with `"shape": "linear"` or `"radial"`, the numbers of the shape and all five settings.

**Other versions of the program.** A file gets `format_version` 2 only when a step of its history has a gradient. All others stay at 1.

- Beta 4 then shows such a photo without the gradients and says that a newer version has saved it. It cannot change the edit, nor the stars and the flag. With version 1 it
  would keep the unknown field, but show and export the photo without gradients and without a word.
- A later shape or a new field of a gradient raises the number again, also only in files that use it. So this version opens them for viewing.
- Today `parseEdit` shows no edits at all when a newer file has something that `toState` refuses. In a newer file `toState` therefore leaves out a shape it does not know,
  in every step of the history. In a file of its own version an unknown shape stays an error. This has to be in the first version, afterwards it is too late.
- `FORMAT_VERSION` is one constant today, for edits and presets. It becomes the highest known version, and the written one depends on the content. Presets stay at 1.

**Copying.** Chosen only on request, like spots, and it replaces those of the target. Another camera is no obstacle. The positions are on the sensor, so a sky gradient
of a landscape photo would lie at the side of a portrait photo. They are therefore converted through the upright picture without a crop, with the
orientation of the camera and `turn` of both photos: what was at the top is at the top again. A circle stays a circle. `CopiedSettings` gets the
size and the orientation of its photo. Presets leave gradients out in the first version, like spots.

## Commands (G1)

`list_local_adjustments`, `add_linear_gradient`, `add_radial_gradient`, `change_local_adjustment`, `remove_local_adjustment`, in a new
`core/local_adjustments.h` and `src/local_adjustment_commands.cpp`, modelled on spots.

- Positions are 0 to 1 of the upright, cropped image and can be outside of it. Radii are shares of the width of the active area, the angle is on the upright image.
- The conversion uses `Document::geometry()` without its `distortion`. The angle and the two radii go through the same matrix, so mirrored and turned photos are right.
- The revision works as for spots, with `Document::hasSameLocalAdjustments()`.
- `change_local_adjustment` changes only what is given. A field of the other shape is an error.
- History: `add_local_adjustment`, `change_local_adjustment`, `remove_local_adjustment`. These names never change after a release.
- `commitLocalAdjustment()` changes only its own entry in the list the photo has then, as `commitSpot()` does.

## Calculation (G2)

### Kernels of their own

`tone_wide.cl` already compiles the tone kernels a second time with `WIDE`. Gradients use the same way: a second build of `picture.cl`, `hsv_map_correct.cl` and the tone kernels with
`LOCAL`. The present kernels and their SPIR-V stay as they are, so photos without gradients get neither slower nor different.

The helpers in `colour_steps.h` and `tone_steps.h` read their numbers through `global const float *`. In the build with `LOCAL` this becomes a pointer to a private copy, through one
macro for the type. The kernel copies the 11 numbers of `camera_white` and the 8 of `light`, changes them for its pixel and calls the same helpers. So nearly all
helpers stay as they are.

**G2 begins with a trial of this**, because it is not certain that clspv and all drivers handle the private copies well. If not, the helpers take values instead of
pointers. Then the present kernels change too, and rule 2 holds only within the tolerance.

### Numbers for the kernels

A list with the count, the global values, then for each adjustment

| Shape | Numbers |
|---|---|
| Linear | 3: `t = a * x + b * y + c` for the output pixel, 0 at the start and 1 at the end. Share: `1 - smoothstep(0, 1, t)` |
| Radial | 6: a matrix to the unit circle, `r` is the length. Share: `1 - smoothstep(1 - feather, 1, r)`, or 1 minus it for `outside` |

and its five values. `x` and `y` are the middle of the output pixel in the whole output picture, so `first_row` is added.

- The matrices are made in pixels of the sensor, not in shares. The shares are not square, and the lines of equal effect would not be at right angles to the gradient.
- A feather of 0 would make `smoothstep` undefined, so the numbers use at least the width of one output pixel. This also makes the edge smooth.
- The global values: `blown`, the factor of the user's exposure, the user's part and the default part of the black, the room above white, all settings of `LightSetup` from -1 to 1,
  and `keeps_hue`. The settings are needed raw, because the factors of `lightNumbers()` depend on the sign of the sum. The room depends on `photo_scales` and is known only in `NapalmGpu::prepare()`.
- No kernel gets another buffer: `picture_kernel` already has seven, and Vulkan promises only four. The list follows the 11 numbers of `camera_white`, which all colour kernels have, and in
  the two tone kernels with light the 8 of `light`. Not in `d_T_Sensor_Preview`: it holds the gain tables of the photo, and `upload()` would send them again for each step of a slider.
- The tone kernels also get `first_row`.

### What changes for each pixel

`whiteSetup()`, `lightNumbers()` and `UserCameraProfile::black()` calculate these once for the picture. With gradients the kernel calculates them with the same formulas:

| Number | Depends on | Used by |
|---|---|---|
| `blown` | exposure | all below, and `BLOWN` for the whites |
| `black` | exposure below 0, only without a look and with a profile that is not natural | `exposed()`, `exposedGrey()`, `headroom`, `brightest`, `BLOWN` |
| `limit`, `darker` | exposure, highlights | up to which light the photo is read |
| `headroom` | exposure, highlights | `exposed()`, `HIGHEST` |
| the final white (`brightest`) and `whitened` | the ones above | `clipToWhite()` |
| the numbers of `applyLight()` | contrast, highlights, shadows, saturation | tone step |

This is needed for the main use, a sky that gets darker. Its bright parts are above white in the photo. If only the exposure were multiplied, they would already be cut to white and would become grey.

- The matrix, the weights of the gain table and the brightness of the base contain the `limit` of the whole picture. The colour is multiplied by the ratio of
  both limits before the matrix, and back for the gain table and the base.
- **Where all shares are 0 the pixel takes the uploaded global numbers**, and the light step is left out when no global setting needs it. Otherwise rounding alone would change
  pixels outside of a gradient. It is also faster.
- **Halved pictures** are cut to one white when they are made (`half_size_kernel`). With a gradient whose exposure or highlights are not 0 they are made without cutting, and each pixel is cut
  when it is read. Dragging then does not make them again. `halves_white` gets this as part of its key. Consequence: in small previews blown edges are cut after the average instead of
  before it, so they can differ a little from the picture without the gradient, also outside of it. At 100 % and in exports in full size they do not.
- **The base for highlights and shadows** is needed when any gradient uses one of them (`usesBase()`). Its smoothness depends a little on the global exposure
  (`SMALLEST_VARIANCE / exposure`). It stays that way, so with a local exposure *and* local shadows rule 1 holds only nearly.
- Adjustments with only zeros are left out, so an empty gradient costs nothing.

### State

G1 and G2 are built. The trial worked: clspv handles the private copies, and the SPIR-V of the present kernels is the same as before. The programs with gradients are
created when the first photo needs them. Whole photo gradients are within 0.002 of the global slider. An exposure together with highlights or shadows is within 2 steps in 8 bits,
because of the base.

Measured on a laptop, slider step at 2560 x 1440 and export of 24 MP without writing the file, no base, median:

| Gradients | Intel Arc Pro 140T | RTX PRO 1000 |
|---|---|---|
| 0 | 9.8 / 93 to 98 ms | 6.5 / 68 ms |
| 1 | 10.0 / 96 to 100 ms | 8.0 / 77 ms |
| 16 | 11.2 / 105 to 113 ms | 10.0 / 95 ms |

The kernels with gradients use `native_log2()` and `native_exp2()`. clspv calculates `log2()` with tables that are filled for each pixel, and with it a single gradient
brought the export on the RTX PRO 1000 to 192 ms. After this table the pixels that no gradient reaches became cheaper. Compared with no gradient, an export on the
RTX PRO 1000 then took 5 ms more with one and 11 ms more with 16 (9 and 27 ms before, in the same session). On the Intel chip no difference could be measured.
The first picture with a gradient takes about 30 ms longer on the RTX PRO 1000, once, because its programs are created then.

Not measured: the GTX 1080. Not tried: Android.

### Measured before it counts as done

Slider step at 1600 x 900 and 2560 x 1440, and export of 24 MP, with 0, 1, 4 and 16 gradients, on the GTX 1080 and the Intel chip of the laptop. Expected, not
measured: little for each gradient, and a fixed amount inside of them for the powers and logarithms of the table above.

## Window (G3)

- A third tool beside crop and spots: "Gradients" / "Átmenetek", key `L`, because `G` is the gallery and `M` the map. It derives from `PhotoTool`. The key `H` hides the lines, as it does the circles.
- Two buttons, "Linear" and "Radial". After one is pressed, a drag on the photo makes the gradient, as one step. The next drag moves the photo or a handle again.
- Handles, linear: start, end, and the middle moves both. Radial: centre, four on the edge, and one beside the edge that turns it. Feather is a slider, "Outside" a switch.
- A click on a line or a centre selects the gradient, Delete removes it. Below it are its five sliders. Without a selection there is only the hint.
- Lines are drawn by a new element like `spot_element.h`: start, middle and end, or the ellipse and the inner edge of the transition. Unselected ones show only a dot.
- A new gradient has all settings at 0 and changes nothing. The lines show where it is.

### State

G3 is built, with these differences from the list above, after a design review of the first version:

- The sliders of the whole photo are hidden while the tool is open, so that there are never two sliders called Exposure.
- The line where the effect is full is bright and the line where it ends is faint, also after "Outside" swaps them. A linear gradient has no line in the middle, only its dot.
- The dot of the selected gradient has the accent colour. The handle that turns is a ring.
- Choosing a shape deselects. Escape takes back the shape first and closes the tool after that.
- The row of tools has no icons any more, because four names did not fit in Hungarian.

`phausis_dev --check-gradients PHOTO` runs its window checks, `--screenshots FOLDER --only-gradients PHOTO` takes its pictures.

**The largest piece is the sliders.** Everything between the panel and the edit goes through `core::findParam` and a `ParamId`:

- `Editor`: `pressSlider`, `moveSlider`, `stepByKey`, `reset`, `set`, and `Change`, which has a special case for a spot. These get a target that is a `ParamId` or a setting of the selected gradient.
- `Application`: `pressSlider`, `resetControl`, `stepByKey`, and `enterText` for typed values.
- `controls.h`: `describeControl`, `formatNumber`, `parseNumber`, and `controlNamed` for the value above the finger and the small steps of the touch layout.

`localSettings()` therefore gives entries from which the code for range, format and reading can be used again. The controls get names such as `local.exposure`, which
`findParam` does not know and a second search does. A drag is one session that sets the whole list and is one step, as with spots.

Texts in English and Hungarian. Before and after, comparison, histogram and export need nothing, because they take an `EditState`.

## Touch (G4)

The same tool with larger handles (an attribute of `body`, like `spot_reach`) and a group with the sliders. All of it is also possible with buttons, except the shape itself. A
ninth name joins the row of names. **To check first:** whether it still fits the height of 777 sideways and the width of 777 upright. If not, spots and gradients share one name.

### State

G4 is built. The ninth name fits: sideways the names need 634 of 721 dp, and in a lower window they shrink to 48 dp, so that all fit down to a height of 520. `gradient_reach` and `gradient_handle` of `body` make the
handles larger. "Remove" is in the head of the panel, so that it does not scroll away. A tap that closes the small steps or the marks does nothing else, in every tool; before,
it also deselected the gradient or added a spot. The tour for fingers (`--touch-tour`) draws, moves and removes gradients. Not tried on the tablet.

## Packages

| # | Content | Depends on | Tests, once at the end |
|---|---|---|---|
| G1 | Model, rules, saved edits, copying, commands | | Saving and loading, version 1 without and 2 with gradients, a newer file with an unknown shape can be viewed and is never written or renamed, limits, copying between orientations, positions with every orientation, the same script directly and through MCP |
| G2 | Kernels, numbers, render, reference cases | G1 | See below |
| G3 | Tool in the window, sliders with a target, lines, texts | G2 | Tool: draw, handles, cancel, one step for each drag. Its part of the window checks |
| G4 | Touch layout | G3 | Layout tests, tried by the owner on the tablet |
| G5 | Manual in both languages with pictures, release notes, `architecture.md` | G3 | Language files |

G1 and G2 alone make gradients usable on the command line and over MCP, so the picture can be judged before the window is built. CVLight is its own repository: its commit
comes first. The kernels are compiled again with `compile_kernels.py`.

Tests of G2:

1. **Whole photo, at 100 %:** a linear gradient that lies outside the photo with full effect everywhere, against the global slider with the same value. Each setting alone, exposure at -2 and +2, highlights at
   -100, on a photo with blown sky, with and without `highlight_repair`, with and without a camera look. Within the tolerance of `reference.py` (0.002, one step in 8 bits).
2. **No effect, at 100 %:** the same gradient turned round, against the picture without it. One step of difference in 8 bits is allowed.
3. **Strips and regions:** an export in strips and a zoomed region show the gradient in the same place.
4. The way for the window and the way for exports give the same picture, as `GpuWindowImage` checks today.
5. The SPIR-V files of the present kernels are the same as before, so their reference images need no run. If the trial fails and they change, all are compared.
6. Small previews of a blown sky are looked at beside 100 %, with and without `highlight_repair`.

## Not in the first version

- **White balance of a part** (warmer evening sky). The white balance is inside the matrix from the camera, so it needs its own design. It is the first
  thing to add after G5.
- Brush, limiting to a brightness or a colour, AI selection, a red tint that shows the effect.
- Sharpening, noise reduction, whites, blacks, vibrance and curve of a part. Detail is calculated once for the whole photo and kept.
- Switching a gradient off without removing it. Before and after shows the photo without edits.

## Risks

| Risk | What is done |
|---|---|
| clspv or a driver does not handle the private copies | Trial at the start of G2, the other way is described there |
| A mistake in the formulas that exist twice, in C++ and in the kernel | Test 1 compares both |
| More kernels to compile at the first start | Built only when a photo has a gradient, if the loading of programs allows it. To check in G2 |
| Bright rim along an edge at the transition of local shadows | Looked at in the photos of `light-colour-plan.md` |
| Banding in a smooth sky | Exports have 16 bits. The preview is rounded to 8 bits as today, looked at in a clear sky |

## Questions for the owner

1. Is the first version enough with these five settings, without a local white balance? Recommended: yes.
2. Should a new gradient start at 0, or with an exposure that shows at once where it works? Recommended: 0, so that nothing changes without being asked.
3. Is the key `L` right?
4. May beta 4 only view photos that have gradients, without changing their stars either? Recommended: yes. The other way is that it silently shows and exports them without gradients.
