# Colours of the screen and of exported files

Written on 2026-12-24. M1 and M2 are built, see [implementation-notes.md](implementation-notes.md), "Colours of the screen". M3, W1 and W2
are not. A later review corrects three points of M3 and widens W1 and W2: see K7 and K8 of
[colour-correctness-plan.md](colour-correctness-plan.md). Section 1 describes the code before M1. Questions of the owner: do we support several colour spaces, and do we need them?

Short answer: today everything is sRGB, and that is right for files. It is wrong on the screen: a wide-gamut monitor shows our
pictures and our window too colourful, and such monitors are now common. So the screen comes first (packages M1 to M3). A second
file colour space, Display P3, is small to add but helps only photos without a camera look (W1, W2, optional).

## 1. What the code does today

| Place | Fact |
|---|---|
| `color/src/profile.cpp`, `updateCameraProfile` | Working space is linear ProPhoto (`T_RGB_Cam`). `T_Final_RGB` is ProPhoto to sRGB, both for D50, fixed |
| `CVLight/src/kernels/tone_mapping.cl`, `toScreenColour` | Matrix to linear sRGB, `fadeToWhite` with sRGB brightness weights, then `clamp(0, 1)`. All tone kernels go through it |
| same, `standardTone` | Standard curve on ProPhoto, `toScreenColour`, sRGB curve; then the user's curve on the sRGB values |
| same, `lookTone` | A camera look works on clipped linear sRGB: curve, then brightness and colour in sRGB values. Looks are fitted to camera JPEGs, which are sRGB |
| same, `withSaturation` | Saturation rises only as far as the colour stays inside sRGB |
| `render/src/render_setup.cpp` | `setup.pro_photo_to_output = toRows(user.T_Final_RGB)`: the only place that chooses the output matrix |
| `render/src/napalm_gpu.cpp` | Histogram and clipped count are taken from the picture after the tone step, so from the sRGB values |
| `rawio/src/icc_profile.cpp`, `jpeg.cpp`, `tiff.cpp`, `core/src/export.cpp` | `srgbProfile()` is the only profile; export always sets `srgb_profile = true` |
| `rawio/src/icc_reader.cpp`, `jpeg_photo.cpp` | JPEGs with a matrix profile, or the Adobe RGB mark, become 8-bit sRGB for viewing. This reader can also read a monitor profile |
| `desktop/src/gpu/screen.cpp` | The swapchain is 8-bit `UNORM` with `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`; nothing reads the monitor |
| `desktop/shaders/*.frag` | Four small shaders draw everything. `marked_texture.frag` makes the clipping marks from the values of the texture |

**What is lost.** Every colour outside sRGB is cut in `toScreenColour` before the last curve. A file in Display P3, Adobe RGB or
ProPhoto would hold exactly the sRGB colours, as the notes on C15 already say. The wide colours exist until the tone step (the
ProPhoto image), so the loss is in one function.

**What a wider file needs.**

- Without a look: only another matrix in `pro_photo_to_output` (ProPhoto to P3). The sRGB curve is also the curve of Display P3, so
  no kernel changes. Colours inside sRGB come out the same, except where saturation, vibrance or the user's curve are used: they
  work per channel in the output space, so strong colours differ a little.
- With a look (the default for supported cameras): nothing can be gained. The look knows only sRGB; running it on P3 numbers would
  make every colour stronger, which is wrong. Wide looks would need new fitting and are not planned.

**How present pictures stay exactly the same.** sRGB stays the default everywhere and takes the same matrix and the same kernels,
so results are bit-identical and `IMAGE_VERSION` stays 13. The choice is a field of the request, not of the edit, so saved edits
do not change. Thumbnails are always sRGB, so the cache stays valid. The monitor conversion is outside `render` and off when
drawing to an image, so reference images and `--screenshots` do not change.

## 2. Colour spaces of files

| Space | First version | Who needs it |
|---|---|---|
| sRGB | Yes, default | Everybody: web, mail, print shops, old programs |
| Display P3 | Optional (W1, W2) | Pictures for new phones, tablets, Macs and wide monitors. Only photos without a camera look gain |
| Adobe RGB | No | Some print shops and magazines. Needs another curve (gamma 2.2) after the user's curve, so a kernel change. Add when someone asks |
| ProPhoto, 16-bit TIFF | No | Further editing in another program. Easy to misuse: looks grey in any program that ignores profiles |
| Rec. 2020, HDR | No | Needs an HDR pipeline |

Words for a user who does not know colour spaces (export dialog, one list, named "Colours"):

- **Standard (sRGB)**: "Looks right everywhere." Default, also on the command line and over MCP (`colours`, values `srgb`, `display-p3`).
- **Wide (Display P3)**: "Stronger colours on new phones and screens. Old programs can show it dull."
- With a camera look the photo is saved as Standard, and the result of the job says so: "The look of the camera has only standard
  colours." No silent P3 file with sRGB content.
- The profile is always embedded. EXIF `ColorSpace` is 1 for sRGB and 0xFFFF otherwise.

## 3. The monitor

### Facts about Windows

- Advanced Color off (the usual case): Windows changes nothing. What we draw goes to the panel as it is, so sRGB numbers on a
  wide panel are too colourful. The program must convert by itself.
- Advanced Color on (HDR, or SDR with Auto Color Management): Windows treats an 8-bit window as sRGB and converts it. The profile
  functions then answer "no profile", which means sRGB. We must draw plain sRGB and convert nothing, or the correction is done twice.
- Windows' compatibility switch "Use legacy display ICC color management" gives a made-up profile and then expects the **whole**
  window in it. This is one reason to convert the user interface too, not only the photo.
- SDL 3 has `SDL_GetWindowICCProfile` (on Windows it loads the file named by `GetICMProfileW` for the monitor of the window) and the
  events `SDL_EVENT_WINDOW_ICCPROF_CHANGED`, `SDL_EVENT_WINDOW_DISPLAY_CHANGED` and `SDL_EVENT_WINDOW_HDR_STATE_CHANGED`.
- The primaries of the screen's own data (EDID) come from `IDXGIOutput6::GetDesc1` (`RedPrimary` and so on, with the `HMONITOR`).
  Microsoft says they usually come from the EDID or an override, and can be missing or wrong.

### Where the colours come from, in this order

1. Windows manages the colours (Advanced Color on): no conversion.
2. A profile is assigned and is not plain sRGB: its primaries, from M3 on also its curves.
3. No profile (the usual case, also the owner's wide monitor): the primaries of the EDID, if they pass the check below.
4. Otherwise: sRGB, no conversion.

**EDID.** The values are the typical ones of the panel type, not measured for the unit, with 10 bits. For a wide panel this is
far better than assuming sRGB: the error drops from clearly visible (red and green much too strong) to small. Checks before they
are used: every primary inside sane limits, white within 0.02 of D65, and the triangle at least 1.15 times the area of sRGB
(P3 is 1.36 times). A smaller triangle counts as sRGB, so normal screens pay nothing. From the EDID we take **only the primaries**:
the curve stays the sRGB curve and white stays the white of the screen, so greys keep exactly their numbers and brightness looks
as in every other program.

**The danger.** A monitor switched to its sRGB mode in its own menu usually still reports wide primaries. We would correct a
second time and the colours would be too dull. No program can detect this. So the user gets one choice, **Colours of the screen**:

- **Automatic** (default): the order above. A line below says what was found: "Wide screen, from the screen's own data",
  "Profile: name", "Windows manages the colours" or "Standard screen".
- **Standard (sRGB)**: no conversion. For a monitor in sRGB mode.
- **Wide**: the screen's own data even if a profile says otherwise; if there is none, Display P3.

The choice is kept per monitor in the settings file. It changes the window at once, without rendering again.

**How the user tells by eye** (help text of the setting): open a portrait and a photo with red and green, and hold a good phone
or a print beside the screen. Too colourful, faces red-orange, grass like neon: the screen is wide, choose Automatic or Wide.
Pale and greyish against the phone: the monitor is in sRGB mode, choose Standard. Warn in the same text: when the setting is
right, other programs on this screen (Explorer, most viewers) still show the same file stronger, because they do not correct.
Assigning a profile in Windows or turning on its automatic colour management makes them agree.

### Matrix and LUT profiles

- Matrix profiles (three primaries, three curves) are what monitor makers and the simple modes of calibration tools write.
  `parseRgbProfile` already reads them. M1 uses their primaries, M3 their curves.
- LUT profiles (`A2B`/`B2A` tables): many also carry matrix tags, then those are used. LUT only: handled like "no profile", and
  the line says "The profile of this screen cannot be used". Full LUT support would need a library such as lcms2 and a 3D table
  on the GPU. Left out.
- The calibration curves in a profile (`vcgt`) are loaded into the graphics card by Windows. Not our job.

### Where the conversion runs

In the four fragment shaders of the window, as one shared function: sRGB curve to linear, 3x3 matrix, clamp, curve back.

- No second pass, no extra image, no change in `render` or `CVLight`, no new rendering when the monitor changes.
- When nothing has to be converted (cases 1 and 4) a flag skips the function: zero cost. Otherwise a few operations per drawn
  pixel, and the window draws only when something changed. Measure on an integrated chip at 4K; above 0.3 ms per frame use two
  sets of pipelines instead of the flag.
- The **user interface** takes the same path, so its colours and greys are right too, and it fits Windows' compatibility switch.
  Colours with transparency are divided by alpha before and multiplied after.
- Not in the tone kernel: the preview would then belong to one monitor, clipping marks and histogram would measure the monitor
  instead of the file, and thumbnails, JPEGs and the interface would need a second solution anyway.

| Part | Relation |
|---|---|
| Thumbnails, JPEG viewing | sRGB textures through the same shader. Right without more code |
| Before/after and comparison slider | Both sides are photo textures, same path |
| Clipping marks | `marked_texture.frag` decides on the value of the file, before the conversion. The mark colours are converted like the interface |
| Histogram, clipped count | From the picture in `render`, which is the image of the window. The conversion for the monitor must stay in the shader, after it. They describe the file and never the monitor |
| `drawToImage`, `--screenshots`, tests | Conversion off, pixels stay sRGB, references unchanged |
| A screenshot taken with Windows | Holds monitor numbers, as with every colour-managed program. Cannot be avoided |
| Wide photo (W2) | Its texture is marked "Display P3" and gets a second matrix, P3 to screen. On an sRGB screen this clips to sRGB |

Moving to another monitor, a new profile, HDR switched: the three SDL events and "window got the focus" read the state again
(cheap, compares names and numbers), set the matrix and ask for one frame. A window over two monitors uses the one SDL names.

**Other systems.** `system/screen_colours.h` answers one question: `ScreenColours screenColours(SDL_Window *)` with "the system
manages", the bytes of a profile, or primaries and white. Linux first answers "sRGB" (later: colord or the EDID in `/sys`).
macOS answers "the system manages", because there the window is tagged and the system converts. Maths and shaders are shared.

## 4. Packages

One at a time, in this order. Lane C (window) for M1 to M3 and W2; W1 has no window code.

| # | What | Files |
|---|---|---|
| M1 | Wide screens without a profile, and profiles by their primaries. Automatic only, with a start option `--screen-colours standard` to switch it off | New: `system/screen_colours.h`, `screen_colours_windows.cpp`, `screen_colours_linux.cpp`, `logic/screen_matrix.{h,cpp}` (checks and matrix, no GPU), `shaders/to_screen.glsl`. Changed: the four `.frag`, `gpu/ui_renderer.{h,cpp}` (flag and matrix as a uniform), one line each in `graphics.cpp`, `application.cpp`; the profile reader of `rawio` gets a public header |
| M2 | The choice Automatic / Standard / Wide per monitor, the line that says what was found, the help text, reaction to the events | New: `app/screen_colour_tasks.{h,cpp}`. Changed: settings file, `main.rml`, `en.json`, `hu.json`, lines in `application.cpp` |
| M3 | Curves of matrix profiles (calibrated screens): a table of 1024 values per channel as a small texture; the message for LUT-only profiles | `logic/screen_matrix.cpp`, `to_screen.glsl`, `ui_renderer.cpp` |
| W1 | Display P3 files without the window: `colours` in the render request and in the export options, P3 matrix, P3 profile. **Done on 2026-12-30, together with Adobe RGB, ProPhoto and "Colours" in the export dialog of W2; see K7 in [colour-correctness-plan.md](colour-correctness-plan.md)** | `model/render.h`, `model/image_writer.h` (`srgb_profile` becomes a kind of profile), `render_setup.cpp`, `color/profile.{h,cpp}` (matrix by name), `rawio/icc_profile.{h,cpp}`, `jpeg.cpp`, `tiff.cpp`, `exif.cpp`, `core/export.cpp`, `job_commands.cpp` |
| W2 | "Colours" in the export dialog; the preview of the editor renders in the chosen space and its texture is marked | `export_dialog.cpp`, `picture_flow` (after structure step 3), `photo_texture`/`display_pictures` (the mark), `ui_renderer.cpp` (second matrix), texts |

Different from the plan in M1 and M2:

- The option is `--screen-colours=standard`, also `automatic` and `wide`.
- Two sets of pipelines instead of a flag, so a screen that needs nothing runs the same shader code as before.
- DXGI reports Auto Color Management like a plain screen, so only `DisplayConfigGetDeviceInfo` is asked. If it does not answer, Automatic converts nothing.
- Windows' compatibility switch for old programs is not supported: Windows manages then, and we convert nothing. With the switch on for
  `phausis.exe` the colours would be too strong. It is off unless the user sets it.
- A profile with tables only counts as no profile. The message for it comes with M3.

M1 alone already fixes the owner's screen. W1 and W2 are worth doing only if Display P3 is wanted for photos with the
"Built-in" or a DNG profile; otherwise stop after M3.

### Risks

- Advanced Color not detected: correction twice, dull colours. The state must come from Windows (`DisplayConfigGetDeviceInfo`,
  advanced colour information), not from "no profile". Verify on a real machine before M1 is merged.
- `GetICMProfileW` names Windows' default sRGB file when nothing is assigned. So "plain sRGB profile" must fall through to the
  EDID in Automatic. A user who assigned sRGB on purpose to a wide screen chooses Standard.
- Wrong EDID (some TVs, adapters, remote desktop): the checks, then the choice Standard.
- Users may find correct colours "dull" beside other programs. The line under the setting and the help text must explain it.
- 8 bits in, 8 bits out: coloured gradients can show steps after the matrix. Greys are exact. Dithering in the shader is the
  cure, only if steps are seen.
- W1: `fadeToWhite` keeps the sRGB brightness weights for P3 (they differ by about 0.02), so `CVLight` stays untouched. Only
  colours above white are affected. W2 shows a P3 preview on an sRGB screen hard-clipped.

### Tests (few)

- `screen_matrix`: sRGB primaries give "no conversion"; the P3 primaries give the known matrix and grey stays grey; a broken or
  small triangle gives "no conversion"; a matrix profile read from bytes gives its primaries.
- The existing reference images and screenshots must stay bit-identical after every package. This is the main check.
- W1: the P3 profile, read back with `parseRgbProfile`, has the P3 primaries; one render of a strong red differs from sRGB while
  a grey pixel is identical; a look photo asked as P3 comes back as sRGB with the note.

### Only a real screen can tell

- Wide screen without a profile (the owner's): Automatic against a phone and against Standard; skin, red, green, the accent
  colours and greys of the interface.
- The same monitor in its sRGB mode: Standard is right, Automatic is too dull, and the help text leads to the fix.
- Auto Color Management on and off, HDR on: no double correction, no jump of brightness.
- Moving the window between a wide and a normal monitor.
- A calibrated screen with a matrix profile and one with a LUT profile (M3). Not available here.
- Steps in sky gradients; time per frame on a weak integrated chip.
- W: a P3 JPEG on a phone and in a browser beside the sRGB one.

## Left out

Adobe RGB, ProPhoto and Rec. 2020 files. Wide colours with a camera look. LUT-only monitor profiles and lcms2. A wide or HDR
swapchain (scRGB, 10 bit), so with Advanced Color on the window shows sRGB colours only, correctly. Soft proof and printer
profiles. Rendering intents other than clipping. Wide-gamut JPEGs in the viewer keep being cut to sRGB. Reading the EDID on
Linux. A colour space stored in the edit.
