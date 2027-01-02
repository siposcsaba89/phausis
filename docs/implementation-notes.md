# Implementation notes

Companion to [architecture.md](architecture.md): progress, decisions by the owner, and known bugs. Update it at the end of each step.

## Progress

Steps are numbered as in section 9 of the architecture.

| Step | State |
|---|---|
| 1. Kernels through clspv | Done on 2026-12-23. All seven files compile; one line must change before Vulkan. |
| 2. Reference images | Done on 2026-12-23 for the GeForce GTX 1080. Other graphics chips need their own set. |
| 3. C++23, CUDA and Qt app removed | Done on 2026-12-23. All 179 reference images are bit-identical. |
| 4. `color` and `model` | Done on 2026-12-23. All 179 reference images are bit-identical, 45 tests need no GPU. |
| 5. Core, part 1: edits, sessions, history | Done on 2026-12-23. All 179 reference images are bit-identical, 105 tests need no GPU. |
| 5. Core, part 2: loading, queues, saved files | Done on 2026-12-23. All 179 reference images are bit-identical, 183 tests need no GPU. |
| 5. Core, part 3: parameter and command lists | Done on 2026-12-23. All 179 reference images are bit-identical, 212 tests need no GPU. |
| 6. ImGui app removed | Done on 2026-12-23. All 179 reference images are bit-identical. |
| 6. Way to the screen: experiment | Done on 2026-12-23 on the GeForce GTX 1080: sharing works. Other graphics chips are tested later. |
| 7. `rawio` | Done on 2026-12-23. All 179 reference images are bit-identical, 259 tests need no GPU. |
| 7. `render` and a small command line | Done on 2026-12-23. All 179 reference images are bit-identical, 309 tests need no GPU, 10 need one. |
| 8. RmlUi app, first part | Done on 2026-12-23, with the real renderer. |
| 9. Kernels on Vulkan | Done on 2026-12-23 on the GeForce GTX 1080. All 179 images are within the tolerance, 48 of them identical. OpenCL is removed. |
| 10. Command line and MCP server | Done |
| 11. Editor complete | Done |
| 12. Gallery | Done |
| 13. Catalogue, blur detection, Linux, macOS, AI models | The catalogue, the measured sharpness and Linux are done. macOS is not started, of the AI models there is an experiment ([learned-demosaic-plan.md](learned-demosaic-plan.md)) |

## Decided by the owner

- Edits are saved in a file next to each photo. The place may change later.
- The old Qt app (`PixelLight/`) and the CUDA backend were deleted in step 3.
- C++23 instead of the planned C++20. C++26 is not used, because compilers support it only in part.
- MCP must offer every editing function the UI has.
- Computers without Vulkan do not need support.
- OpenCL C is preferred over GLSL.
- The kernels move to Vulkan right after the first window (step 9), compiled by clspv. Slang only for a kernel that gives trouble.
- The preview is not copied through main memory where this can be avoided, because a copy costs energy and time needed later.
- Tests on other graphics chips come later and do not hold up the window. The owner expects sharing to work there.
- Before other work on speed: responsive on small computers and low energy use.
- RmlUi instead of Qt Quick for the final app, after trying a test program.
- The ImGui app was removed before the new window exists. Nothing is built that the final app does not keep.
- The final app draws its own title bar, after trying it in the test program.
- The names and labels of the 11 shipped profiles are confirmed (2026-12-23). They are stored in edits, so they stay.

Still open: whether an AI must be able to edit in the open app window right after the first MCP version, or later.

## Step 1: kernels through clspv

All seven kernel files (22 kernels) compile with clspv `a2f3e19d` and pass `spirv-val`, without changes. On a GTX 1080 (driver 582.66)
every kernel loads as a Vulkan pipeline except the first one in `tone_mapping.cl`, which crashes the driver. The kernels were not run
on images, so their results on Vulkan are unknown; only a 3D table read was run. No other GPU was tested. No kernel was changed.

Fixed in step 9:

| Problem | Fix |
|---|---|
| `tone_mapping.cl:123` chooses between two buffer addresses (`gains[0]` or the last gain). When both kernels of the file are in one module, the NVIDIA driver crashes in `vkCreateComputePipelines`. | Choose the index first, then read `gains[index]`. Tested on a copy: both kernels load. |
| `pow` in `tone_mapping.cl` becomes a long exact version that needs 64-bit integers | Compile with `--use-native-builtins=pow`. The difference in results is not measured. |
| `--int8=0` stores each byte of a `uchar` buffer in 32 bits, without an error. `img_to_buff_rgb8` would write past its buffer. | Never use this option. For GPUs without 8-bit buffers, pack the bytes in the kernel. |

Limits to check on small GPUs, because Vulkan does not guarantee them in every version:

- The host runs almost all kernels in groups of 256. Vulkan before 1.4 guarantees only 128.
- 8 and 16-bit integers and buffers. The app must also enable these features when it creates the device.
- 16-bit normalised images, linear filtering of 32-bit float images (tone curves), and writing images without a declared format.
- The demosaic needs 16,200 bytes of local memory; 16,384 is guaranteed. With 32-bit values it would need 25,200.

The other suspects are harmless. The 3D table read returned the right entry for all 332,688 entries in seven table sizes. The image
size query and `atom_inc` compile. `#pragma unroll` in `convolv.cl` is partly ignored, with a warning.

clspv has no official binaries. Our own registry has a build of it as the port `clspv`, for Windows x64 and Linux x64. It is downloaded, not compiled:

- Classic mode: `vcpkg install clspv:x64-windows` (on Linux `clspv:x64-linux-dynamic`) `--overlay-ports=<vcpkg_custom_ports>/ports`. The tools are then in `<vcpkg>/installed/<triplet>/tools/clspv`.
- Manifest mode: add the feature `kernels` to `VCPKG_MANIFEST_FEATURES`. They are then in `vcpkg_installed/<host triplet>/tools/clspv` of the build folder.

Compile with `clspv --spv-version=1.3 --use-native-builtins=pow file.cl -o file.spv`.

## Step 2: reference images

`tools/reference` holds the renderer (`reference_render.cpp`), the list of photos (`photos.txt`) and `reference.py`, which creates
references and compares later results with them.

Configure a separate build folder with `-DCMAKE_PROJECT_render_INCLUDE=<repo>/tools/reference/reference.cmake`, build
`reference_render` (in `submodules/render/Release`), then run from the repository:

```
python tools/reference/reference.py create  <reference_render.exe> <photo folder> reference
python tools/reference/reference.py compare <reference_render.exe> <photo folder> reference
```

- Python needs numpy and pillow. The photo folder is the one that contains the paths in `photos.txt`.
- `compare` renders again and ends with exit code 1 when an image is outside the tolerance. It writes pictures of the differences
  to `reference/<chip>_failed`. A run takes about 20 seconds, or 50 when many images fail.
- One set is 199 images and 4.4 GB. It is not in git. Comparisons use `reference_vulkan/`, which can be made again from a commit that is known to
  be good. The first set, `reference/` from the old OpenCL code, was deleted when nothing used it any more.
  `manifest.json` in each set records the driver, the commits, and hashes of the photos and profiles.
- Eight 77D photos are rendered: linearised, demosaiced, twelve previews of 900 x 600 (two profiles, six edits), and the full-size
  export as 16 and 8 bits. The export is stored before JPEG compression.
- Synthetic inputs cover what 77D files do not reach: linearisation table, all four Bayer patterns, look tables, 3D colour tables.
- Tolerance: maximum 0.002 and mean 0.0001 of full scale, or one step for 8-bit images. The limits are at the top of `reference.py`.
- Checked: a second run is bit-identical. In a scratch copy with two changed kernels, 138 images failed and the other 41, among
  them all linearised and demosaiced ones, stayed identical.

Not covered: DNG files, X-Trans, OpenGL sharing, and the kernels the pipeline does not use (`convolv.cl`, `linearize_reorder`,
`sub_sampling_demosaic_image`, the `_fp` histogram).

The references include the bugs below on purpose. After fixing one, move the old set away and create a new one.

## Step 4: `color` and `model`

- `submodules/color` holds the colour maths moved from `CVLight`, in the namespace `color`. It links only Eigen.
- `submodules/model` holds the plain data and the interfaces `Renderer`, `PhotoSource` and `Analysis`. It links only `color`. The app does not
  use it yet; the first user is the core in step 5.
- `CVLight` uses `color`. `cvl::toNapalm` turns the sample type of `MosaicInfo` into a `napalm` type.
- `Geometry` knows the size of the sensor, the orientation and, since B5, crop, angle and turn.
- Removed because nothing used them: the counter that numbered profiles, `fit_poly` and `eval_poly`.

Build the tests with `-DBUILD_UNIT_TESTS=ON` (needs gtest) and run `ctest -C Release`. Each module also builds alone, without a GPU
library. For `model`, install `color` first.

Checked besides the reference images: all 11 shipped profiles load bit-identically in the old and new code, and the window of the ImGui
app shows the same pixels for one photo with both profiles.

## Step 5: changes to make first

From the review of the step 4 code. All six are done.

1. `model/photo.h`: `Metadata` gets make, model and an optional picture style. `PhotoInfo` gets `std::vector<color::CameraProfile>
   own_profiles` (never empty, each with two colour matrices and two temperatures) and `own_profile_is_approximate`.
2. `color`: a `ProfileStore` interface that lists the profiles of a camera model (id, label, picture style, provisional, camera
   default) and builds the final profile from a `ProfileId` and a calibration. One camera has several model names. Tests use a fake;
   the reader for the files follows in step 7.
3. `color`: `toString` and `parseProfileId`, separated at the last `@`, and one function for the as-shot temperature and tint. That
   calculation exists today only in `pixel_light.cpp:429-435`. Decide what it returns for a file without an as-shot value.
4. `model/render.h`: `RenderRequest` carries the final profile and the white balance numbers.
5. `model/error.h`: codes for invalid value, stale revision, read-only, input/output failure and access denied.
6. `model/edit.h`: `WhiteBalance::Custom` starts at 0 K, which leads to a division by zero in `ColorTemperature::xyWite`. Remove the
   default values.

For the saved file: write floats so that they read back exactly and stay short (0.7, not 0.699999988).

## Step 5, part 1: edits, sessions and history

`submodules/core` can edit a photo, but no program uses it yet. This part describes one photo in memory; loading and saving follow in part 2.

| Class | Job |
|---|---|
| `Document` | The edits of one photo: current state, history, revision number. Applies patches and starts sessions. Prepares the request for the renderer. |
| `EditSession` | One change in progress, such as a slider drag. Holds only the values that were set. |
| `History` | Entry 0 is the unedited photo, then at most 100 edits. |
| `PhotoProfiles` | The profiles this photo can use, and which one is the default. Turns "as shot" into numbers. |
| `edit_rules.h` | Checks values and applies a patch. Names and ranges come from the parameter list. |

Decided while building, because the architecture leaves it open:

- A file without an as-shot value gets about 5500 K, as in the app today. Profiles have no default of their own yet.
- Ranges are those of the sliders in the old ImGui app, except temperature: 1700 to 50000 K instead of 1000 to 10500. The colour table ends near
  1667 K, and photos taken in shade can be above 10500 K.
- Numbers taken over from the as-shot value are not limited to these ranges. Otherwise changing the temperature could also move the tint.
- Curve points must be from 0 to 1, and no two may have the same x. Two such points would divide by zero in the curve code.
- The white balance mode is written `as_shot` or `custom`. Setting only `custom` keeps the look and stores its numbers.
- If a patch sets a profile and only one of temperature and tint, the other one is calculated with the new profile.
- If several versions of a default profile exist, the newest one that can be built is used.
- The revision number grows with every change of the current state, so undo gives a new number and not the old one.

## Step 5, part 2: loading, queues and saved files

The core can now load photos, run commands on them in order and save the edits. Real decoders and the real renderer follow in step 7; the
tests use fakes, and real files in a temporary folder.

| Class | Job |
|---|---|
| `Workspace` | Owns the documents of all photos. Loads them on workers, keeps one queue of commands per photo, saves, and releases documents that are not in use. |
| `commands.h` | The first commands, as functions: load, apply, commit, undo, redo, go to an entry, copy settings, white balance from a point. |
| `EditFiles` | The only class that knows where edits are stored. |
| `FileSystem`, `Workers` | Access to files and threads. Tests replace them, and the clock. |

How a program uses it:

- It creates the `Workspace` with its services and calls `runPending()` from its main loop. The `wake` function tells it when to do so, and
  `nextDeadline()` when the next save is due. Completion functions and events come only from `runPending()` and the destructor.
- To exit it calls `waitUntilClosed()`, or `close()` and then `runPending()` until `isClosed()`. Commands that wait for a file or the
  renderer are cancelled, the others still run, and everything is saved. `unsavedPhotos()` lists what could not be saved.
- Edit sessions must end before the `Workspace` is destroyed.
- A commit takes its place in the queue only through the command `commit`. `EditSession::commit()` changes the document at once.

The saved file `IMG_1.CR2.phausis.json` has one line per history entry. `position` is the current entry, so the current state is not
stored a second time. `photo_name`, `photo_size` and `photo_hash` find the edit after a rename. A missing setting gets its default value.

Decided while building, because the architecture leaves it open:

- The limit for documents is a number (200), not an amount of memory, because they hold no pixels.
- Saving starts 0.5 s after the first unsaved commit. A failed save is reported once and tried again after 2 s, then 4 s, up to every 60 s.
- Revision numbers start at the current time in milliseconds, so a number from before a restart is rejected too. The picker accepts older
  revisions of the same loaded photo, back to the last change of crop, angle or turn.
- Other programs' changes are recognised by the content of the file, not by its time.
- A file in the application data folder notes which file next to the photo it replaces. If that one changes later, it is used again.
- An edit found after a rename is renamed too, already when the photo is loaded. Otherwise a copy of the photo could take it as well.
- A saved file that exists but cannot be opened, for example because it is locked, is a failed load. Only unreadable content counts as corrupt.
- If a newer version changed the layout so much that nothing can be read, the photo is shown without edits and cannot be changed.
- `copy_settings` accepts white balance outside the slider ranges, and so does the picker. Any of the three white balance settings copies all.
- The profile is copied when make and model are equal. The same camera under another model name counts as a different one.

For the next parts:

- A change by another program is noticed only when the photo is loaded again or before the next write, as designed. While a photo stays
  loaded without new edits, the old version is shown.
- The macOS part of `file_system.cpp` was never compiled.

## Step 5, part 3: parameter and command lists

Clients can now ask the core which settings and commands exist, and run a command by name.

| File | Job |
|---|---|
| `param_list.h` | Describes every setting: name, label, unit, type, limits, default rule. The rules, the saved file and the commands use it. |
| `command_list.h` | Describes every command: name, arguments, handler and flags. `run()` checks the arguments and calls the functions of `commands.h`. |
| `value.h` | Arguments and results: the same kinds of values as JSON, but without a library. |
| `tests/parity_support.h` | One script of changes for all clients. A test for MCP gives `NamedClient` another function to send with, a window implements `Client`. |

- A new `ParamId` does not compile until the parameter list, the rules and copying handle it. Reading it from a saved file is checked
  only by a test, which covers new entries by itself.
- `run()` completes from `runPending()` like the functions. Bad arguments give an error that names them, and nothing changes.
- The commands are `get_photo_info`, `list_params`, `get_edit`, `set_params`, `reset_params`, `set_tone_curve`, `set_profile`, `list_profiles`,
  `set_white_balance_from_point`, `undo`, `redo`, `get_history`, `go_to_history` and `copy_settings`.
- Missing until later steps: `list_photos`, `auto_white_balance`, `render_preview`, `export_start`, `job_status`, `job_cancel`. No command is
  destructive or long-running yet.

Decided while building, because the architecture leaves it open:

- Arguments use an own small type instead of nlohmann-json, so no client is tied to that library or its version. A client that
  speaks JSON needs a short conversion.
- For a slider the list has the number of decimals and a scale, which is logarithmic for temperature. There is no separate step.
- The default is a rule: the value of a new `EditState`, the default profile of the photo, or as shot.
- Resetting only temperature or only tint keeps the other one. When both are back at the as-shot numbers, the mode is as shot again.
- A setting can always be set to the value it has now, also outside its limits or with a missing profile. Otherwise an AI could not
  send back what `get_edit` returned after the picker was used.
- `get_edit` returns temperature and tint under `calculated` while the white balance is as shot, so its `settings` can be sent back unchanged.
- `set_params` accepts every setting, also the curve and the profile, so that one call can change all of them in one history entry.
- `copy_settings` takes names of settings, not of groups.
- Numbers are returned as the shortest decimal that reads back exactly, such as 0.7.
- Text from files is returned as valid UTF-8 without control characters, at most 200 characters. Error messages have at most 1000.
- Edit sessions are not in the command list, because they live inside one process.
- In the application data folder, a photo whose path is already taken by the edit of another photo gets a file with its size and hash in the
  name. If the photo cannot be read for the comparison, the edit found by path is used and keeps the size and hash of its owner.

For the next parts:

- `run()` checks only that a photo path is a full path. The client must turn it into the real path and check the allowed folders
  before, otherwise two spellings of one file count as two photos. Such arguments have the type `Photo`.
- When a memory card is changed while its photos are loaded, the core does not notice it. A new photo at the same path then shows and changes
  the edits of the old one until it is loaded again.

## Step 7: `rawio`

`submodules/rawio` reads photos and camera profiles and writes JPEG, without a GPU, napalm or OpenCV. `raw_light`, the JPEG writer and the
reader for camera looks are removed from `CVLight`.

| Class | Job |
|---|---|
| `PhotoFiles` | Implements `model::PhotoSource`: CR2, ARW and ORF through `rawdecode`, DNG through the DNG SDK. It opens files only with the function it gets, normally `core::opener()`. |
| `readProfileFiles` | Reads `profiles/*.json` into a `color::ProfileStore` and returns a message for each file it had to leave out. |
| `JpegFiles` | Implements the new interface `model::ImageWriter`: a JPEG in memory or in a file. |

- One object can be used by several threads. The global start and stop of the SDK libraries is counted over all objects.
- Each call opens the file again, and `readInfo` does not decode the pixels.
- All values and samples are those of the loader before the move. `rawdecode` now also reads the lens and the picture style.
- Every error is a `model::Error` that starts with the file name. Files with X-Trans, other mosaics or no mosaic give `Unsupported`.
- Since then, linear DNG files open: `PATTERN_LINEAR`, three 16-bit values for each pixel. The DNG SDK applies the levels of each colour, the
  linearization table and the opcodes up to `OpcodeList2`, so black is 0 and white 65535, and the image is the active area.
  - `NapalmGpu` writes them straight into the image that otherwise comes out of the demosaic step. Highlights cannot be rebuilt,
    and the panel says so. Fringes are corrected only with data from the file or the lens list.
  - The source of a spot and the sharpness are found on one colour for each pixel, as if there were an RGGB mosaic.
  - Checked with files of the Adobe DNG Converter against the originals, with the same look (OM-1): the mean of each colour differs by less than 2 of 255, the
    sharpness by 2 to 4 %. Files of the 7M3, X-T50 and Z 6 were only looked at. Not tried: 8-bit files, picking the neutral point.
  - Noise reduction and sharpening, image version 27: a copy of the colours stays as the linear image (8 bytes per pixel instead of 2), and `RGBLinearize::copyColours()` takes
    the place of the demosaic in `Detail`. When there is no memory for the copy, the photo is shown without the detail work.
  - `photo_noise.cpp` measures the noise of these photos while they are loaded, in 30 to 60 ms: blocks of 64 x 64 pixels are sorted by brightness into 8 groups, and the 12 flattest of each give the
    variance of each band. A band may only have a certain share of the finer one, else it is texture, and the `NoiseProfile` is an upper limit. In a photo without any flat place
    fine texture can still be taken for noise.
- Corrections in DNG files, image version 26 (`dng_corrections.cpp`, `dng_gain_table.cpp`):
  - `GainMap` of a mosaic (list 2) and of the three colours (list 3) becomes `PhotoInfo::gains`, one gain per colour on a grid. `readCorrected()` applies it at the
    place of green, after the detection of clipping and the noise reduction. Blown areas get the gain of green on all channels, so they stay neutral. Of finished colours the DNG SDK applies lists 1 and 2.
  - A map is applied only when it covers all pixels of a colour and when all maps have the same grid or a single point. When the two greens differ by more than 0.5 %, their mean
    is used and the photo gets the note.
  - An opcode that is not applied and not optional is in `PhotoInfo::not_applied`: a notice each time the photo is opened, its name in the log and in `get_photo_info`.
    Opcodes that the SDK does not know no longer stop a photo with finished colours from opening.
  - With a gain map the light in the corners is not also taken from the lens list.
  - `ProfileGainTableMap` becomes `PhotoInfo::gain_table`, applied as in the SDK before the exposure. The exposure of the edit does not change its brightness. It counts for every
    profile. Tables that belong only to an additional profile in the file are not read.
  - The automatic exposure, the look fitter and the search for the source of a spot do not know the two gains.
  - `AsShotWhiteXY` is turned into the neutral with the first profile of the file.
- "Natural" of DNG files: `CameraProfile::is_natural` means a straight tone table and no default black, and Blacks works from there as with a camera look. `readProfiles()` adds one
  to each profile without a curve of its own. `contentId()` hashes the flag only when it is set, so the ids in saved edits stay. The order of `own_profiles` decides the default.
  - A saved edit always names its profile, so an edited Pro mode photo keeps the standard look. One without an edit, also with only a rating, starts with "Natural" now.
    Resetting the profile gives "Natural" too. The image version stays 27, because the picture of an unchanged request is the same.
  - The Pro mode photo without noise reduction and sharpening is within 1.7 of 255 per pixel of the DNG SDK without a curve, two Expert RAW photos within 0.3 and 1.0.

Compared with the loader before the move, on real files outside git:

| Files | Result |
|---|---|
| 1396 CR2 of the 77D, among them all 560 of 2020 | Every field, all samples and the previews at three sizes are identical. Only the lens is new. |
| 1687 DNG of the 77D and one sample of the DNG SDK (ILCE-7RM4) | Every field, all samples and all previews are identical. |
| 8 ARW (ILCE-6300, 7M3, 7M4; all supported kinds), 3 ORF and 1 CR2 (EOS 5D Mark III), CC0 files from raw.pixls.us | Every field, all samples and all previews are identical. Only the lens is new. |
| 13 other samples of the DNG SDK, 10 RW2, 5 JPEG, 6 reduced-size or floating-point files from raw.pixls.us | Rejected before and now. The SDK samples have no mosaic. |
| 11 profile files, 18 camera names | The final profiles are bit-identical. |
| One JPEG of 1501 x 1003, quality 99 | The files are identical, although the new code uses the TurboJPEG 3 functions. |

Previews are identical because OpenCV used the same JPEG library. The picture style equals the one of `collect.py` for all 1396 CR2.
All tests also pass with AddressSanitizer (heap and global variables, not the stack; the DNG SDK itself is not instrumented), and so did 48,000 synthetic files with random damage.

Bugs fixed on the way:

- Errors that were created but not thrown, and forward matrices read past the end of the list. With only one, it is used for both lights.
- Damaged strip sizes in a CR2 could make `rawdecode` write outside its buffer.
- Photos with names outside the Windows code page could not be opened.

Decided while building, because the architecture leaves it open:

- `rawio` reads the profiles, with nlohmann-json as a private dependency. `color` stays free of files and libraries.
- `model` has an interface for JPEG writing, because the core needs it for export and `render_preview` and must not use `rawio`. A colour
  profile and EXIF can be added to `JpegOptions`.
- An existing file is an error (`AlreadyExists`, a new code) unless the caller asks to replace it. The image is written under a temporary name
  first.
- Profile files have the new fields `name`, `version`, `label` and `default`. Without `quality` a profile counts as provisional. The same
  profile twice is no error. `multi_fit.py` writes a changed fit of a known name as the next version in its own file.
- The picture style of DNG files stays empty. Their own profile is the default anyway.
- Profiles in a DNG whose tables use the sRGB encoding are left out, because the pipeline would read them wrongly.

For `render` and the next parts:

- `PhotoInfo::sensor` describes the samples of `readSensorData`: one plane without padding, 8 or 16 bits. `active_area` is still to be cut out.
- `gain` and `shadow_scale` go into `ColorParameters`, as `tools/reference/reference_render.cpp` shows.
- `own_profiles` always has at least one profile, each with two colour matrices, two forward matrices and two temperatures.
- `encodeJpeg` takes 8-bit images only. Rounding to 8 bits is the job of the renderer.
- The JPEG writer does not check whether the target is a raw photo or the source. This safety rule belongs to the core.

Not checked: the macOS part of `file_writer.cpp` was never compiled.

The tool `mosaic_train_data_gen` and `CVLIGHT_DATA_COLLECTION` were removed on 2026-12-23: the owner does not need them, and the kernel
`sub_sampling_demosaic_image` stopped on the GTX 1080 and probably restarted the graphics driver. The last commit with the tool is `2f95925`.

## Step 7: `render`

This section describes the state before step 9, with OpenCL. The division and the rules still hold; `open_cl_gpu.h` is now `napalm_gpu.h`.

`submodules/render` implements `model::Renderer` with OpenCL through napalm and the kernels of `CVLight`. `plengine` is removed. The only
public class is `GpuRenderer` (`render/gpu_renderer.h`). It takes a `PhotoSource` and two options: the memory limit for photos and the folder
for compiled kernels.

| File | Job |
|---|---|
| `scheduler.h` | The render thread, two threads that read files, the queue, the photos in graphics memory, repeating after a failure |
| `gpu.h` | Small interface for one graphics context. The tests put a fake in its place. |
| `open_cl_gpu.h` | The real one. The reference tool uses it with a listener that sees the images between the stages. |
| `render_setup.h` | Turns a request into numbers and tables for the kernels |
| `strips.h`, `checks.h`, `probe_area.h` | Dividing images, checking requests and sensor data, the average colour of a circle |

How it works:

- A request is done in steps: load the photo into graphics memory, then one strip after the other. Before each step the most important request
  that can go on is chosen again. A request that has started is not replaced.
- One of the two reading threads serves only visible previews and probes, so a slow file of an export cannot hold them up. Each thread reads one
  photo ahead at most. A photo that is already on the GPU is never held up by a file.
- Photos stay on the GPU up to 256 MB, which is one photo of 24 megapixels (183 MB). The one that was not used for the longest time goes first.
  The visible photo and photos that a waiting request needs always stay, so an export in the background can hold a second one.
- Strips aim at 8 ms and have at most 2 million pixels, which limits the memory for the stages. Visible previews use this maximum.
- After a GPU failure the context and all photos are given up, the files are read again and finished strips are kept. The second failure of the
  same request is reported as `GpuFailure`.
- Completions run on the render thread, also those of rejected requests, and must be short. Closing completes everything with `Cancelled` and
  waits for a file that is being read.

Decided while building, because the architecture leaves it open:

- `region` is a part of the image that `render()` returns for the whole region. That is the upright sensor without its border, and
  the cropped one when crop exists.
- A probe has the priority of a visible preview, and its radius is a share of the width of the sensor. Only pixels inside the image count.
- A pixel counts as clipped when a channel is shown as 255 after rounding to 8 bits.
- An output side has at most 65535 pixels and an image at most 268 million. An unknown `process_version` gives `Unsupported`.
- Kernels are stored in `Phausis/kernels` in the user's cache folder.

napalm changed for this: errors are thrown as `napalm::Error`, the best usable device is chosen, the key of a stored kernel contains device,
driver, options and source, and all work goes through `OpenCLContext::submit()`. It refuses images larger than the device allows, because the
NVIDIA driver accepts them and then resets the graphics device.

The small command line of this step was replaced, see "Work packages A2, A4 and A5".

Measured on a GeForce GTX 1080 with one CR2 of 6000 x 4000, on a computer that others used at the same time. Medians of 9 to 60 runs, in three
rounds:

| Work | Time |
|---|---|
| Read and decode the file, on a reading thread | 161 ms |
| Load, linearise and demosaic, the longest step that blocks the render thread | 19 to 21 ms |
| New renderer to the first preview of 1500 x 1000 | 190 ms |
| Preview after a slider change: 900, 1500, 2560, 3840 pixels wide | 1.5, 3.8, 16, 31 ms |
| Preview of 1500 x 1000 while an export runs | 5 to 6 ms, the slowest 16 ms |
| Export of 6000 x 4000 without the JPEG | 43 to 46 ms |

These include the copy to main memory. With the photo open and a preview of 1500 x 1000, the program uses about 350 MB of graphics memory, 60 MB
of memory shared with the GPU, and 100 MB of main memory (620 MB reserved, of which about 280 MB is there before the renderer starts).

Tests: `render_tests` (39) and `napalm_tests` (8) need no GPU. `render_gpu_tests` (10) have the label `gpu`; `ctest -LE gpu` leaves them out.
All render tests and the command line also pass with AddressSanitizer and UBSan, with the graphics driver.

What the reference images cover: the queue, the strips and the OpenCL code of `render`. The full-size exports are the results of `render()` in 16 and 8
bits, and the previews and histograms come from the same calls. Not covered by them: `Rgba8` and `Rgb16` previews, which a test compares with `Rgb8`;
regions, thumbnails and analysis; 8-bit sensor data; and the clipped share, which a test counts in the 16-bit image.

For the next parts:

- A client passes results to its main thread with `Workspace::post()`.
- Edits that cannot be saved next to the photo go to `core::defaultEditFolder()`. All clients must use it.

Not checked: other graphics chips, Linux and macOS.

## Step 8, part 1: the window

`clients/desktop` is the real window: RmlUi 6.3 and SDL 3 on our own Vulkan device. It knows only
`model::Renderer`; `src/app/main.cpp` gives it the real one from `render`.

| Program | Use |
|---|---|
| `phausis.exe [photo or folder]` | For users. Options: `--native-title-bar`, `--log-frames`, `--validate`, `--graphics-chip=intel` (a part of the name, or `automatic`; goes before the setting), `--layout=computer` (or `automatic`) |
| `phausis_dev.exe --fake-renderer [photo]` | Shows the preview stored in the file, brighter or darker, with a badge "TEST RENDERER". `--delay 250` makes it slow. |
| `phausis_validated.exe` | The same with mimalloc, which the validation layer of vcpkg needs. Set `VK_ADD_LAYER_PATH`. |

The GPU tests run under the layer too when they are linked with mimalloc (`/INCLUDE:mi_version`), with `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and
`validate_sync` in `vk_layer_settings.txt`. On 2026-12-30, they gave no message, nor did the window with a moving slider and with two photos side by side.

Build it with `BUILD_DESKTOP=ON`. `BUILD_DESKTOP_DEV=ON` adds the two test programs. `--check <folder>` tries the window by itself, with copies of the photos `IMG_7784.CR2` and `IMG_7253.CR2` of that
folder; `--check-panel <photo>` and then `--check-panel-restarted <photo>`, both with the same `--settings <file>`, try the order of the sections.
`--check-graphics-chip <part of its name, or Automatic> --settings <file>` chooses the chip in the settings; the next run with the same file checks that it is used.
`--measure` and `--screenshots <folder>` do what they say. They use their own input events and ignore the real mouse.
The checks and screenshots run without a visible window. `--show-window` shows it, which also checks maximising, full screen and minimising: use it after a
change to the window itself. `--measure` and `--check-scrolling` always show it, because their times depend on the screen.
`--measure-previews <folder>` reads the largest previews of two photos in each subfolder; `--measure-large-view <folder>` times the large view of the gallery,
and `--screenshots <folder> --only-large-view <photos>` takes only its pictures; it gives marks and takes them back, so use copies.
`--check-touch <photo>` tries two fingers and a resting finger, in a folder with at least two photos.
`--layout=touch --touch-tour <folder for pictures> <photo>` opens every tool of the layout for fingers in both directions, saves a picture of each and changes the layout. It edits the photo. With `--part 1/5` to `5/5` it runs in parts, also at the same time:
editor and gallery sideways, editor and gallery upright, and the rest.
`--check-gallery <folder>` changes edits in that folder, so use copies; `--check-scrolling <folder>` only reads. `--cache <file>` keeps the
thumbnails of the user out of all this.

How it is divided:

| Folder | Content |
|---|---|
| `src/logic` | Controls from the parameter list, the change in progress, zoom, reasons to draw. No window, no GPU |
| `src/gpu` | Device, swapchain, our RmlUi renderer, the images the renderer writes into, or a picture from memory |
| `src/app` | RmlUi elements, main loop, `PictureFlow` |
| `src/system` | One file for Windows and one for Linux. |
| `ui` | Layout and style. They name no setting; the style may add colours to a rail. |
| `dev` | Test renderer and checks. Not part of `phausis.exe` |

- Text uses Segoe UI from the Windows font folder. It must not be copied or shipped. Inter (SIL Open Font Licence) is shipped for
  computers without it.
- A frame waits at most 8 ms for its picture, so slider and picture usually change together. A slow renderer never stops the window.
- Pictures from memory have at most 1 megapixel while something moves, then full size.
- Class names in RCSS are global: a class `empty` on the panel once got the layout of the empty canvas. No check found that.

How the preview reaches the window is described in step 9.

Actions, values and pictures:

- `ACTIONS` in `logic/actions.h` has every action of a button or a key: name, keys, scope, whether it works while typing and repeats. `Action("name")` with
  an unknown name does not compile. The parts of the window add what an action does with `Actions::add()`; `--check` finds one that nobody has added.
- For a button, RML has `act('name')`, `on_name` and `enabled_name`. They exist for every action without more code.
- Every other value of `WindowContent` that RML uses is in `forEachField()` below the struct. `Ui::show()` marks only values that have changed.
- `PictureFlow` (`app/picture_flow.h`) asks for pictures and shows them, also before, the comparison, JPEGs and the tones of the curve. `Application` tells it
  the tool and whether the photo is dragged, and decides when a frame is drawn.
- `PhotoTool` (`logic/photo_tool.h`) is what the pointer does on the photo. `PickerTool`, `CropTool` and `SpotTool` derive from it. Presses, clicks, the
  wheel and the cursor go to the open tool; moves, releases, Escape and timers to all, so a drag ends also when its tool was closed meanwhile.

Measured before step 9 with the test renderer on the GTX 1080, before the change of the font. The shared images are removed since:

| Test | Memory | Shared image |
|---|---|---|
| Idle for 30 s | 0 frames | 0 frames |
| Slider to finished frame in the window, 1600 x 900, with the wait for the screen | median 16.6 ms, 95 % 16.9 ms | median 16.7 ms, 95 % 16.9 ms |
| Without the screen, 1600 x 900 | median 6.8 ms | median 5.4 ms |
| Without the screen, 3840 x 2160 | median 5.1 ms, 1 megapixel | median 24.2 ms, full size |
| First frame, first picture after the start | 336 and 455 ms | 221 and 372 ms |
| Private memory with a photo | 261 MB | 267 MB |

Open:

- Profile and tone curve are shown as text only. Gallery, histogram and export are missing.
- A double-click on the rail beside the thumb leaves two entries in the history: the jump and the reset.
- Lost graphics device: the edits are saved and the program closes. It does not start the device again. Never tried.
- The program has no icon of its own.
- Not tested: other graphics chips, two screens with different scaling, touch, the message box when saving fails at the end.

## User interface test

The test program `rmlui_test` is a small photo editor window with RmlUi 6.3, SDL 3, OpenGL 3.3 and OpenCL. It is not part of this repository.
Its README explains how to start and measure it. Measured on 2026-12-23 on a GeForce GTX 1080 with a 6000 x 4000 JPEG:

| Test | Result |
|---|---|
| Idle for 30 s | 0 frames drawn, 0.00 % GPU |
| Slider to finished frame, 1600 x 900 | median 1.7 ms, 95 % 7.0 ms, without waiting for the screen |
| Slider to finished frame, 3840 x 2160 off screen | median 4.2 ms, 95 % 5.3 ms |
| Fast gallery scroll, 5,000 items | median 2.5 ms of work per frame, no frame over 25 ms, 16 % of visible cells still empty |
| Memory | 553 MB, of which about 255 MB comes from creating the OpenCL context |

The OpenGL texture written by OpenCL is shown without a copy (`SetTextureHandle`). Useful for the real app:

- Waiting with `DwmFlush` instead of the vsync of the driver used 18 ms of CPU time for 5 s of a blinking cursor, instead of 151 ms.
- Padding the kernel size to groups of 16 x 16 cut a kernel at 4K from about 7.6 to 2.3 ms.

The own title bar works on Windows (`src/title_bar.cpp` there). What it needed:

- A window subclass that answers `WM_NCCALCSIZE` and `WM_NCHITTEST`. RmlUi's element under the pointer decides between drag area,
  maximise button and content. `HTMAXBUTTON` is what makes Windows 11 show its layout menu.
- Messages for the maximise button never reach RmlUi, so its hover and pressed look is set by us, and the sleeping main loop is woken
  with an event.
- SDL still counts the height of the system title bar. The window size is corrected at the start and after full screen, and
  `WM_GETDPISCALEDSIZE` is answered with `FALSE`.

Not tested for the title bar: two screens with different scaling, and a taskbar that hides itself. Linux has its own code (`system_linux.cpp`), macOS needs it.

Intel graphics (Arc Pro 140T) ran `--check` and `--check-gallery` in December 2026. Not tested: AMD, Linux, macOS, RmlUi on Vulkan, and scaling other than 100 % beyond one view at 150 %.

Qt Quick was not tried. Building it with vcpkg filled the drive: the debug build alone needs about 30 GB. Use ready-made packages if Qt is
ever needed.

## Step 6: the ImGui app is gone

`submodules/plengine/examples` and `viewer_check` are removed. The last commit with them is `f94b6ee`. The camera profiles moved to
`profiles/`. Worth keeping from it: shared images are released first, then the compute context, then the window with its graphics context.
napalm's OpenGL sharing was removed in step 9.

The owner's computer (GTX 1080, driver 582.66) lists `cl_khr_external_memory_win32` and `cl_khr_external_semaphore_win32`, with opaque
Win32 handles for images.

## Step 6: way to the screen

Replaced by step 9; kept for its measurements.

The test program `vulkan_display_test` shows an image written by OpenCL in a Vulkan window without a copy, with RmlUi around it. It is not part
of this repository. Its README has all results and lessons. Measured on a GeForce GTX 1080 with driver 582.66:

| Test | Result |
|---|---|
| Sharing, 36 cases from 1 x 1 to 6000 x 4000 | every pixel right |
| Slider to finished frame, 1600 x 900 / 3840 x 2160 | median 1.5 / 3.8 ms |
| The same at 3840 x 2160 with a copy through main memory | median 8.3 ms |
| Unfinished pictures on the screen | 0 of about 60 read back |

- The copy is written and tested. It stays as the last way for computers that cannot share, until step 9.
- The device of OpenCL and Vulkan is matched by the device UUID only. NVIDIA's OpenCL returns a wrong driver UUID.
- The SDL 3 of vcpkg has no Vulkan support. The surface is created from the window handle.
- Not explained: two early runs drew about 50 frames in 30 s without input, six later ones 1 or 2. Check this in the real app.

What drivers list for OpenCL on Windows, from public reports at opencl.gpuinfo.org (a sample, not measured by us):

| Maker | Sharing with Vulkan |
|---|---|
| NVIDIA | all needed extensions |
| Intel | the base extension, but not the one for Windows handles. The source of Intel's driver accepts such a handle anyway. |
| AMD | none of them, in three full reports. OpenCL can share with Direct3D 11 there. |

## Step 9: kernels on Vulkan

The kernels run on Vulkan, on the device of the window, and write straight into the image that the window shows. OpenCL and
all sharing between APIs are removed. The last commit with both backends is `1e4c0de`.

| Part | Where |
|---|---|
| Kernels as SPIR-V | `submodules/CVLight/src/kernels/spirv`, made by `tools/compile_kernels.py` |
| Vulkan backend | `submodules/napalm/napalm_Vulkan` |
| Interface between window and renderer | `render/display.h`: `Display` and `WindowImage` |
| Three images that take turns | `clients/desktop/src/gpu/display_pictures.*` |

After a change of a kernel, run this in `submodules/CVLight` and commit the result:

```
python tools/compile_kernels.py <folder tools/clspv of vcpkg, see step 1>
```

The test `CVLight_kernels_are_compiled` needs no GPU and fails when a kernel was changed without this. Building Phausis does not need clspv.

How it works:

- Arguments, bindings and the size of push constants come from the reflection that clspv writes into the SPIR-V. A buffer that is `const` in the
  kernel counts as only read. Before a kernel starts, `napalm` checks all its arguments together and places one barrier if one is needed.
- Numbers in kernel arguments must have 32 bits. The reflection refuses others with an error.
- Without a device from outside `napalm` makes its own, for the command line and the tests. A missing feature or a too small group size is named in the error.
- `robustBufferAccess` is on, because reading outside a buffer has reset the graphics driver before.
- `RenderRequest::for_window` asks for an image of the window. Then `RenderResult::display_image` is set, and `image` has only size and format.
  Only `Rgba8` requests of a renderer with a `Display` do this. Everything else gets pixels in main memory.
- `RenderStatistics` are filled in both ways, for the visible preview.
- The window creates the renderer after its device, and the renderer must be destroyed first.
- There are only three images for the window. While all are in use the render thread waits, and exports with it. A second view, such as the gallery,
  must not hold them.

Compared with the OpenCL references: 48 of 179 images are identical, 131 are close, none is outside the tolerance.

| Images | Largest difference, of full scale |
|---|---|
| Linearised, demosaiced, and colour without tables | none |
| 8-bit export | 1 step, at single pixels |
| Synthetic table for looks | 0.000061; the tolerance is 0.002 |
| 16-bit export with a camera look | 0.000015, one step |
| Previews | 0.000007 |

Only steps with table lookups or `pow` differ. The probable cause is the precision of `pow` and division, which was not tested separately.

`reference_vulkan/` holds the same 179 images made with Vulkan while OpenCL still existed. Compare with this set from now on; after the removal of
OpenCL all 179 were identical to it. It is not in git. `compare` writes `<chip>_failed` beside the set it reads.

Measured on the GTX 1080 with `IMG_7784.CR2`:

| Work | OpenCL | Vulkan |
|---|---|---|
| Preview with copy to memory: 900, 1500, 2560, 3840 pixels wide | 1.5, 3.8, 16, 31 ms | 1.3, 3.0, 17, 31 ms |
| Export of 6000 x 4000 without the JPEG | 43 to 46 ms | 37 ms |
| Input to finished frame in the window without the screen, 1600 x 900 / 3840 x 2160 | not measured | 2.2 / 17.9 ms |
| The same at 1600 x 900 with the wait for the screen | not measured | 16.7 ms |

Idle for 30 s draws no frame. The first picture appears 520 ms after the start, and the program then uses 645 MB of private memory.

Changed for development: `--shared` is gone, and `--check` and `--measure` also work with the real renderer.

The validation layer, with its synchronization checks, reports nothing for the window, for the GPU tests of `render` and for those of the backend.

Not tested: chips other than the GTX 1080, chips with only one queue family or without a needed feature, Linux, out of memory, and a lost device.

## Known bugs

Found by reading the code. Not reproduced by running the app, unless the text says so.

Image quality:

- Bright blue skies can become cyan close to white, because the camera look bends each channel by itself. The clipping is not the reason any more.
- White balances near the limits (for example 1700 K with tint 100) give a useless matrix for a profile without forward matrices. Profiles from
  `rawio` always have them.
- The temperature slider starts at 1000 K, but the table ends near 1667 K (`color/src/color_temperature.cpp`, `temp_table`).

Loading and GPU:

- `updateCameraProfile` reads two colour matrices and two temperatures also when the profile has only one
  (`color/src/profile.cpp`). Profiles from `rawio` always have two.
- `UserCameraProfile` keeps a plain pointer to its profile (`color/include/color/profile.h`), which must not outlive a list of profiles.
- `calculateLookUpTable` divides by zero for two curve points with the same x. The core and the renderer refuse such curves.
- After a real reset of the graphics driver, the renderer cannot recover on the device of the window, which is lost too: the window saves and closes.
  Not tried with Vulkan. With OpenCL no new context could be created in the same process.
- When another photo appears at the same path, as on a changed memory card, the renderer shows the old one while it is in its cache.
- Two photos side by side that need more than 256 MB together are loaded again in turns.

## Profile fitting with the owner's photos

Tested on 2026-12-23 with photos from the owner's 77D. All 560 files in the folder decode without errors. Errors are mean Delta E 76
against the camera JPEG, with only the exposure fitted per photo.

| Camera style | Scenes | Shipped 77D profile | New fit, on scenes left out |
|---|---|---|---|
| Auto | 10 | 3.5 | 3.0 |
| Neutral | 16 | 3.5 | 2.2 |

- The shipped profile states 2.4 for unseen scenes. On these photos it is worse, mostly on two ISO 6400 indoor photos (6.3 and 5.7).
- 472 of the 560 photos use the style "Neutral", but the shipped profile copies "Auto". A Neutral profile would help this owner most.
- The new profiles are only a test in `build/reference_work/looks_*` and are not shipped.
- `multi_fit.py --looks` refuses photos without an entry in `ATTRIBUTION.json`, unless `--origin` and `--licence` state where all
  of them come from. File names are not written then.
- `multi_fit.py --looks` fails when the listed files are in subfolders. Copy them into one folder first.

### The Neutral look of the 77D (2026-12-24)

`profiles/Canon_EOS_77D_2.json` is fitted from 28 scenes. Mean Delta E 76 on 25 other scenes in the style "Neutral", with the exposure
fitted per photo, and with the exposure of the file:

| Colours | Mean | Worst scene | Without fitted exposure |
|---|---|---|---|
| Look "Auto" | 3.65 | 8.2 | 5.0 |
| Built-in | 2.98 | 6.5 | 3.3 |
| Trial with 16 scenes, `matrix_hsm` | 2.62 | 6.0 | 3.0 |
| Look "Neutral", `matrix_stage` | 2.44 | 5.4 | 3.0 |

- Leaving out one day at a time (57 scenes, 17 days): `matrix` 2.42, `matrix_hsm` 2.31, `matrix_stage` 2.23, `full` 2.07. `matrix_stage` is the
  simplest within 0.2 of the best. `--variant` chose it, and the hue/saturation maps also turned blue skies slightly violet.
- "Auto" is better on two of the 25 scenes, both dark and indoors, by 0.5 and 0.2.
- Unedited photos of the 77D and 800D in the style "Neutral" start with this look, also those with only a rating, because `PhotoProfiles::chooseDefault`
  compares the `picture_style` of the file with the one in the photo. All other styles start with "Auto". Edited photos keep their look.

## Work packages A6 and A7

### A6: metadata, colour profile and EXIF

- `model::Metadata` (now in `model/metadata.h`) has `capture_time`, `iso`, `shutter_seconds`, `aperture` and `focal_length`, each optional.
  The time is the clock of the camera, with the UTC offset if the file has one. Values that make no sense count as missing.
- `JpegOptions` has `colours`, the space whose profile goes into the file, and `metadata`. Without them the encoder runs as before.
- The sRGB profile is calculated in `rawio/src/icc_profile.cpp`: ICC version 2, 2512 bytes. LittleCMS sees no difference from its own sRGB.
- EXIF holds camera, lens, time, ISO, shutter, aperture, focal length, image size, orientation 1 and the software name, and never a position
  or a serial number. The caller must turn the image upright first (package B1). Text is cut to 200 characters, and characters outside ASCII become `?`.
- Checked on 33 files: 22 CR2 and DNG of the 77D against `tifffile`, 5 ARW and 6 ORF from raw.pixls.us against the lists of tags published there.
  All values are equal. The lists do not show the UTC offset of three of these files, so there it is not confirmed.

### A7: `analysis`

`analysis::PhotoAnalysis` implements `model::Analysis`. It decodes the raw file and then needs about 0.1 s for 24 megapixels.

- `estimated_neutral` is a camera colour like `PhotoInfo::as_shot_neutral`, so `color::asShotWhiteBalance` turns it into temperature and tint.
  Each possible light gets votes from the blocks that would be grey in it, times how usual that light is. It is empty for photos that are too dark.
- Compared with the white balance stored by the camera, which is not always right, on 400 random photos of the 77D: median 1.1 degrees, 90 % below 3.3.
  One fixed value for all photos gives 2.4 and 6.5. The settings were chosen on one half; the last one was also looked at on the other half.
- Strongly coloured light is corrected only in part: a lamp of 3100 K was read as 3500 K, and photos at dusk come out bluer than from the camera.
- `sharpness` compares changes between neighbours with changes over four cells, without noise, and takes the mean of the best 1 % of all blocks.
  Contrast and exposure cancel out. The 77D gives about 9 to 45.
- Added blur of 1.5 cells (3 pixels) lowers the median of 40 photos from 21 to 10. Noise as at ISO 1600 lowers it to 19 and keeps the order
  (rank correlation 0.93). At ISO 6400 it falls to 14, so noisy photos are rated too low rather than too high.
- The score depends on the subject: grass and cloth score higher than flowers or birds in the sky. It is most useful within one series.
- `tests` use calculated scenes. The numbers above come from tools outside git.

## Work packages A1 and A3

The core can export photos, make previews as JPEGs and list a folder. No client uses this yet. The tests use fakes, except that naming and
replacing files was also tried once with `rawio::JpegFiles` on a real disk. Nothing was tried with the real renderer.

| File | Job |
|---|---|
| `jobs.h` | `Jobs`, reached through `Workspace::jobs()`: long work on several photos, one after the other. Each photo ends with a result or an error. |
| `export.h` | `startExport()`, the first kind of job |
| `export_files.h` | `ExportFiles` chooses the file name, writes, and keeps the list of files Phausis wrote (`exports.json`) |
| `commands.h` | New: `renderPreview()` and `listPhotos()` |
| `EditFiles::listPhotos()` | The raw photos of a folder, and whether each has a saved edit |

New commands. All give their errors like the others, and `longest_side` never enlarges a photo:

| Command | Arguments | Result |
|---|---|---|
| `list_photos` | `folder` | `photos`: `photo` (full path), `has_edit` |
| `render_preview` | `photo`, `longest_side`, optional `region` (`x`, `y`, `width`, `height`) | `image` (bytes), `mime_type`, `width`, `height`, `revision`, `clipped_share`, `histogram` (`red`, `green`, `blue`, 256 numbers each) |
| `export_start` | `photos`, `folder`, optional `longest_side`, `quality` (99), `replace` (false) | the job, as `job_status` |
| `job_status`, `job_cancel` | `job` | `job`, `kind`, `state` (`running`, `finished`, `cancelled`), `finished`, `total`, `photos`: `photo`, `state` (`waiting`, `done`, `failed`, `cancelled`), `file` or `error` |

`get_photo_info` also returns `width` and `height` of the upright image, and `get_history` the `group` and the `action` of each entry.

For clients:

- `Services` has three new fields, `writer`, `exports` and `analysis`. All may be empty. Without the first two, `render_preview` or `export_start`
  answers with `Unsupported`. Nothing uses `analysis` yet.
- All programs must use `defaultExportList()`.
- Arguments have two new types: `Boolean` and `Folder`. As with `Photo`, the client turns a folder into its real path and checks that it is
  allowed.
- `Value` can hold `Bytes`. JSON has no such type, so a client must handle `image` itself.
- `run()` and the functions that change an edit take an `Origin`: who, and optionally the group. A plain `Actor` still works.
- The event `JobChanged` has the number of the job and no photo.

Decided while building, because the architecture leaves it open:

- Jobs run side by side, but each works on one photo at a time. A photo is exported with the edit it had when the export began, and does not hold
  up commands for that photo while it is rendered.
- A cancelled job is over at once, unless a file is being written. Then it is over when that file is done. A picture that is being rendered
  is finished by the renderer and thrown away.
- The 100 last finished jobs are kept.
- A taken name gets a number: `IMG_1 (2).jpg`. With `replace`, the first name is used that is free or belongs to an unchanged file of
  Phausis. Files written by the same job are never replaced, so `IMG_1.CR2` and `IMG_1.DNG` give two files.
- The folder must exist. The list has the last 10,000 files. A file that could not be added to it counts as foreign later.
- `export_start` is marked as destructive, because `replace` cannot be undone.
- `render_preview` keeps its place in the queue of the photo until the JPEG is ready. Its quality is 90.
- Extensions of raw files are listed in `edit_files.cpp`. A format added to `rawio` must be added there too.
- An edit whose photo was renamed counts in `list_photos` only after the photo was loaded.

## Work packages B1 and B2

Photos are upright everywhere: window, command line, `render_preview`, `region`, the white balance picker and exports.

- `model::geometryOf(PhotoInfo, EditState)` is the only place that makes a `color::Geometry`. Points use it through `Document::geometry()`, pictures through
  `prepareRender()`. `imagePixelsToSensor()` is a matrix in pixels, so crop, angle and turns (B5) can be multiplied into it.
- `render::IMAGE_VERSION` (`render/image_version.h`) belongs into the key of stored thumbnails. Raise it with every change of the pictures.

| Fix | Version | Reference images that changed |
|---|---|---|
| Upright | 1 | `tree`, which was a portrait photo already, without its two sensor images. New: `portrait`. |
| 8 bits are rounded, also in the histogram | 2 | All 8-bit images and histograms. Steps of 0 or +1. White is 255 instead of 254. |
| 32-bit float between the stages, also for exports | 3 | All exports, at most 0.0009. |
| Alpha, curve table | 3 | None |
| Temperature table, 0.24792 at 3077 K | 4 | `high_iso`, at most 0.0005. One neutral colour read as 3125 K is now 3147 K. |

## Work packages B3 and B4

| Fix | Version | Reference images that changed |
|---|---|---|
| Clipping to camera white | 5 | 96 images of the six photos with values above white: `white_sky`, `portrait`, and small areas of `blue_sky`, `high_iso`, `red_rose` and `tree`. |
| Pixel centres | 6 | All 144 previews and the synthetic smaller image. They were shifted by about 0.4 output pixels at 900 pixels width. |
| Area filter | 7 | The same 145 images. |

Exports in full size changed only by the clipping. `reference_vulkan/` has 199 images (4.3 GB) and is the set after these fixes.

Clipping:

- White balance is part of the matrix `camera_to_pro_photo`. The colour it turns into white is `UserCameraProfile::camera_white`, whose largest
  channel is 1. `RenderSetup::camera_white` passes it on, and each channel is clipped to it, as in the DNG SDK. Exposure comes later and does not matter.
- Checked on saturated areas of two photos, both profiles, as shot and eight extreme white balances, at 0, -3 and +4 EV: always neutral.

Smaller images:

- `output_to_sensor` maps positions in pixels, with the centre of a pixel at 0.5. The kernel adds this half to the output pixel.
- `readPhoto()` in `hsv_map_correct.cl` averages the photo pixels under an output pixel, weighted by the covered share. The area comes from the matrix,
  so it can be mirrored or turned by any angle. From 100 % on it interpolates as before.
- For images at least 3 times smaller than the photo, `RenderSetup::halvings` chooses a half, quarter and so on of the photo. The kernel then reads 1.5 to 3
  pixels in each direction. Starting at 1 would be cheaper, but details would be sharper in some places than in others.
- The halves are made when first needed and kept with the photo. They need up to a third more graphics memory: 61 MB for 24 megapixels,
  15 MB less when only the first is needed. The memory limit always counts all of them.
- Pixels are clipped before the average, otherwise edges of blown-out areas become pink. Therefore the halves are made again when the white balance or profile
  changes. Two requests in turns with different white balances for one photo make them again each time.
- With copy to memory on the GTX 1080, before and after: 3.3 and 2.9 ms for a 1500 px preview after an exposure change, 4.6 and 5.0 ms after a temperature
  change; 17 and 18 ms at 3840 px, 18 and 19 ms after a temperature change.

## Work package B5 without the window

Crop, straightening and turns. The rules are in the architecture under "Crop, angle and turn". No kernel changed, and `IMAGE_VERSION` is still 7, because
photos without these settings look the same.

| Setting | Values | In the saved file |
|---|---|---|
| `crop` | `x`, `y`, `width`, `height` in shares of the active area. The sides are 0.01 to 1 and the centre is on the photo | `{"x":0.1,"y":0.0,"width":0.5,"height":0.5}` |
| `angle` | -45 to 45, two decimals on a slider | `1.5` |
| `turn` | The names `0`, `90`, `180`, `270` | `"90"` |

- `frameOf()` in `color/src/geometry.cpp` calculates the centre, the directions and the size of the image in pixels. Everything in `Geometry` comes from it.
- The size is rounded down to whole pixels. Without an angle the crop also starts at a whole pixel, so that an export in full size is not interpolated.
  With an angle an export interpolates between four pixels, which is slightly soft.
- `RenderSetup::halvings` comes from the finished matrix, so a small crop reads the photo in a finer size than the whole photo does.
- `set_crop` takes a part of the image a preview showed, with its revision, and stores it through `Geometry::cropTo()`. It can only make the image
  smaller. To make it larger, reset `crop`. Its check of the revision needs one running process, as for the white balance point, so on the command line
  only `set_params --crop` is useful. That one uses the sensor's positions, also for portrait photos.
- A crop copied to a photo with the other orientation covers the same part of the sensor.
- A revision from before a change of the geometry stays invalid, also when undo brings the same geometry back.
- Settings can have a `description` in the parameter list. `list_params` and the arguments of commands show it.
- `auto_white_balance` still looks at the whole photo.
- Thumbnails of edited photos are rendered once more, because the new settings are part of their key.

The crop tool of the window is described in work packages C5a and C5b.

## Work packages A2, A4 and A5

The window, the command line and the MCP server now start the core in one place. The last two offer every command of the command list and name
none of them again.

| Folder | Job |
|---|---|
| `clients/common` | `Program` builds the services and the workspace. `DataLock`, the settings file, the check of paths, `Value` to JSON and back |
| `clients/cli` | `phausis-cli`. `call.h` turns words into arguments, `help.h` writes the help, both from the command list |
| `clients/mcp` | The library `mcp` with the protocol, without streams and threads, and the program `phausis-mcp` around it |

All programs keep their files in `%LOCALAPPDATA%\Phausis`: `settings.json`, `phausis.lock`, `exports.json`, the folder `edits` and the
kernels. For a trial, start them with another `LOCALAPPDATA`. Then the owner's files are not touched.

### Command line

```
phausis-cli --help
phausis-cli set_params IMG_1.CR2 --exposure 0.5 --white_balance_mode as_shot
phausis-cli render_preview IMG_1.CR2 1200 --output preview.jpg
phausis-cli export_start IMG_1.CR2 IMG_2.CR2 --folder out --longest_side 2000
phausis-cli get_edit IMG_1.CR2 --json
```

- Values without an option fill the required arguments in their order; a list takes all that are left. `-` and `_` in names are the same.
- `export_start` replaces the old `PHOTO OUTPUT.jpg --set ...`. It exports the saved edit. Rendering with other settings without
  saving them does not exist any more, and `--profiles` neither.
- Exit codes: 0 done, 1 failed (also when one photo of a job failed), 2 wrong use, 3 Phausis runs in another process. The result goes to
  the standard output, everything else to the error output.
- Jobs live inside one process, so `export_start` waits for the end, and `job_status` and `job_cancel` never find a job here.

### MCP server

First the user allows a folder. This works also while the server runs:

```
phausis-cli mcp_allow "D:\Photos\2026"
phausis-cli mcp_folders
phausis-cli mcp_remove "D:\Photos\2026"
```

Then the AI program gets the server in its configuration. For most clients this is a JSON file like this one:

```json
{
  "mcpServers": {
    "phausis": { "command": "D:\\Projects\\PixelLight\\build\\clang-cl\\clients\\mcp\\Release\\phausis-mcp.exe" }
  }
}
```

The client starts the server, which needs no arguments. The folder `profiles` must be next to it, which the build does. It speaks version
2026-07-28 without a handshake, and 2025-11-25 and 2025-06-18 after `initialize`.

- The tools are the commands of the core with the same names. The commands for the allowed folders are only in the command line.
- The limits of settings are in the description of an argument and not in its schema. After the white balance picker a value can be outside,
  and a client that checks the schema could not send it back.
- `render_preview` returns the picture, all numbers as structured content, and the same as text without the histogram.
- Errors of a tool are JSON with `code` and `message`. An error about a path also lists the allowed folders. It does not tell whether a file
  outside exists. Problems with saving are added to the next answer as `problems`.
- Every photo and folder is turned into its real path before the check, so links, "..", short names and upper case lead to one name.
  Paths on another computer are refused without looking, unless an allowed folder is on it, because looking alone sends the user's name there.
- Limits: 1 MB for a message, 64 calls at the same time, 8 MB for a picture.
- A cancelled call gets no answer. A change that was already waiting is still made; an export it started is cancelled.
- When the input closes, the server finishes the file it is writing, cancels the rest, saves and ends.

### One owner

`DataLock` locks a file, so it also ends after a crash. The window holds it while it is open, the command line during a command. The MCP server
takes it with the first call and gives it back after two minutes without a call or a running job, because AI programs can keep their servers
running all day, and the window could never be opened. Photos and graphics memory are released with it, and job numbers start again. Without the
lock the window shows a message, the command line ends with code 3, and the MCP server answers with an error and tries again at the next call.

Tried with real photos and the real renderer (OpenCL, GTX 1080): listing, settings, white balance from a point, preview, undo, redo, export,
the lock in both directions with the real window, the release after two minutes, and closing the input during an export.

Tried again with Vulkan through MCP: listing, settings, `auto_white_balance`, previews, undo, and a photo outside the allowed folders.

Not tested: a real AI program as client, Ctrl+C during an export, a full disk, allowed folders on another computer, Linux and macOS.

## The catalogue: design

Decided before building C7. The choice was between one more table in `thumbnails.db`, a search only in memory, and a file of its own.

- A file of its own, `catalogue.db`, beside `thumbnails.db` in the cache folder. Thumbnails are thrown away by age, and their file is replaced
  when the pictures change; neither must cost the sharpness scores, which take minutes to calculate. It can be deleted at any time.
- The files are the truth. Each time a folder is listed, for the window or for a command, the list is written over what the catalogue had
  for this folder, in one transaction and only when something differs. So there is no second scan and no watcher only for the catalogue.
- Three tables. `folders`. `photos`: name in a folder, rating, flag, edited. `contents`: what is read from the raw file and the sharpness, by
  name, size and time of the file. A photo that another program moves to another folder finds its content again. Size and time alone are not
  enough, because some cameras write files of equal size several times a second.
- Phausis tells the catalogue about its own renames, moves and saved edits, on the worker that has done them.
- Headers of raw files are read by the thumbnail threads with low priority, after all thumbnails that are wanted. A photo is read once.
- "Everything known" are the folders that were opened once. The whole disk is never searched. Photos on a drive that is not connected stay in
  the catalogue but are not shown.
- The window filters and sorts in memory, over the photos it has listed. SQLite is only read on other threads. 14,300 photos are a few MB.
- One filter in `core` (`photo_filter.h`) serves the window, the command line and MCP. For `find_photos` through MCP the allowed folders
  are filled in where the paths are checked, so the command itself cannot forget them.
- Sharpness scores are calculated only when somebody sorts by them. A photo without a score is always at the end.

## Work package C1: the gallery

| Part | Place | Content |
|---|---|---|
| `catalog` | `submodules/catalog` | `PhotoCache`: thumbnails in `%LOCALAPPDATA%\Phausis\thumbnails.db`, at most 512 MB, the least recently used go first. Without a usable file it does nothing |
| `Gallery` | `src/logic` | Photos of the folder, order, search, selection. A photo has an index that stays until another folder is opened |
| `ThumbnailLoader` | `src/logic` | Own threads with low priority: cache, else stored preview or renderer. Each new list of wanted photos replaces the waiting one |
| `Grid`, `photo_order` | `src/logic` | Which cells are visible and in which order they load; sorting. No window |
| `GalleryView` | `src/app` | Cells for the visible rows and one around them, thumbnails for 8 rows ahead and 3 behind |
| `ThumbnailAtlas` | `src/gpu` | Pages of 36 thumbnails with a half-size level. At most 16 are uploaded for each frame |

Rules:

- `render::IMAGE_VERSION` is part of the key of rendered thumbnails.
- Thumbnails never use the window images. The picture in the editor keeps one of the three while the gallery is visible.
- Photos in subfolders are shown only when the switch in the folder panel or "Show all photos inside" is on, see G1 below. A photo opened by itself lists only its own folder.
- The capture time of a photo is read once and kept in the catalogue. Until all are known, the order uses the time of the file, then it changes once.
- The editor appears when the photo is loaded. If it cannot be read, the gallery stays and shows a notice.

Scrolling through 560 photos at the greatest speed, 1600 x 900, 28 visible cells: a frame every 16.7 ms, none longer than 17.4 ms. With a
filled cache no visible cell was empty. The first time, with an empty cache, 41 % were: the whole folder passes in about a second, faster than its
previews can be read. Idle for 10 s: no frame.

Missing: accents written as separate characters (file names from macOS) are not found by the search.

## Work package G1: folders without reading everything

| Part | Place | Content |
|---|---|---|
| `GridSections` | `src/logic` | Several `Grid`s one below the other that scroll and take the keys as one. The first holds the tiles, the second the photos |
| `FolderTile`, `Gallery::tiles()` | `src/logic` | The subfolders of the shown folder. They are never part of `photos()` or the selection |
| `placesToRead()`, `withoutTidied()` | `logic/photo_listing.h` | From which folders a list takes changes; which folder for JPEGs gets no tile |
| `FileSystem::subfolders()` | `core/file_system.h` | Names of folders, and whether they are hidden or links |
| `PhotoCatalogue::findNewest()` | `core/photo_catalogue.h` | The pictures of a tile |

Rules:

- The setting is `include_subfolders`, off by default. The old key `with_subfolders` is removed from `settings.json` with the next save.
- Two switches: the one in the folder panel is the setting and does not act on the root of a drive or shared folder (`isDrive()`). "Show all photos inside"
  holds for one folder (`Gallery::isOnlyHere()`) and works everywhere. `Explorer::includesSubfolders()` is the only place that decides.
- While a tile has the cursor there is no current photo, so no action for photos has one.
- Pictures of tiles have numbers below zero in `Gallery::want()`: -1 is the first. They come only from the cache of thumbnails (`ThumbnailJob::only_cached`) and
  show the photo without its edits. A folder that was never opened keeps the plain icon.
- Hidden folders are left out when subfolders are read, but not when the user opens one. The catalogue keeps what it knows about them: they are added
  to the list for `keepFolders()`.
- A stop ends the list at once, and results that come later are dropped. At most the folder that is being read is read to its end. Until the folder is read again,
  changes are only taken from folders in `readFolders()`, and "Tidy camera JPEGs" is off. That command gets exactly those folders.
- `system::contentOf()` looks at 1,000 entries at most and then says that there are folders. One entry takes 4 to 7 µs, so this is about one seek of a hard disk.
  Of 57,247 folders on a real drive, 16 got an arrow in the tree that leads nowhere, and it goes away when it is clicked.
- Learning a look has its own switch for subfolders, on by default. It leaves out hidden folders and links.
- `dev/tile_checks.cpp` is part of `--check-gallery`. `--measure-folder <folder>` only reads: it opens a folder, reads everything inside three times
  and stops after 0.3, 1 and 5 s.

Measured on a drive with about 57,000 folders, already in the memory of the system: the tiles of its root after 33 ms, with one folder read. A stop took 11 to 29 ms,
and no photo came after it. When the thumbnails of the found photos were in the cache, the program made no call of the disk from 0.5 to 2.5 s after the stop.

## Work package C8: the folder panel

| Part | Place | Content |
|---|---|---|
| `FolderTree` | `src/logic` | The rows: favourites, the last five folders, the tree. Keyboard, and the way to the shown folder. It reads nothing itself |
| `photo_listing.h` | `src/logic` | Reads the photos of a folder, decides what to read again after a change, compares the old with the new list |
| `DriveThreads` | `src/logic` | One thread for each drive. Nobody waits for it, also not at the end, so a drive that does not answer blocks only itself |
| `FolderWatcher`, `folders.h` | `src/system` | Drives, names of folders, changes on the disk |
| `FolderView`, `Explorer` | `src/app` | The elements; everything together with the settings |

Rules:

- `Gallery::photos()` also holds photos that are gone from the disk (`is_gone`), because an index keeps its meaning. Use `shown()` and `count()`.
- After a change only the folders with changed photos are read again. Names that are no photos do not count, so the small JSON files cause nothing.
  A photo that is gone and a new one with the same size and time are the same photo: index, selection and thumbnail stay.
- Changes are told when it is quiet for 0.4 s, or after 2 s.
- A new or changed file that cannot be read is tried again after 1, 2, 4 and 8 s, and with every later change of its folder. Until then its cell is
  empty and does not say "Cannot be read".
- The tree has one watch for each drive that is open in it, on the root and only for folders. A watch on each open folder would stop other programs from
  renaming the folders around it. The shown folder has such a watch, so **the folders around it cannot be renamed while it is shown**; the
  folder itself can.
- A watch lets go of its drive when Windows asks for that ("safely remove").
- Drives that come or go are noticed when the window gets the keyboard. Empty card readers are not shown.
- `common::changeSettings()` is the only way to write `settings.json`: read, change, write under a short lock (`settings.lock`). The window writes one
  second after the last change and changes only the part `gallery`.
- Ctrl+B shows and hides the panel, Tab or a click gives it the keyboard, Escape gives it back to the grid.
- The checks and screenshots use their own settings file; `--settings <file>` names another one.

Not tested: safe removal of a real USB drive, card readers, a mapped network drive, a real memory card copy. An address that does not
answer was tried as last folder and favourite: the window worked and closed at once. Linux has one watch
for each folder, so there the panel watches only its open folders.

## Work packages C6 and C7 without the window

| File | Job |
|---|---|
| `photo_changes.h` | `startChange()` runs any single-photo function of `commands.h` on many photos. `startCopy()`, `startMarking()`, `startUndo()` and `startRedo()` |
| `gallery_history.h` | `GalleryHistory` knows which photos each group has changed, and for ratings the values before and after |
| `mark.h` | `Mark`: rating and flag. It belongs to `Document`, but not to `EditState` or `History`. |
| `jobs.h` | A job can work on several photos at once and has a group |

| Command | Arguments |
|---|---|
| `copy_settings_many` | `from`, `photos`, `settings` |
| `set_params_many` | `photos`, `params`. A profile is one of the params, so there is no `set_profile_many`. |
| `reset_params_many` | `photos`, `params` (names) |
| `auto_white_balance_many` | `photos` |
| `rate_photos` | `photos`, `rating` (0 to 5), `flag` (`none`, `picked`, `rejected`); at least one of the two |
| `undo_group`, `redo_group` | `group`, from the job |

All return the job, as `export_start` does. A job now has a `group`. Its photos have `changed` and `skipped` (settings that could not be copied), and
after `undo_group` or `redo_group` the state `done` or `skipped`. `list_photos` and `get_photo_info` also return `rating` and `flag`.

- 16 photos are in flight. A cancel lets these finish, so a photo is `cancelled` only when nothing was changed on it.
- Settings to copy are taken before the job starts. When the source cannot be read, there is no job but an error.
- `undo_group` is refused while a job of the same group still runs. It covers only photos the job has really changed.
- Group numbers are random 64-bit numbers and were in the saved history already. Only groups in `GalleryHistory` can be undone, so one from an
  earlier run is `not_found`. The last 100 are kept. The MCP server keeps them when it gives the lock back after two minutes. The command
  line ends after each command, so there `undo_group` never finds anything.
- Undo of a rating uses the same command. It is skipped when the rating or the flag of the photo was changed since then.
- A rating is saved like an edit, but sends `MarkChanged` instead of `EditChanged` and keeps the revision. It does not freeze the default profile.
- When another program changed the file: a rating that was changed here and is not saved yet wins, otherwise the one from the disk.
- `list_photos` now reads the small file of every photo that has one, because only its content tells an edit from a rating. No raw file is read,
  so there is no option to turn it off. Loaded photos are described from memory, also before they are saved.
- Removing the rating of an unedited photo leaves its small file. Who gave a rating is not recorded.

Tried through MCP with 14 to 28 copies of real photos, a DNG file and a damaged one: all commands above, a cancel, undo with a later edit, undo after the
lock was given back, a rating of an unedited photo and a restart.

Not tested: thousands of photos, and a list of 5,000 small files on a slow disk.

## Work packages C2 to C4: histogram, curve and white balance

| Part | Place | Content |
|---|---|---|
| `HistogramShape`, `HistogramElement` | `src/logic`, `src/app` | From `RenderStatistics` of the whole photo or of its visible part, see "Whole photo" below |
| Clipped areas (J) | `marked_texture.frag` | Marked while the window draws the picture: blue where a channel is 0, red where one is 255. No rendering |
| `CurveTool`, `curve_points` | `src/logic` | Gestures and selection. The values go through an edit session, and the line comes from `color/curve.h` |
| `ToneSource`, `curve_tones` | `src/app`, `src/logic` | Histogram behind the curve: a picture of about 300 px without the curve, only when the curve is visible and something else has changed |
| `CurveBackground` | `CurveTool::background()` | Before, before + after, off. Not part of the edit. The window remembers it (`EditorSettings`) |
| Picker (W), `Editor::autoWhiteBalance` | `Application`, `Editor` | The picker stays active until Escape, W or another photo. A drag of more than 4 dp moves the photo |

The curve is applied to the finished display values of every photo (see B6), so the histogram behind it shows what goes into it, apart from the
small size and 8 bits.

Whole photo (package C19):

- `PhotoCounts` (`logic/photo_counts.h`) keeps the counts of the whole photo and of the visible part and knows which look of the photo was counted. The
  switch is the action `count_visible`; the settings remember it as `editor.histogram_area`. The histogram behind the curve follows it.
- A fitted photo is counted from the picture on the screen. While zoomed in, `WholePicture` (`app/whole_picture.h`) asks for a small picture, only when this
  look was not counted yet: after an edit, or when the photo was never fitted. It has the priority of a thumbnail, so the picture on the screen is always first.
- Its longest side is 1200 pixels, about that of the fitted photo in a window of 1600 x 900. While a slider moves it is 600.
- In the crop tool the photo outside the frame counts too, as before.
- A request `for_window` has statistics now, whatever its priority is.

Clipped share on the GTX 1080 by the longest side of the picture, and the time with counting:

| Photo | All pixels | 1200 | 600 | 300 |
|---|---|---|---|---|
| Sky, +1 EV, white | 64.16 % | 62.83 % | 62.29 % | 61.40 % |
| Small light sources, white | 0.066 % | 0.066 % | 0.066 % | 0.060 % |
| Single bright pixels, +1 EV, white | 0.037 % | 0.003 % | 0 | 0 |
| Noise in the shadows, black | 2.70 % | 0.13 % | 0.02 % | 0 |
| Time | 50 to 88 ms | 2.3 to 3.9 ms | 0.7 to 1.1 ms | 0.4 to 0.6 ms |

Clipped areas are not lost, single pixels are, in the fitted picture as well. The visible part at 100 % counts every pixel. While dragging a slider at 100 %
the counting adds up to 0.3 ms to the exposure and about 2 ms to the shadows (median 6.5 and 7.8 ms from the input to the frame).

Overview map (package C20):

- `OverviewMap` (`logic/overview_map.h`) is a `PhotoTool`: where the map and its frame are, and what the pointer does in it. `MapView` (`app/map_view.h`) draws
  it. The button in the zoom bar and M are the action `toggle_map`; the settings remember it as `editor.map_shown`.
- The same small picture lies behind the photo (`#behind`, `PictureFlow::outlineBehind()`), so a strip that a late picture does not cover while the view moves shows
  the photo and not the background. It is therefore rendered without the map too. The frame of the canvas clips always, because a late picture is larger than its area while
  zooming in, and the margin changed its width with each frame.
- It shows the small picture of `WholePicture` as the third side of `PictureDisplay`, without a copy through main memory. A small picture is also
  rendered once at the first zoom after edits in the fitted view. A JPEG has no small picture; the map draws its texture again.
- `PhotoElement::average()` draws the picture several times with small offsets, because one point for each pixel flickers when 1200 pixels become 200.
- It costs a slider nothing more while the histogram shows the whole photo. With the visible part it adds up to 0.8 ms to the exposure and about 2 ms to the shadows.
- Escape ends a drag in the map but does not move the view back. The clipping marks (J) are visible in the map too.

Known limits:

- The share of clipped shadows is that of the worst channel, while the marks show pixels with any black channel.

Help in the window:

- Explanation: `<button class="help-button" topic="x" data-event-click="toggle_help">?</button>` beside a title, and `<div data-if="help == 'x'">` with
  the text in `#help` in `main.rml`. No C++ is needed.
- Label of a control: a child `<div class="tip">Whole sentence</div>`. `LabelTimer` wakes the main loop once, after 0.6 s. Sentences with names in them
  are made in `messages.cpp`.
- Popups are children of the body, because a fixed position counts from the nearest positioned parent.

For C6 and C7: the panel shows one photo. Histogram, curve and picker need a rule for a selection of many.

## Work packages C5a and C5b: panel, tools and crop

### Sections

- `SECTIONS` in `controls.cpp` is the list of sections in their order, with ids that never change. A setting that is in no section goes to "More",
  which is hidden when empty. Crop, angle and turn belong to the crop tool and are left out.
- `editor.folded` in the settings file holds the ids of the folded sections. Ids this version does not know are kept but do nothing.
  Without this list the curve and the lens are folded.
- `editor.section_order` holds the ids in the order of the user, empty for the standard one. `section_order.cpp` ignores unknown ids and puts a missing
  section behind the one before it in the standard order. The first and the last section never move. The order is only about the window; the dialogs for
  pasting and for presets use the standard one (`settingsInOrder()`).
- `<curve id="curve">` exists once, because C++ looks for it when the document is loaded. So `main.rml` has a loop for the sections above the curve and one
  for those below it. Both show the template in `section.rml`. RmlUi loads and keeps this file itself, so its texts are written `{{'key' | text}}`
  instead of `[[key]]`.
- `ToneSource` renders only while `isCurveVisible()` is true, so a folded curve costs nothing.

### Tools

`Tool` (none, picker, crop, spots, gradients) lives in `Application`, because a change of the language loads the document again. `Application::setTool` is the only
way to change it: it ends the tool before, closes the help and the label, and leaves a text field.

### Crop tool

| Part | Place | Content |
|---|---|---|
| `CropTool` | `src/logic` | Ratios, turns, reset, dragging, and the steps for Ctrl+Z inside the tool |
| `crop_frame` | `src/logic` | Moves and resizes the frame inside the turned photo |
| `picture_place` | `src/logic` | Where a picture belongs on the canvas, from the `Geometry` it was made with |
| `CropElement` | `src/app` | Dark outside, handles, grid |

- The renderer makes the whole photo once, with the turn but without crop and angle. The frame is upright and the window turns the finished picture
  below it. Neither dragging the frame nor moving the angle renders again. A turned picture is a little softer than the final one.
- Every picture is placed by its own geometry. A picture that is older than the crop therefore lies in the right place until the new one is there.
- `Editor::beginTool` opens one edit session for several settings. Only the settings that were changed are in it, so a change from outside survives.
  `Editor::load` and closing commit it. A change by a slider is still cancelled there.
- Everything that leaves the tool commits, except Escape and Cancel. Escape during a drag only ends the drag.
- The ratio is not saved, and starts as "Free". Trying several ratios starts from the last free frame each time, so the frame does not shrink.
- "Reset" in the tool also takes back the angle and the turn. All changes of the tool are one step "Crop" in the history.
- The histogram shows the whole photo while the tool is open. Zooming is off.
- R and Shift+R turn the photo with and without the tool. Ctrl+[ was not possible: on a Hungarian keyboard it needs AltGr.
- The white balance picker refuses a click while the picture on the screen has another geometry than the document.
- A crop fits only its own photo, so copying settings to other photos (C6) must not include crop, angle and turn unless the user chooses them.

## Work package C9: languages

The texts are in `clients/desktop/ui/texts/<code>.json`, one flat file per language. The class `Texts` reads all files of the folder. English is
the source, and a text that is missing in another language is shown in English.

To add a text:

1. Add the key to `en.json` and `hu.json`. Texts with a count need `key.one` and `key.other` in English; Hungarian needs only `key.other`.
2. In `main.rml` write `[[key]]`, also inside attributes. It is replaced by the escaped text before the document is loaded.
3. In C++ use `texts("key", {{"name", value}})` with `{name}` in the text, or `texts.counted("key", count)`. Always translate whole
   sentences. A notice is a `Message`, a function that makes the sentence when it is shown, so it follows a change of the language.
4. File names and other foreign texts need `| rml` in a data binding, or `EncodeRml` before `SetText`.

`desktop_tests` fails when a key is missing, unused, unknown, or has other placeholders than in English.

To add a language: copy `en.json` to `<code>.json`, and translate it, including `language.name` and the `format.` and `month.` entries. The
language is then in the menu. A language with more plural forms than one and other also needs a rule in `Texts::counted`.

- Settings use `setting.<name>`, choices `choice.<setting>.<name>`, errors `error.<code>`, history steps `action.<name>`.
- A change of the language loads the document again and gives it the open photo, the view, the selection and the scroll positions of the
  gallery and the folders (`Application::changeLanguage`). The scroll position of the editor panel is not restored, because the button is only in the gallery.
- The choice is `language` in the settings file; empty means the language of the system.
- Names are sorted by the rules of the system's region, not of the chosen language, so the order does not change with the language.
- `phausis_dev.exe` runs in English; `--language hu` runs it in Hungarian. The language checks are part of `--check-gallery`.

## Work package B6: the user's curve on top of the standard curve

| Photo | Order |
|---|---|
| Without a look | Standard curve on linear ProPhoto, matrix to sRGB, clipping, sRGB gamma, **user's curve** |
| With a look | Matrix to sRGB, clipping, curve and saturation of the look, **user's curve** |

- Before, the points of the user replaced the standard curve without a look, so they worked on linear light.
- The two curves cannot share one table: the matrix between them mixes the channels, so a common table is right only for grey. The new kernel
  `tone_mapping_user_curve_kernel_sRGB` does the same as `tone_mapping_kernel_sRGB` and then reads the user's table.
- The table has 1025 values over the display values, so dark tones get as many entries as with a look. In the reference photos the result is at most
  0.000004 of full scale away from the exact spline of the unedited picture (one 16-bit step is 0.000015).
- Without a look, a table within 0.000001 of a straight line is left out, so such a picture is bit-identical to one without a curve.
  With a look the table is always read, as before, so those pictures did not change.
- Of the 199 images in `reference_vulkan/` only the 9 `preview_builtin_curve` changed and were made again. The other 190 are bit-identical.
- `IMAGE_VERSION` is 8. Saved edits keep their points, but look different without a look.
- A helper function in a kernel that gets a buffer needs `__attribute__((always_inline))`. Otherwise clspv can make a real call out of it, which needs
  a Vulkan feature we do not ask for.
- `phausis_dev --screenshots` needs a folder with at least two photos, otherwise it crashes at the button for the next photo.

## Work package A8: moving, renaming and recycling files

| File | Job |
|---|---|
| `file_changes.h` | `renamePhoto()`, `startMoving()`, `startRecycling()`, `listPairedJpegs()`, `startMovingJpegs()`. `PhotoMover` in the source file works on the worker |
| `drive_copy.h` | `DriveCopy`: the copies of one photo on another drive, from the temporary name to deleting the originals |
| `Workspace::submitMove()` | The turn in the queue: no open session, everything saved, then the work, then the end of the old photo |
| `EditFiles::planMove()`, `copyForMove()`, `removeCopy()`, `removeOriginals()`, `filesOf()` | The edit, also the one in the application data folder |
| `jpeg_pairs.h` | Which JPEG surely belongs to a raw file, and the reason when it is doubtful |
| `file_names.h` | Which new names are allowed |
| `recycle_bin_windows.cpp`, `recycle_bin_linux.cpp` | The recycle bin. Other systems answer `Unsupported` |
| `rawio/src/exif_reader.cpp` | Camera, capture time and program from the EXIF of a JPEG file |

| Command | Arguments |
|---|---|
| `move_photos` | `photos`, `folder` |
| `rename_photo` | `photo`, `name` without extension. The answer has the `group` for `undo_group` |
| `recycle_photos` | `photos`; on the command line also `--yes` |
| `list_paired_jpegs` | `folder`, `subfolders` |
| `move_paired_jpegs` | `jpegs`, `subfolder` (`JPEG` without it) |

A moved photo has the state `done`, `incomplete` or `copied` (another drive, the originals could not be deleted and are in `left`), its new path in `file`, the files that went with it in `others`, and in `left` those that stayed,
each with a reason and `failed` when it should have gone.

Order of a move on the same drive, and what a crash leaves:

| Step | After a crash |
|---|---|
| Check the folder, the drive and all new names | Nothing changed |
| Copy the edit | Everything in the old place, and a copy of the edit (or a `.tmp` file) in the new one. Moving again is refused until it is removed |
| Move the photo | The photo has its edit. The old edit is still there too |
| Remove the old edit | The photo has moved completely, the JPEG and `.xmp` files are still in the old place |
| Move the JPEG, then the `.xmp` files | Each is in the old or in the new place |

Order of a move to another drive. A failure other than a crash takes back what was made before, so the new place is as it was:

| Step | After a crash |
|---|---|
| Check the folder, all new names and the free space, first for all photos of the job | Nothing changed |
| Copy the photo, JPEG and `.xmp` files as `NAME.MARK.phausis-copying`, flush, read back without the cache and compare. Editing goes on | The originals, and temporary files in the new place |
| Take the turn in the queue: save, look for changed or new files, copy the edit in the same way | The same |
| Give the names: edit, `.xmp`, JPEG, the photo last | The originals. In the new place some files, but the photo only when everything is there |
| Open all originals, compare size, time and identity with those at the copy, and look for the copies | Both places complete |
| Delete the originals: the photo first, then edit, `.xmp`, JPEG | The new place complete. In the old place at most files without their photo |

- The photo goes first, so that the old place never shows a photo without its edit. When it cannot be deleted, nothing is deleted.
- Write-protected originals and those another program has open stay. It waits up to 2 seconds for the other program, for example a virus scanner.
- Moving again after a crash removes old temporary files of the same names, but only when their content is the start of the file that was just
  copied. Others are reported in `left`. If a crash came between the names, moving again is refused until the named files are removed.
- MCP moves to another drive too, because a verified copy remains. Photos and folder must be in allowed folders.
- Windows attributes and alternate streams are not copied, only content and times.
- An edit in the application data folder goes along only when the size and hash in it (or in its name) fit the photo. Otherwise it stays and
  is reported.

The recycle bin takes the photo first, then the edit, the JPEG and the `.xmp` files.

- Microsoft documents no flag that guarantees recycling. `FOFX_RECYCLEONDELETE` asks for it, `PreDeleteItem` without
  `TSF_DELETE_RECYCLE_IF_POSSIBLE` announces a deletion, and `PostDeleteItem` names the file in the bin. Nothing is said about a full bin.
- So a file gets a second name first (a hard link, `*.phausis-recycling`). It is removed only when the same file is found in the bin. Otherwise the
  file gets its place back. A crash in between leaves the second name.
- Refused before: drives that are not fixed, network folders, drives without hard links (exFAT), a bin that is turned off or has not enough room (Windows
  would drop older files from it), paths of 260 characters and more.
- On Linux it is the trash of the freedesktop.org specification, from which the file managers restore: `~/.local/share/Trash`, or
  `.Trash/USER` or `.Trash-USER` at the top of another drive. The file is only renamed, never copied or deleted, so no second name is needed. Its
  `.trashinfo` is written first and reserves the name. A crash in between leaves that one small file.
- `Renderer::forget()` is new: the renderer keeps pictures by path, so after a rename it would show and export the old photo under a name that is used again.
- A move does not load the photo (`Command::m_needs_document`), so damaged photos and edits that cannot be read go along unchanged. A command that
  comes while it runs loads the photo only when the move has failed.
- Only `.xmp` files go with a photo. Others such as `IMG_1.CR2.pp3` are reported in `left`.
- A name that differs only in upper and lower case counts as taken.
- A saved edit without its photo still attaches to another photo that gets the same name, because `EditFiles::load()` does not compare the content.
- The mark for our own exports is the EXIF tag `Software` with "Phausis". Exports have it since A6.

Tried on the owner's photos, only reading: of 2,734 JPEGs with the name of a raw file beside them 2,535 are sure (15.7 GB) and 199 doubtful. All 199 were
not written at the same time. 6 of them were saved by Digital Photo Professional with the EXIF of the camera; the others have the right EXIF and got their
file times when they were copied. Listing them takes 30 seconds.

Not tested: a network drive, a removable drive, FAT and exFAT, a drive that is pulled out or gets full while copying, a full bin, Linux.

## Work package C11: files and folders in the window

| File | Job |
|---|---|
| `core/folder_changes.h` | `listFolders()`, `createFolder()`, `deleteEmptyFolder()`, also as the commands `list_folders`, `create_folder` and `delete_empty_folder` |
| `app/dialogs.h`, `ui/dialogs.rml` | One dialog or one context menu. For the next dialog, describe it with a `DialogContent` and call `Dialogs::show()` |
| `app/file_tasks.h` | What the user does with files: question, start, progress, result. All functions take a list of photos |
| `logic/file_messages.h` | The sentences about results and errors |
| `system/file_browser.h`, `app/folder_dialog.h` | Explorer and the folder dialog of the system. No check calls them |
| `dev/file_checks.cpp` | The simulated checks, part of `--check-gallery` |

- Dialogs are a second document in the same context, shown as modal, so RmlUi keeps the keyboard and the pointer inside. Data models cannot be nested,
  and the body of `main.rml` has one already.
- The function that describes a dialog is called before each frame. An answer from a worker compares `Dialogs::number()`, because the user may have
  closed the dialog or opened another one meanwhile.
- In RmlUi, attributes such as `data-class-x="item.x"` on the element with `data-for` report "out of bounds" when the list gets shorter. Put them on
  an element inside. The list of crop ratios still has this, but it never gets shorter.
- `Gallery` and `Editor` follow `PhotoMoved` and `PhotoRemoved` at once. The watcher reports the same later and finds nothing new. A list that was
  being read at that moment is read again.
- While the edit of a moved photo is read again, `Workspace::find()` gives nothing. The window keeps the old frame for at most 500 ms.
- A photo that is moved out of the gallery stays open, and the right arrow key opens the one that took its place.
- Collapsing leaves the way to the shown folder open. Renaming folders is not offered, because the edits in the application data folder use the path.
- The mark RAW+JPG and the number of JPEGs come from names only, see "JPEGs without a raw file".
- After tidying, the JPEG in the subfolder "JPEG" still goes with its photo. Other names of the subfolder, possible with `move_paired_jpegs`, are not known.
- A move to another drive always shows the dialog with the progress, also for one photo, with a hint that the originals are deleted.
- Cancelling the search for JPEGs only ignores its result.
- Dragging a photo onto a folder is left out: there is no undo for a move.

## Work package C12: renaming several photos

| File | Job |
|---|---|
| `core/photo_names.h` | `readNameFacts()` reads times and the names in the folders, `planNames()` makes all new names without touching a file |
| `core/src/renaming.cpp` | The job: the order of the photos, circles, undo and redo |
| `app/rename_dialog.h` | The dialog with the preview |
| `app/change_steps.h` | The one order of undo in the gallery, for settings and names |

- The commands are `preview_rename_photos` and `rename_photos`. A photo without a needed time or number is a problem in the preview and keeps its name.
- A taken name gets " (2)", as exported files do. "_2" would be taken for the number of the camera at the next renaming. The number is the last group
  of digits, without such an ending. Names are compared without their extension and without case, so a CR2 and a DNG never share a JPEG.
- A photo whose name is the wanted one with a " (2)", while the wanted one is taken, stays as it is. Renaming twice changes nothing the second time.
- Photos are renamed one after another, each when its new name is free. In a circle (A to B, B to A) one photo waits as `A~renaming.CR2`, with its
  edit and JPEG. A change of case goes through the same name. Cancelling or closing the program ends a circle first.
- After a crash some photos have new names and some old ones, and one can be called `...~renaming`. It is a normal photo in the gallery, and renaming it
  again repairs it. What can remain of the photo that was just being renamed is in the section on A8. The undo of the group is lost.
- Undo skips a photo that was changed, renamed or moved since, and reports one whose old name is taken. A changed edit does not matter.
- Renaming one photo keeps its own dialog. In the core it makes a group of one photo, so `undo_group` and `redo_group` work with the `group` in the
  answer of `rename_photo`, with the same rules. In the window it is one step of `ChangeSteps`, so Ctrl+Z in the gallery takes it back, also when it was
  renamed in the editor. There Ctrl+Z belongs to the edits.
- `DialogList` in `dialog_content.h` is a list of any length in a dialog. Only the rows in view exist, so 5,000 names are no slower than 20.
- Every photo reads the names in its folder again before its files are touched, but only those that begin with its own name
  (`FileSystem::fileNames()` with a start). Windows looks them up in its index. Before, each photo read and compared all names of the folder.
- Edits whose photo another program has renamed are looked for once for each job (`LostEdits`) and not for each photo. Each one found is checked again
  before it is taken. One that appears while the job runs stays where it is and is found when its photo is loaded.
- 5,000 photos of 70 KB with 1,000 edits and 1,000 `.xmp` files in one folder: 107 s before, 12 s now, and the same for the undo. The rest is needed: 4 s
  to read the starts of the photos and the edits, 3 s for moves that are on the disk when they return, 1 s for writing edits. The order of the steps for each photo is the same.
  The program was killed at five moments of such a job: each photo had its own edit and `.xmp`, at most one `.tmp` file was left, and the next job went through.
- `--check-gallery` needs a copy that keeps the times of the files (`cp -a`), because JPEGs are matched by time.
- It must not be below a hidden folder such as `AppData`: the tree does not show it, and the checks crash. They also expect one photo with "ősz" in its name,
  and more photos than fit into the window.
- `--part 1/3` runs a third of `--check-gallery`. The three parts and `--check` can run at the same time, in about 50 s instead of 155 s, when each has its own
  copy of the folder and its own `LOCALAPPDATA`. A check that needs the state another one leaves belongs in the same group in `runGalleryChecks()`.

## Work package C10: data of the photo

`logic/photo_data.h` holds the data of one photo and describes the panel. The setting is `GallerySettings::info_shown`.

- File name, time, file size, folder, RAW+JPG and edited come from the gallery. The rest comes from the header of the file, or from the document
  when it is loaded. The catalogue is not asked, because it does not have all of these values.
- The header is read when a photo has been selected for 150 ms, so the photos passed with a held arrow key are not read. A number shared with the
  worker drops what is no longer wanted.
- While a photo is being read, the labels of the one before stay without their values, so the panel does not jump.
- The size in pixels is upright and without the user's crop.

## Work package C5c: export dialog

| File | Job |
|---|---|
| `app/export_dialog.h` | Asks, starts `core::startExport()`, shows the progress and the result. `ask()` takes a list of photos |
| `app/dialogs.h` | `DialogField`: a setting in a dialog, with a list, a text or a slider from 0 to 100. `showList()`: the drop-down list of any button |
| `common/settings.h` | `ExportSettings` |
| `dev/export_checks.cpp` | The simulated checks of `--check` and `--check-gallery` |

- There is one drop-down list, also for the profile and the language. It is in the document of the dialogs, so it can lie over a dialog. Closing it
  does not change `Dialogs::number()`.
- The suggested folder is the subfolder "Export" beside the first photo, so an export never meets the JPEG of the camera. It is created only when the
  export starts. JPEGs in it with the name of a raw file around it are not shown and not counted, those with a number in their name are photos.
- The core never replaces a foreign file. "Replace earlier exports" is not remembered, the user chooses it each time.
- The settings are saved when an export starts, not when the dialog is cancelled.
- An open crop is committed before the dialog opens. The export is a command of the document, so it comes after all edits made before.
- In a dialog, Enter opens a list only when the keyboard has gone there. After a click on the list Enter belongs to the default button.
- `data-attr-min` on a range input changes its value while the elements are being made, and the wrong value arrives as if the user had entered it.
  So the limits of the slider are fixed.

## Work package C6: the window

| File | Job |
|---|---|
| `logic/photo_selection.h` | The current photo and the selected ones, by photo and not by position. The current photo always belongs to them |
| `app/settings_tasks.h` | Copy, paste, choose, reset, undo and repeat of settings for one or many photos |
| `app/job_progress.h` | The only place that follows a job: the dialog with the progress, stopping, the end. Also used by files and export |
| `dev/selection_checks.cpp` | The simulated checks, part of `--check-gallery` |

- A click selects a photo and shows its data, a double-click or Enter opens it. Opening a selected photo keeps the selection, so that it can be edited, copied and pasted to the others.
  Opening another photo or an arrow key without Shift ends the selection. Photos that are filtered out or gone leave it.
- The bar is in the footer, so the photos do not move. When the gallery is narrow, it takes the place of the sorting
  and of the size of the pictures and loses its labels. That goes by the width of the gallery, because the panels beside it also take room.
- Ctrl+C keeps the settings as they are at that moment, with `takeSettings()`. Later changes of the photo do not matter. They are lost when the
  program ends.
- Ctrl+V pastes all but crop, angle and turn. The dialog starts with the same choice each time.
- Resetting also resets the crop, as the button in the editor does.
- Ctrl+Z in the gallery takes back the changes made from the gallery, several of them one after another, until the program ends. It does not touch
  a photo that was changed since then. A paste in the editor is a step of the open photo and is taken back there.
- Copying, pasting and undoing wait for each other, so Ctrl+C and Ctrl+V pressed quickly give the right settings. Their dialog with the progress
  appears only after 300 ms.
- Esc closes a dialog or empties the search field first, then it clears the selection.

## Work package C7: the window, the catalogue and sharpness

| File | Job |
|---|---|
| `core/photo_catalogue.h` | `PhotoCatalogue`: the interface. `catalog/catalogue_file.h` is the SQLite file `catalogue.db`, see the design above |
| `core/photo_filter.h` | `PhotoFilter`: the only filter, for the window and the commands |
| `core/photo_search.h` | Lists a folder into the catalogue, searches, starts measuring the sharpness |
| `core/src/search_commands.h` | `find_photos` and `measure_sharpness` |
| `app/filter_tasks.h`, `app/sharpness_tasks.h` | The filter bar, the sort list, the calculation and its strip above the bottom bar |
| `dev/filter_checks.cpp`, `dev/catalogue_measure.cpp` | Checks, part of `--check-gallery`. `--measure-catalogue <folder> --catalogue <file>`: times without a visible window, only reads the photos |

Stars and flags:

- Keys 0 to 5, also on the number pad, P, X and U: in the gallery for all selected photos, in the editor for the open one. A key sets a value and never
  toggles, and does not go to the next photo. A click on the last star again takes the stars away. They are also in the menu, the editor
  and the photo data panel.
- A click on the stars of a selected photo rates all selected ones. The second click of a double-click is ignored on the stars: RmlUi sends
  `Click` again after `Dblclick`, so `StarsElement::isSecondClick()` asks for it.
- Undo: each change of marks is one group in the order of the gallery (Ctrl+Z, Ctrl+Y there), also when it was made in the editor. In the
  editor Ctrl+Z belongs to the edit alone.

Filter:

- The filter stays when another folder is opened. Showing imported photos, and opening a photo from outside the gallery, clear it.
- "All photos" are the folders that were opened once. They are checked again when they are shown, but not watched. Missing drives are left out.
- When a rating hides the current photo, the next one becomes current.
- While data is still being read, a photo fits no filter for camera, lens, ISO or date. The commands say how many in `unread`.
  `find_photos` reads for at most 20 s in one call. Pages have 100 photos, at most 500.
- Files changed by another program: the folder watcher now also looks at `.json` files.

Sharpness:

- Calculated only after somebody chooses this sorting, only for the photos that are shown, with low priority. It stops with the button and when the
  folder or the sorting changes. What is done is kept. After a restart it is only offered.
- Photos without a score come last in both directions. The score belongs to the content of the file, so it survives a move.
  Edits do not change it.

Measured on the development computer without a visible window. The photo folder has about 14,400 files, but only 6,424 raw photos that Phausis reads.
For 14,300, small files without a picture and invented data stand in, so their first reading says nothing.

| | 6,424 real photos | 14,300 stand-ins |
|---|---|---|
| First listing | 0.67 s | 0.67 s |
| All data read, first time, files perhaps in the memory of the system | 12.0 s | - |
| Later start, everything known | 0.47 s | 0.38 s |
| Filter, search or sort | 0.2 to 1.4 ms | 0.5 to 2.3 ms |
| Scrolling, 99 % of the frames / longest | 13.4 / 17.1 ms | 13.9 / 17.1 ms |
| Scrolling during the first reading | 13.7 / 30.6 ms | - |
| All photos | 63 to 79 ms | 129 ms |
| Longest frame while a list arrives | 43 ms | 76 ms |

Not tested: a slow or a network disk, and the energy used.

## Work packages I1 and I2: import without the window

| File | Job |
|---|---|
| `core/imported_store.h` | The interface `ImportedStore` and `isImported()`, the rule for known files |
| `catalog/imported_files.h` | The store in `%LOCALAPPDATA%\Phausis\imported.db`. A damaged file or one of a newer version is an error and is never replaced |
| `core/import_folders.h` | The folder format such as `{year}/{year}_{month}_{day}`: check, example, and the folder of a day |
| `core/import_source.h` | The interface `ImportSource`, and `openFolderSource()` for a card or folder |
| `core/import_list.h` | What is new for each day, also while the list is read, the photos of a day, marking photos, and the choice of files |
| `core/photo_import.h` | The import job, and reading the collection |
| `src/source_thread.h` | The thread for calls that can hang, and a second one that gives it up |
| `src/import_previews.h` | Small JPEGs of given files of a source, for `preview_new_photos` |
| `src/import_commands.cpp` | The commands |

| Command | Arguments |
|---|---|
| `list_import_sources` | none |
| `list_new_photos` | `source`, `folder`, `folder_format`, `copy` (`both`, `raw`, `jpeg`), `files`, `photos` (true: every photo of the days), `days` (describes only these) |
| `preview_new_photos` | `source`, `photos` (at most 20 files). Answers with `pictures`: `file`, `state` (`done`, `failed`), then `image`, `mime_type`, `width`, `height` or `error` |
| `import_photos` | `source`, `folder`, `days`, `photos`, `leave_out`, `folder_format`, `copy`, `videos`, `jpegs_in_subfolder`, `again` |
| `read_collection` | `folder` |
| `mark_days_imported` | `source`, `days`, `photos`, `leave_out` (`days` or `photos` is needed), `videos`, `imported` (on the command line `--imported=false` takes marks away) |

`photos` and `leave_out` take full paths as `list_new_photos` gives them. One file of a photo stands for the raw file and its JPEG.

`preview_new_photos` gives the thumbnails that the window shows, at most 320 pixels and mostly 160. Over MCP each picture comes after the name of its file, on the
command line `--output FOLDER` writes them to a new folder, which cannot be on the source. A file without a thumbnail fails alone. When the source is
gone, the whole call fails. Each call lists the source again until it has found all files, because the ids of a camera are only valid while it is open.

For every other use of the list:

- `listImport()` reports `ImportCounts` four times a second, with the numbers for every choice of raw and JPEG, so changing the choice reads nothing.
  `changeTarget()` looks at other folders without reading the source again.
- `choosePhotos()` makes the selection for `startImport()`. One item of the job is one file. Give the same `ImportSource` to both.

Order of the import of one photo, and what a crash leaves:

| Step | After a crash |
|---|---|
| Check the folder and the free space for the whole job | Nothing changed |
| Copy each file as `NAME.MARK.phausis-copying` to the folder with all photos, compare the size, flush, compare with the original (camera: read back and compare the hash), open it | A temporary file. The next import of the same file removes it |
| Take the day from the photo, make the folder, find the names | The same, perhaps an empty folder |
| Name the JPEG and store its entry, then the raw file | Complete files. One without its entry is found by its name and size in the folder of its day |

- A name taken by another photo gets " (2)", the same for the raw file and the JPEG, also when one of them comes later.
- The time of an entry is the creation time from the source. When a file was created more than 10 s after it was written, it is a copy, and the time
  comes from the photo. In the owner's folders this is so for 12,679 of 14,292 files, and of these even the time of writing is mostly wrong.
- **Different from the plan:** the rule "same size, taken within 2 s" only counts for entries from the collection. Raw files that are not compressed all have
  the same size, so after an import that was interrupted the rest of a burst would have looked imported.
- A choice of raw or JPEG only concerns photos that have both. A photo with one file is always copied.
- A damaged photo from a card is copied with a note, because the copy is the same as the original. From a camera it fails, because the cable can be the reason.
- Marking a day makes entries for the files that are on the source now, so photos taken later on that day are still new.
- A target folder on the source is refused, so nothing is written to a card. Only one import runs at a time.
- Over MCP the card and the folder must both be allowed.
- When a source hangs after a cancel, it is left alone after 3 s. What its thread does later cannot give a file its name.
- The comparison with a card reads the original through the memory of the system, as for moves, so it may not come from the card a second time.

Tried on the owner's folders, only reading, with a test database and warm files: listing 14,292 photos in 338 folders took 0.5 s, and 6 s when the times come from
the photos. Reading the collection took 1.4 s. 369 RW2 files cannot be read, so they have the time of the file. Of all entries, 32 pairs have the same
size and time but other names. All of them have the same content, so the rule confuses nothing there. 77 files have wrong times on the disk that
nothing shows, and look new.

Tried with 27 copies of real photos: the import was killed at 24 moments. No half file had a final name, no entry was false, and the next import
completed everything.

Not tested: a real card, FAT and exFAT (the conversion of their times), a card that is really pulled out or a disk that is really full (both only simulated),
network drives, Linux.

## New demosaic (first stage of the image quality work)

Image version 9. It replaces the old one without a switch. Kernel: `demosaic_dfpd.cl`, the same algorithm as `dfpd2(soft=True, ref=False)` of the prototype.

- `render::demosaicMultipliers(PhotoInfo)` gives the as-shot multipliers, the largest is 1 and none is below 1/8. Without usable as-shot values they come
  from the first profile of the photo at the standard white balance for daylight.
- The linear image is now the raw value divided by the white level. Black stays in it (`cvl::keptBlack`), so nothing below black is lost. The local
  values of the kernel have black at 8192. Values below black are cut to 0 only when the result is written.
- The demosaiced image always has 16 bits, also for 8-bit raw data.

Measured on photos of the 77D:

| Check | Result |
|---|---|
| Kernel against `dfpd2`, two whole photos without the outer 8 pixels | at most 7.2 steps of 65535, mean of the largest channel about 1 |
| Rounding in the shadows (ISO 6400 photo, darkest 4 %) | 0.4 to 0.7 steps, no shift. One raw step is 5.3 there, noise at ISO 100 about 11. |
| Dark areas of the same photo | blue was 1.5 to 3 % too bright, now at most 0.5 % |
| Linearise and demosaic 24 MP, GTX 1080 | 5.9 ms before, 6.2 ms now |
| Colour at the edges of clipped highlights, RMS of 255 | `tree` 1.85 before, 1.75 now; `white_sky` 2.48 before, 2.70 now |

The outer rows and columns differ from the prototype, because it mirrors intermediate results and the kernel mirrors the mosaic.

Edges of clipped highlights that were orange or cyan are now rather pink, because green is clipped first. Rebuilding the highlights
before the demosaic removes this, see "Clipped highlights".

Of the 199 reference images 15 are unchanged: all synthetic ones except the four demosaic patterns. `linear.npy` of each photo changed only by the
black that is kept: in the two photos checked, cut at black it equals the old one within about one step.

## Noise reduction and sharpening (second stage of the image quality work)

Image version 10. With all of it off, the 199 reference images of the new demosaic are bit-identical. `detail_look_rgb8.npy` of each photo, 1000 x 1000
pixels from its middle, is the only reference image with it on.

| File | Job |
|---|---|
| `CVLight/detail.h`, `kernels/detail.cl`, `kernels/detail_dct.cl` | The work itself: `start()`, one `processTile()` for each tile, `finish()` |
| `render/src/detail_settings.*` | From the settings of the user to strengths. All strengths are in one table over the ISO |
| `render/src/noise_model.*` | Noise of the sensor, and what the demosaic makes of it |
| `render/src/photo_noise.*` | Noise of photos with finished colours, measured on the photo |
| `render/src/napalm_gpu.*` | `hasDetail()` and `improveDetail()`, which does one short step |
| `render/src/scheduler.*` | Runs these steps before the first strip of a request that needs them |

- **Noise of files without a noise profile** (image version 23): the table of the 77D by ISO, times a factor for the area of a pixel (`noiseFactor()`). `LensList::pixelPitch()` gets
  the size of a pixel from the crop factor of the camera, rounded to 0.01 micrometres, so cameras with the sensor of the 77D have exactly its figures. The strengths still go by ISO only.
  Why it is not measured on the photo is under K6 in [colour-correctness-plan.md](colour-correctness-plan.md).
- A window request has `may_be_unfinished`. It is rendered at once, and when the detail work was missing, `RenderResult::finished` is false. Then the window
  sends the same request without the flag. Until its first strip a newer request of the view can replace it; tiles that are done are kept unless the
  detail settings changed.
- Two photos cannot be in work at once: a step for another photo gives up the tiles of the first.
- The tiles are written into a second 16-bit image, which holds the brightness, its root for the colours, and the colour differences. `finish()` turns
  it into camera colours, then it replaces the old one. The result does not depend on the size of the tiles (1024 and 512 were bit-identical).
- Tiles are 1024 pixels, 512 on graphics chips with shared or less than 4 GB of memory, and smaller again when the memory cannot be reserved.
- The settings hold the mode and both strengths. Automatic always means 50 and 50, off 0 and 0. A change of a strength makes the mode custom, as with
  the white balance. Up to 50 a strength mixes the filtered image with the original one, above it the filter expects more noise.
- Sharpening always uses the clean brightness, also when the noise reduction is off, so it does not sharpen noise.
- After the first change of the sharpening, what the noise reduction has made stays in graphics memory (`cvl::Detail::Kept`, 20 bytes per pixel, 480 MB for 24 MP).
  Each further sharpening is one short step, and previews show it at once. The pictures are the same bit for bit. 32 bits are needed for that: the
  finished 16-bit image cannot be sharpened again.
- It is only kept when everything together needs at most a quarter of the graphics memory: 24 MP from 4 GB, 45 MP from about 7 GB. Otherwise, and when the memory cannot
  be reserved, all the work is repeated as before. Other noise settings drop it, and so does the next photo.
- In a kernel macro, a parameter with the name `x` also replaces the `.x` of a vector in the macro.

Compared with the Python prototype on crops of 400 x 400 pixels, before the strengths were changed and with every block in both passes (RMS of 255 after a gamma of 2.2):

| Photo | Brightness | Colour |
|---|---|---|
| 9492, ISO 6400 | 0.08 | 0.53 |
| 7595, ISO 6400 | 0.23 | 0.81 |
| 1383, ISO 6400 | 0.11 | 0.46 |
| 4354, ISO 1600 | 0.08 | 0.28 |
| 8541, ISO 100 | 0.01 | 0.04 |

The colour differs a little because the coarse levels work on a smaller image. After that the first pass was changed to use every second block, which
saves about 80 ms and changes the result by 0.2 to 0.35.

Changed against the prototype after one round of tuning: grain times 1.4 at ISO 1600, slightly more fine grain at ISO 6400, there also stronger limits for fine
colours and weaker ones for coarse colours. Weaker limits for all colours brought colour noise back.

Measured with a 24 MP photo at ISO 6400 on a GTX 1080:

| What | Time |
|---|---|
| All detail work | 417 ms, 484 ms for the first photo of a program, about 0.5 s more when the kernels are not in the cache yet |
| One tile, which is the longest wait for the preview | 15 to 16 ms, the first and last step 23 ms |
| New sharpening until the finished picture in the window | median 450 ms, longest 567 ms |
| Exposure slider while the detail work runs, from input to the finished frame | median 33 ms, the same as without it |

Sharpening slider with the noise reduction kept, measured through `GpuRenderer` without the window, with 24 MP photos at ISO 100, 1600 and 6400 on the same card:

| | Before | Now |
|---|---|---|
| Finished picture at 100 % (1800 x 1200) and at fit (1500 x 1000) | 360 ms | 21 and 18 ms |
| The first change after opening or after other noise settings | 360 ms | 400 ms |
| Graphics memory of the program after it, and the highest while it works | 351 and 794 MB | 823 and 1059 MB |

270 pictures (30 settings of three photos, at fit, 100 % and as a 16-bit export) are byte-identical to those before the change, with and without the kept noise reduction.

The kernels were made faster after these measurements. Tiles, first and last step of three photos in the CLI: 467 ms before, 312 ms after. The export of
the three photos differs in at most 0.023 % of the JPEG values, by up to 5 steps, because rounding decides a few limits the other way.

- `detail_dct` read its table of 128 numbers from the buffer for each block. Now each group copies it once into local memory. This was the largest gain.
- The sums of the noise bands are calculated once on the CPU instead of for each pixel.
- No gain: `-cl-mad-enable`, the weights of `detail_blur` in local memory.

Faster again on 2026-12-30, 24 MP, all detail work: 13.6 s to 5.4 s on an Intel HD Graphics 5500 (Mesa `hasvk`), 320 ms to 252 ms on the GTX 1080:

- The sums of the blocks were in local memory, 16 KB for each group. Now `detail_dct_first` and `_second` write the clean blocks into a buffer and
  `detail_dct_add_*` adds them up, so no block is calculated twice at the borders of the groups. The buffer needs about 83 MB for a tile of 1024 pixels and 30 MB for 512.
- Mesa keeps all four numbers of an image read in registers on Intel chips before Skylake, also when only one is used. So each row is transformed right after it is
  read. The pilot is read at other coordinates than the input, because the compiler otherwise keeps the 64 coordinates. Without both, most of the time went
  into moving registers to memory.
- `exp()` and `/` of OpenCL are calculated with 60 and 10 instructions. `native_exp()` and `native_divide()` need one or two.
- The blocks and the colour levels leave out the edge of the tile that no later step reads (`BLOCK_EDGES`, `colourEdge()`). This changes no bit.
- No gain on the Intel chip: shares with 16 bits (the compiler undoes it), shares in local memory, 16-bit floats for the colours (mean difference
  9 of 65535).
- Not done: tiles of 1024 pixels where the memory is shared. The Intel chip then needs 4.5 s instead of 5.4 s, but each step takes about 190 ms instead of
  60 ms, which is how long a slider can wait, and the tiles need about 300 MB instead of 100 MB.

## Lens corrections: coloured edges and distortion (packages A11 and B12, part of A9)

| File | Job |
|---|---|
| `color/lens.*` | `RadialScale` (a polynomial of the distance), `Fringes`, `Distortion`, and `fillFrame()` |
| `rawio/lens_list.*` | Reads the Lensfun files with own code and finds a lens |
| `rawio/dng_photo.cpp` | `readLens()` for the opcodes `WarpRectilinear` and `WarpRectilinear2` |
| `render/src/fringe_measurement.*` | Finds the fringes on the edges of a photo |
| `CVLight/kernels/hsv_map_correct.cl` | `readPhoto()` applies both |
| `lenses/lensfun` | The data, unchanged. `.gitattributes` keeps its line ends |

### How it works

- The settings are `fringe_correction` and `distortion_correction`. Both are on for a photo without edits. Saved edits without them load with both off,
  as with the detail settings. `get_photo_info` tells the source of the data (`file`, `lens_list`, `measured`), `render_preview` whether the fringes were corrected.
- `readPhoto()` calculates the place of green on the sensor, first with the matrix of the geometry, then with the distortion. From there it gets the
  places of red and blue. So the photo is resampled once, and a switch does not calculate the detail image again.
- With a lens correction, photos that are not made smaller are read with Catmull-Rom, without one as before. With both off the reference images are bit-identical.
- `fillFrame()` scales the straight picture so that it just fits into the frame of the sensor. There are no empty corners, the size of the image does not
  change, and a crop is a part of the straight picture, so saved crops stay valid. Data that folds the picture is not used.
- `Geometry::imageToSensor()` and `sensorToImage()` include the distortion, `imagePixelsToSensor()` does not. The window uses the second one only to place pictures
  of the same photo over each other.
- A lens is found when its name and the camera are in the list. Names are compared without spaces, signs, upper case and the maker. Between two focal lengths the
  polynomials are mixed. An entry that was measured on a smaller sensor than the one of the camera is not used.
- Without data the window shows "Not measurable" or "No data for this lens" in place of the switch.

### The owner's lenses

| Lens | Photos | Distortion | Fringes that cannot be measured |
|---|---|---|---|
| EF-S18-55mm f/4-5.6 IS STM | 4639 | Lensfun | Lensfun |
| EF70-300mm f/4-5.6 IS II USM | 874 | no data | stay |
| EF50mm f/1.8 STM | 848 | Lensfun | Lensfun |
| EF-S18-135mm f/3.5-5.6 IS STM | 63 | Lensfun | Lensfun |

None of the DNG files of the owner has opcodes, so those are only tested with a file made by the test.

### Measuring the fringes

- The measurement comes before the Lensfun data, because it removes more, see the table below. Lensfun is used for photos that cannot be measured, and only data in the file itself comes first.
- It works on the mosaic, on the CPU, when the sensor data is read. In every second block of 48 x 48 pixels red and blue are compared with
  green: colour = a * green + b + a * shift * slope of green. A second round starts from the result of the first.
- The model is p0 * r + p1 * r^3 plus one shift for the whole colour. The shift matters: the parts of the 18-55 are not exactly in line, up to 0.7 pixels, with the
  same sign in photos from 2019 to 2023. Without it many photos were refused, because their halves did not agree.
- A photo is refused when it has too few blocks with edges, or when the left and right or the top and bottom half differ by more than 0.8 pixels.
- On a made-up mosaic with a known shift the error is below 0.05 pixels. Photos with the same lens and focal length agree within about 0.2 pixels.
- Of 80 random photos it worked for 24 of 25 with the 18-55, 9 of 10 with the 50 and 29 of 45 with the 70-300. The refused ones are mostly sky, birds and blurred backgrounds.
- Only 75 % of the measured shift is applied (`SHARE_AFTER_DEMOSAICING`). Demosaicing takes fine detail of red and blue from green, where it is not shifted. With the
  whole shift, finished pictures had too much correction: the best share was about 0.65 on fine and 0.85 on coarse edges. The value belongs to this demosaic.

### Measured

Average shift of red / blue over the frame in finished pictures, in pixels, on coarse edges. The colour matrix makes these numbers larger than the shift on the sensor. The
same method measures and checks here, so the pictures were also compared by eye.

| Photo | Without | Lensfun | Measured |
|---|---|---|---|
| 6382, 18 mm | 2.29 / 0.67 | 0.40 / 0.60 | 0.36 / 0.13 |
| 6864, 18 mm | 1.99 / 0.67 | 0.40 / 0.61 | 0.19 / 0.09 |
| 6320, 35 mm | 1.41 / 0.97 | 0.49 / 0.88 | 0.16 / 0.11 |
| 9632, 35 mm | 1.22 / 0.44 | 0.24 / 0.37 | 0.06 / 0.02 |
| 9603, 55 mm | 0.38 / 0.74 | 0.38 / 0.75 | 0.07 / 0.07 |
| 7147, 70 mm | 0.91 / 0.93 | | 0.12 / 0.12 |
| 8679, 300 mm | 0.67 / 1.05 | | 0.09 / 0.15 |
| 9250, 300 mm | 0.57 / 0.68 | | 0.19 / 0.11 |

Distortion at 18 mm: the edge of a box over 2400 pixels was up to 15.2 pixels away from a straight line, now 4.1.

24 MP photo on a GTX 1080, median of 15:

| What | Off | Both on |
|---|---|---|
| Picture of 1500 x 1000 | 3.4 ms | 3.9 ms |
| Picture of 6000 x 4000 | 38 to 42 ms | 44 to 47 ms |

The measurement adds 30 to 55 ms on the CPU when a photo is read. The list of lenses takes about 50 ms once per program. On the GPU only a buffer with 41 numbers is
larger, there is no new image.

### Known limits

- The colours are moved after the demosaic. On strong edges this is good, but in fine texture and noise single pixels get a little more false colour than
  before. Moving red and blue before the demosaic would be better, but every switch would then calculate the demosaic and the detail again.
- Clipped edges, purple fringes around very bright lights and fringes in front of or behind the focus are other effects and stay.
- Cameras with a fixed lens are not in the way the list is searched. Shares along a circle in the opcodes of a DNG are ignored, and only its first warp is used.
- Whether the fringes can be measured is known only after the sensor data was read, so `get_photo_info` says `measured` also for a photo that is refused later. `render_preview` tells what was used.

### Dark corners (package B13)

- `vignetting_correction` follows the same rules as the two other switches. The data is the opcode `FixVignetteRadial` of a DNG, otherwise Lensfun.
- `LensList::Calibration::lightAt()` weights all entries of a lens like Lensfun (Shepard, power 3.5) by focal length, aperture and distance. The distance to
  the subject is not read, so 1000 m is taken. An entry further away than 1 in this measure is not used.
- `color::Vignetting` holds the light that is left, a polynomial of the distance on the sensor. `readCorrected()` divides by it, after the distortion. It never makes a
  pixel darker, and the final clip comes later, so blown-out areas stay white. Noise in the corners grows with the gain.
- A position in a DNG is taken as one on the sensor, also when its opcode comes after the one for the distortion.
- Of the owner's lenses the EF-S18-135 STM and the EF50 STM have data, and the EF70-300 IS II. The EF-S18-55 IS STM, with most photos, has none in Lensfun.

## Clipped highlights (package B14)

| File | Job |
|---|---|
| `color/levels.*` | `clipLevel()` finds the raw value at which the sensor really clips |
| `CVLight/highlights.*`, `kernels/highlights.cl` | Rebuilds clipped pixels of the mosaic |
| `render/src/render_setup.cpp` | `photoHeadroom()` and `whiteSetup()`: how much of the range above white is used |
| `CVLight/kernels/hsv_map_correct.cl` | `clipToWhite()` with the hue kept, `readWithoutPurple()` |

### How it works

- The setting is `highlight_repair`, on for a photo without edits. Saved edits without it load with it off and look as before.
- The white level of Canon files is up to 28 % below the value where the sensor clips, and the values between are good. So 1 in the linear image is now the real
  clip. This changes the rounding of old edits by at most 4 of 255, `linear.npy` has another scale.
- `highlight_colours` sums the bright colours that are not clipped in cells of 16 x 16 pixels, without edges, where fringes of the lens are. The CPU fills empty cells from
  their neighbours.
- `highlight_repair` estimates a clipped pixel from the other channels in 5 x 5 pixels and the colour of its cell. With two known channels their ratio tells how
  much of this colour is there. With one it fades to neutral while the last channel comes close to clipping. Without any the pixel is neutral.
- The demosaiced image stores camera colour times `Highlights::Photo::scales()`, which are the as-shot multipliers divided by the brightest value. So a rebuilt colour fits into
  16 bits. The local values of the demosaic had this precision before.
- Exposure below 0 first moves the clip up to `photoHeadroom()`, only the rest darkens the picture. Before, white became grey.
- Colours above white keep their hue and fade to white, instead of clipping each channel. The tone step does the same (`keeps_hue`).
- `readWithoutPurple()` takes away the purple light that lenses put next to very bright areas. It works when `highlight_repair` and `fringe_correction` are both on.
  Purple that is also found on the side away from the bright area is kept.
- Thumbnails and quick previews do not wait for the detail work, but always have the right state of the highlights.

### Measured, 24 MP on a GTX 1080

| What | Repair off | Repair on |
|---|---|---|
| Moving a slider, 1500 x 1000 | 3.7 ms | 4.8 ms, 6.4 ms with exposure below 0 |
| Moving a slider, 2400 x 1600 | 11 ms | 15 ms |
| Whole photo, 6000 x 4000 | 51 ms | 65 to 81 ms |
| Switching it, without detail | 11 ms | 27 to 39 ms |
| Switching it, with all detail work | 330 to 350 ms | 355 to 375 ms |

Calculated memory: 0.75 MB more for each photo, and 48 MB while a photo without detail work is demosaiced.

### Known limits

- Thin twigs in front of the sun keep some pink, because the fringes there are wider than the area that is searched. Lamps can keep single yellow or blue pixels.
- With exposure 0 the clouds near white are not darker than before. The JPEG of the camera shows more of them, because its curve is flatter there.
- A photo whose sensor clips below the white level is recognised only when enough pixels are clipped. Raw files with a linearisation table use the white level.
- Large areas where all channels are clipped are plain white, nothing is invented there.

### Too little graphics memory for the detail work

`Gpu::improveDetail()` returns false when the memory is too small even for the smallest tiles or for the second image. The photo is then shown and exported without
noise reduction and sharpening, `detail_skipped` is true in the results of `render_preview` and of an export, and the window says it once per photo. Tested with a
simulated graphics chip, not with a really full one.

## Light and colour (package B11)

Design, constants, times and weak points: `light-colour-plan.md`.

| File | Job |
|---|---|
| `model/tone.h` | `blackPointOf()` and `blacksFromOldShadows()`: the setting blacks and its old form |
| `render/src/render_setup.cpp` | `lightOf()`, `lightNumbers()` with the strengths, `whiteSetup()` for highlights below 0, `baseNumbers()` |
| `CVLight/light_base.*`, `kernels/light_base.cl` | The brightness of the area around each place, by a guided filter |
| `CVLight/kernels/tone_mapping.cl` | `applyLight()` in kernels of its own |

- With all seven settings at 0 `RenderSetup::light` is empty and the kernels without light run, so old pictures stay bit-identical. Blacks is only the black point of the
  exposure ramp and needs no light.
- A saved edit without `"blacks"` is older than B11: its `shadows` is the black point and becomes blacks. The name `shadows` now means the local setting.
- The base (`NapalmPhoto::light_base`) belongs to the place on the sensor. So strips, regions and the whole picture agree bit for bit. It has to be dropped where the image
  changes: in `demosaic()` and at the end of `takeDetailStep()`. A new white balance does not change it.
- The exposure of the edit changes it since image version 24. Reading the photo is the slow part, so its result is kept (`measured_light`) and only the second half is done again.
- The colour step writes the brightness around the pixel into alpha of the colour image, and there colours can be up to `WhiteSetup::headroom` above white.
- Highlights below 0 raises the limit in `whiteSetup()` and gives the darkening back in `white` and `black` of the ramp.
- Tables on the GPU are read with 8 bits between two entries. A test with a tone curve of two entries measures only this rounding.
- Reference images: `light_look_rgb8.npy` and `light_builtin_rgb8.npy` for each photo.

## Before and after (package C13)

- The key is Y, a toggle. `\` of Lightroom needs AltGr+Q on a Hungarian keyboard; it works where the layout has it as a key of its own.
- "Before" is the first entry of the history with the crop, angle and turn of now (`PictureFlow::stateBefore()`). An old edit is therefore compared with
  the corrections as they were when it was made. Lens distortion counts as an edit.
- `PictureFlow::m_before` belongs to the window only. A new revision, a running change, a tool, another photo, the gallery and Escape end it (`updateBefore()`).
- The finished picture of the other side is kept (`m_kept`) and shown again when exactly the same is asked for (`PictureSource::reuse()`). This costs one more
  picture of the window's size on the graphics card (`DisplayPictures::USUAL_COUNT` is 4), not a second photo. Zooming or moving the picture drops it.
- The detail result exists once per photo. When the two sides differ in noise reduction, sharpening or fringes, the first switch calculates it, and so does
  the first new picture after going back, for example after zooming. Without shared pictures (a fallback for some graphics chips) nothing is kept.
- Measured with 24 MP on a GTX 1080, window 1600 x 900, from the key to the finished frame: same detail settings 7 to 9 ms the first time, then 4 to 6 ms;
  other noise reduction 400 ms the first time, with a preview at once, then 4 to 5 ms.

## Comparison slider (package C16)

- Shift+Y or the second button. `Comparison` (`src/app/comparison.h`) has a picture source for each side; `CompareLine` (`src/logic`) keeps the line as a share
  of the visible part of the photo, so it stands still while the photo moves under it. A double-click on the line puts it in the middle.
- Moving the line draws the two finished pictures again, each with a scissor at the same column (`PhotoElement::split()`). Nothing is rendered.
- Both sides change together: a new pair is shown when both pictures have the same region and geometry. Until then the old pair moves with the photo. The next
  pair is asked for only when the last one arrived, so a long drag still shows new pictures. There are up to six pictures of the window's size
  (`DisplayPictures::COUNT`); those above four are released afterwards.
- Editing goes on with the slider, and only the edited side is rendered, unless the edit changes the geometry. The histogram belongs to the edited side, the
  clipping marks are on both. The crop tool, the picker, another photo, the gallery, Escape and Y end it. Y shows the whole photo before the edits.
- Two detail results: `Renderer::compare()` names both states. When they differ in detail work, `NapalmPhoto` keeps a second `DetailResult` until the
  comparison ends, if the photo with both needs at most half of the graphics memory (`hasRoomForTwo()`). It counts for the memory budget of the photos.
  Otherwise, or when the memory runs out, there is one result, and it is calculated again once per stop of the photo and not in between.
- A renderer with a device of its own (graphics chips that cannot share pictures) crashed at the start: napalm loads the Vulkan functions again for its own
  instance, without those for windows. `Instance::shareFunctionsWithKernels()` lets napalm load first. `--copy-pictures` runs this path.
- `--measure-comparison` measures, `--graphics-memory <MB>` gives the renderer less memory. The checks (`dev/comparison_checks.cpp`) are part of `--check`.

| 24 MP, GTX 1080, 1600 x 900, 100 %, median | Same detail settings | Different | Different, one result only |
|---|---|---|---|
| Start, both sides visible | 8 to 11 ms | 11 to 15 ms, sharp after 380 ms | 570 ms |
| Moving the line | 2 to 4 ms | 2 to 3 ms | the same |
| Moving the photo, both new sides | 7 to 8 ms | 7 to 8 ms | 11 ms, longest 32 ms |
| One step of the wheel with 200 ms of animation and all detail work | 315 ms | 315 ms | 740 ms |
| Exposure edit | 7 to 9 ms | 7 to 8 ms | 9 ms, once 440 ms |

Graphics memory of the program: 505 MB with the photo, 692 MB with the second result, 934 MB at the peak while calculating, 504 MB after ending.

## Presets (package C14)

- `core/presets.h`: `PresetFiles` keeps one JSON file per preset in the folder `presets` of the application data. The file name is the name, checked with the
  rules for photo names. A preset is a `CopiedSettings` with a name, so applying is `pasteSettings()` and the group job for many photos.
- The file has `format_version`. Settings a preset does not name stay as they are in the photo. Unknown fields are ignored on reading and kept on renaming;
  replacing a preset writes a new file without them. Values out of range, a newer version and damaged files are reported and skipped.
- Written to a temporary file, then put in place without replacing, unless replacing was asked for. `DataLock` keeps a second program out of the data folder.
- Without a choice, `usualPresetSettings()` leaves out crop, angle, turn and white balance, also "as shot", because it would reset the one of the target.
  Ratings and flags are never part of a preset. A profile of another camera is skipped when applying, as with copying.
- The history step is "Preset: NAME" with the action `apply_preset`. Deleting is final, after a question.
- In the window: the title bar of the editor, the bar of the selection and the photo menu open the same list (`PresetTasks`). The side panel has nothing new.

## Work packages I3, I4 and I5: the import window and the camera on the cable

| Part | Content |
|---|---|
| `core/camera.h` | The interface `CameraDevice` with the few calls that are needed, and `openCameraSource()`, the `ImportSource` on top of it |
| `src/camera_windows.cpp` | The only file that talks to a camera (Windows Portable Devices) |
| `core/import_places.h` | `ImportPlaces`: the cameras and the cards that are connected, and a notice when that changes. On Linux cards come from the list of mounts, and cameras are the folders in which gvfs shows them. It asks gvfs to open a camera (`gio mount`), because KDE does not. Opening a photo there takes 1.5 to 3 s, so the previews are the camera's own, and one photo tells whether the file times are local or UTC |
| `tests/simulated_camera.h` | A camera and a list of places for the tests and the checks of the window |
| `app/import_dialog.h` | Asks, starts the import, shows the progress and the result. It also holds the list of places for the button |
| `logic/import_messages.h` | The rows, sentences and the summary, and which folder the gallery opens afterwards |
| `common/settings.h` | `ImportSettings`, the key `import` of the settings file |
| `dev/import_checks.cpp` | The simulated checks, part of `--check-gallery` |

Only reading:

- The device is opened with `GENERIC_READ` and files with `STGM_READ`. When that is refused, it is an error and nothing else is tried.
- `CameraCode.CanOnlyRead` reads the source file. It fails for names such as Delete, SetValues or SendCommand, and for every call on an object that is
  not in its list. A new call has to be added there on purpose.
- The checks and screenshots of `phausis_dev` always get simulated places, so they never see a real camera.

The camera:

- One `ImportSource` is one connection. After the cable was pulled out, every call gives `Disconnected`, and a new source is needed. The first failure looks
  like any other (0x8007001F), so the source then asks for the root of the device: when that fails too, the camera is gone.
- After `Disconnected` the job does not try the rest of the files. They fail at once, and the next import takes them.
- `cancel()` first only sets a flag, which a running read sees after its block. Only when the call still runs after 300 ms, the device is told to cancel, on a
  thread of its own, because this can hang too. The connection is closed on its own thread for the same reason.
- A call that finds the camera busy is made again for 2 s. A read is not repeated.
- The path of a file is the name of the camera, then the folders on it. Characters that Windows does not allow become `_`, so a name cannot lead out.
- Listing the places asks Windows and opens no camera. Drives in this list are left out, because a card is found by its folder `DCIM`. A phone appears like a camera.
  Windows tells when a device comes or goes. Phausis looks again 2 s later and whenever the window gets the keyboard, because a card can be announced before
  it can be read.
- In the commands, `source` is `camera`, `camera:NAME` or a folder. Over MCP a camera needs no permission of its own, but the target folder does.

The window:

- **Different from the plan:** the button shows a dot and the name of the camera, not the number of new photos. Counting would need to open the camera without being asked.
- The numbers appear while the list is read. Import and "Mark as imported" wait until it is complete.
- The settings are saved when an import or the reading of the collection starts, not when the dialog is cancelled.
- Marks can be taken back until the dialog closes. Later only `mark_days_imported --imported=false` can do it.
- After the import the gallery opens the folder of the day with the new photos selected, or the folder around several days with
  all photos inside. When that would be the folder with all photos, it opens the last day and a notice names the other days.
- `DialogContent::is_wide` puts the rows and the list beside the fields. `DialogRow::has_check` and `note` are only for lists.
- Videos are files of their own, never the pair of a raw file. The date comes from the source, because Phausis cannot read it from a video.

The small pictures (I6):

| Part | Content |
|---|---|
| `core/import_thumbnails.h` | `ImportThumbnails`: reads the thumbnails of a source one after another. `want()` replaces what has not started, `finish()` tells when the source is free |
| `PhotoSource::readThumbnail()` | The smallest picture stored in a file on a card. A JPEG without one in its EXIF data is read as a whole |
| `logic/import_photos.h` | `ImportPhotos`: the photos of each day, which are left out, and the counts |
| `app/dialog_tiles.h` | The tiles below the open rows of a `DialogList`. As in the gallery, only the seen ones have elements |
| `app/thumbnail_store.h` | Which picture is where in the atlas, shared with the gallery |

- Only one thing may use a source at a time. So the pictures start when the list is complete, and an import first waits for `finish()`. When the
  source does not answer, the dialog says so, and can be closed. A new list is a new connection, which waits until the camera has ended the old call.
- Only seen tiles ask for a picture. Pictures up to six rows away are kept.
- The camera puts black bars above and below its thumbnails. `catalog::withoutBars` cuts them off.
- The camera does not tell how a photo has to be turned, so an upright photo from the cable lies on its side. From a card it is upright.
- In the checks, `ImportWindow::tiles()` also gives tiles that are scrolled out of sight. A click on one of those hits whatever is there.

Not tested: the real camera with this code, a phone, two cameras at once, and a card that is put in while the window is open.

## 16-bit TIFF export (package C15)

- The renderer already had the output format `Rgb16`, so the TIFF is made from the 32-bit result, not from 8 bits. `ImageOptions` in the core is
  either `JpegOptions` or `TiffOptions`. `rawio::JpegFiles` writes both, only its name is older.
- Strips of about 1 MB are compressed in up to 8 threads and written in order, so memory does not grow with the photo: exporting a D850 file of
  45 MP takes 391 MB at the peak and 3.4 s, as a JPEG 337 MB and 2.1 s.
- Deflate with the horizontal predictor. There is no choice of compression, because all common programs read this one.
  45 MP give 218 MB, 24 MP 109 MB.
- sRGB is the only profile. The tone step limits colours to sRGB and the camera looks are fitted in it, so a file in Adobe RGB, Display P3 or ProPhoto
  would hold no more colours. That needs a change of the renderer and of all looks first.
- EXIF, temporary file and the rules for existing files are those of the JPEG.

## CR3 and NEF (package A13)

**Own decoder instead of the library LibRaw.** The library would be a second way to read all formats, one more DLL to ship, and its errors and limits
would differ from ours. `rawdecode` already has the reader for TIFF directories, the maker notes and the safety checks, so only the decompression
was missing. The files `crx.cpp`, `nikon_compressed.cpp` and `camera_matrices.cpp` are derived from LibRaw 0.22.3 under its CDDL 1.0 option. The
rest of the program may stay closed, but **the source of these three files must be offered to everybody who gets the program**. New formats of
new cameras have to be added by hand, which is the price of this way.

| Read | Not read, with a message |
|---|---|
| CR3: lossless and C-RAW, also the 1.6x crop | CR3 with an unknown layout of the colour data |
| NEF: lossless, both kinds of lossy, packed and plain, 12 and 14 bits | NEF with High Efficiency (Z 8, Z 9, Z f, Z6 III), small raw, "striped packed", unknown cameras that do not store the black level (D1), D1X, NRW and Coolpix 5700 |

- `camera_matrices.cpp` has the exact names of the cameras. One that is not in it gets approximate colours (see "PEF, older ORF and approximate colours").
  To add one, add its line. There are no fitted looks for these cameras yet, so the profile is "Built-in".
- White level: CR3 tells it. NEF does not, so it is the largest number, with exceptions in the list, and the renderer corrects it from clipped areas.
- Active area of a NEF: tag 0x0045, or in older cameras the size of the camera's JPEG.
- Photos taken in HDR PQ mode (R8, R5 Mark II) have only HEVC previews. The gallery renders their thumbnails.
- NEF files name the lens only on newer cameras. Others tell only "35mm f/1.4", which different lenses share, so the lens list is not used for such names.
- Compact cameras such as the G7 X Mark III need the correction of their lens, which is in no list. Their corners stay dark and bent.

Checked with 61 CC0 files from raw.pixls.us (31 CR3 of 21 cameras, 30 raw files of 23 Nikon cameras), against LibRaw 0.22.2:

| Check | Result |
|---|---|
| Samples of the sensor | All 54 files that can be read are identical, except the last two rows of the 1 J5, which LibRaw leaves empty |
| Refused | 7 files: one small raw, two High Efficiency, one NRW, three without a matrix |
| Finished pictures beside the camera's JPEG | Colours, orientation and edges fit. Files without a JPEG preview were only looked at |
| Damage | About 2400 cut or changed files with AddressSanitizer: no crash and no access outside memory |
| Decoding | CR3: 24 MP 75 to 150 ms, 45 MP 220 to 270 ms. NEF: 24 MP 170 to 250 ms, 45 MP 370 ms, uncompressed 25 to 100 ms |

The tests in the repository make small NEF files. There is no test file for a readable CR3, because that needs an encoder for CRX.
Not seen in any sample: CR3 with several rows of tiles.

### Old Nikon cameras

D100, D1H, Coolpix A, Coolpix 8400 and 8800. What is special was found with dcraw 9.28 and ExifTool's tag tables:

- **D100:** "compressed" files are really 10 samples in 16 bytes. The file names a width of 3034, but the rows hold 3040.
- **8400 and 8800:** the even rows come first, then the odd ones.
- **D1H:** the maker notes are a directory without a header.
- **White balance:** tag 0x000C, or 0x0097 in version 0100 (D100), or 0x0014 (Coolpix). **Black:** 0, as in all older bodies.
- **Matrices:** the table of dcraw. They are in a list of their own, so the approximate colours of unknown Nikon cameras stay as they were.
- The size of the picture is that of the camera's JPEG (`PICTURE_SIZES`), because these files hold only small ones.

Refused with a message: D1X (pixels twice as tall as wide) and Coolpix 5700 (cyan, magenta, yellow and green filters).
The 5 CC0 files that open are identical with LibRaw 0.22.2, and their pictures have the framing and the turn of the camera's JPEG.

## More Canon cameras with CR2

- **Colour filter:** tag 0xC5E0 tells which of the four Bayer layouts the sensor has, counted from the corner of all samples. The crop is applied to it as for NEF.
- **Colour data:** `cr2_colour_data.cpp` has one line for each layout of tag 0x4001, found by its length. The positions are facts from ExifTool's tables of Canon tags,
  without its code. Compact cameras store the same words as 5120 bytes in two versions, told apart by the first word.
- **A new camera** needs its line in `camera_matrices.cpp`, and one in the table of layouts only when its layout is new. A compact camera without a matrix gets
  the median of the Canon cameras. A DSLR without one, but with a known layout, keeps the matrix of the 77D. Both are marked as approximate.
- **The 77D, 800D and 700D are left out of the list on purpose:** their looks were fitted to the approximate matrix, so another one would change their photos. They are marked as approximate (D6).
- **White level:** cameras that do not store it use all bits, with exceptions in the list. The 1000D has samples of 12 bits, but levels for 14.
- **Refused with a message:** sRAW and mRAW, unknown layouts (1D Mark III, 1Ds Mark III, 20D, 350D, 1D Mark II), and files without colour data (G9, CHDK).
  The G10, S90 and SX1 IS have a matrix, but there was no CC0 file to try them.

Checked on 2026-12-24 with 51 CC0 files of raw.pixls.us, one for nearly each camera, against LibRaw 0.22.2: samples, colour filter layout and white balance are identical, the
black levels differ by 2 at most. The exported photos fit the JPEGs of the cameras in brightness and colour, without patterns and without magenta highlights.
Only the headers were read of the 5DS, 5DS R, G1 X Mark III, G3 X, G5 X, G9 X, G9 X Mark II, G11, G15, S100, S120 and SX60 HS. There was no file of the 1D X: its line is from the tables alone.
Eight exports of the 77D, 800D and 700D, with their looks and with "Built-in", are the same bytes as before.

## More raw formats: preparation (package P0)

The plan for RW2, RAF, PEF and the gaps is `docs/raw-formats-plan.md`.

- **The table of formats** is `rawdecode/src/formats.cpp`: extensions and the function that recognises and opens a file, in the order in which they are tried.
  Files are recognised by their content, so a wrong extension does no harm. `rawdecode::extensions()` and `rawdecode_extensions()` give the list to others.
- **A second list** is `PHOTO_EXTENSIONS` in `core/src/edit_files.cpp`, because `core` may not use `rawdecode`. A test of the desktop compares the two. The gallery,
  the import, the file commands, the file dialog and the text for an empty folder use this list.
- **A new format** touches `formats.cpp`, `CMakeLists.txt` of rawdecode, `edit_files.cpp` and its own file. Then come a small file for
  `test_damaged_files.cpp`, the lines in `camera_matrices.cpp`, and the two manuals and these notes.
- **Colour filters:** `Info::cfa` has `cfa_size` x `cfa_size` entries. `checkGeometry()` accepts Bayer and X-Trans (8 red, 20 green, 8 blue). Bayer readers call `setBayerPattern()` or write the first four entries.
- **`baseline_exposure`** goes into the profile of the photo as for DNG.
- **`bits.h`** reads bits from either end of the bytes, up to 32 at once, gives zeros behind the end and counts them. **`unpack.h`** has packed samples and words of
  16 bits. ORF, NEF and ARW use them. The lossless JPEG (it skips stuffed bytes) and the files from LibRaw keep their own.

### Raw files: checking readers

The scripts are in `tools/raw_check` and need Python with rawpy, numpy and Pillow. Each explains its options with `--help`.

```
python tools/raw_check/fetch_samples.py build/raw_check/samples --limit 500 DMC-LX100 E-M1MarkII
python tools/raw_check/compare_libraw.py build/raw_check/samples
python tools/raw_check/contact_sheet.py sheet.jpg FILE... --cli build/clients/clients/cli/Release/phausis-cli.exe
python tools/raw_check/damage.py rawdecode_info.exe FILE... --folder build/raw_check/damaged
```

`rawdecode_info` with AddressSanitizer, in an x64 developer prompt in an empty folder below `build`. `clang_rt.asan_dynamic-x86_64.dll` of LLVM has to be beside it:

```
clang-cl /std:c++latest /O2 /MT /EHsc -fsanitize=address -I <rawdecode>/include <all of rawdecode/src except rawdecode_c.cpp> <rawdecode>/examples/rawdecode_info.cpp -o rawdecode_info.exe
```

On 2026-12-24, 119 files of CR2, CR3, NEF, ARW and ORF were compared with LibRaw 0.22.2: 111 are identical, 6 are refused, and 2 differ. In the 1 J5 it is the last
two rows, as before. In the file 6932 of the ILCE-7M4 it is 57,978 samples that are 16383 for us and more than that for LibRaw. All are above the white level
of the camera (15360). The reason: the file is not lossless, but in the older compression of Sony
(32767) with a curve, whose last points go beyond 14 bits. `buildCurve()` in `arw.cpp` stops at 16383, LibRaw does not.
Without the limit the samples are identical, but `clipLevel()` then finds a higher white and the photo looks different, so the limit stays.

## PEF, older ORF and approximate colours (packages A2, A3, A7)

**Approximate colours.** `setListedMatrix()` takes the matrix of the camera from `camera_matrices.cpp`, or else the median of all cameras of its maker, number by
number, and sets `Info::approximate_colours`. From there it is `PhotoInfo::colours_are_approximate`, the profile name "Built-in (approximate)", `approximate_colours` of
`get_photo_info`, and a notice of the editor, once for each camera model and never in place of another notice. `own_profile_is_approximate` is older and means something
else: built from the photo's data. It is true for all formats with an own reader.

- Unknown CR2 cameras with the layout of a DSLR keep the matrix of the 77D, so that they look as before. All of them are marked, also the 77D, 800D and 700D
  themselves, because their matrix was fitted to pictures of the camera and not to a chart. The notice comes only for a photo that uses "Built-in".
- What is needed for the right brightness is never guessed: no black level, white balance or known layout means `Unsupported`.
- The LibRaw releases 0.22.x have no matrix of the EOS R50 V, R6 Mark III, PowerShot V1, Z5 II, Z50 II and ZR. They are from its development version (commit 40c5178e).
  The one of the R6 Mark III is called preliminary there.
- 24 Pentax bodies have the matrix `ColorMatrix2` of a DNG that the same model has written. On the colour chart in sample 2239 (K10D) it is as good as the one of the table (mean error 5.0 against 5.1
  Delta E). The other Pentax bodies, Panasonic, RWL of Leica and Fujifilm are from the table.

**PEF** (`pef.cpp`). The three packings are told by the compression tag. The code table is in the maker note 0x0220. White balances are in 0x0221, 17 temperatures from 2500 to 10000 K,
stored as 53190 minus the temperature, or in older bodies one tag for each light. Newer bodies do not store their crop: `SENSOR_AREAS` has it by the size of the sensor, from
the DNG files of the bodies. An unknown size takes that of the camera's JPEG, centred. A Pixel Shift file shows its first picture. The files name the lens only by a number, so `lens` stays empty.

**ORF** (`orf.cpp` for the container, `orf_samples.cpp` for the samples). Besides the compressed files: words of 16 bits (E-1, E-400, and E-10 in big endian with 10 bits), 12 bits
in turned words of 32 bits (XZ-2, SH-2), 10 samples in 16 bytes (E-300, E-330, high-resolution shots of the E-M5 Mark II), and first all even, then all odd rows (C5060WZ, SP570UZ). The size of the data tells which.
Maker notes "OLYMP" have their parts inside and count positions from the start of the file. The oldest have no presets and no crop, but a matrix. The colour filter is read from the EXIF. `.ori` is an ORF.

Checked on 2026-12-24 against LibRaw 0.22.2, with 29 new CC0 files: samples, size, filters, turn, white balance and black level are identical, except the black level of the PowerShot V1 and R6 Mark III. There LibRaw has
48 and 79, we have 512, and so has the covered edge of the sensor. The K-3 Mark III Monochrome is refused. Of 16 more PEF bodies only the first 400 KB were read: size, crop, levels and white balance are plausible.
26 older files export the same bytes as before.

## RAF without compression (package B1)

`raf.cpp` reads the container of Fujifilm: a header in big endian with the places of the JPEG, of records and of the sensor data. Newer bodies begin the sensor data with a small TIFF.

- **Packing:** words of 16 bits, or 12 and 14 bits packed. The tag 0xF006 tells the order: 1 is words of 32 bits that are turned, with the high bits first, 0 is low bits first.
- **Colour filter:** record 0x130, two bits for each place, or the 6 x 6 table in record 0x131, which is stored backwards.
- **Brightness:** `baseline_exposure` comes from the RawExposureBias (record 0x9650), counted from -0.72, see "Brightness of RAF".
- **White level:** not in the file, so all bits, and `clipLevel()` corrects it. EXIF, turn and preview are those of the JPEG in the file.
- **Refused, each with its own message:** EXR (a second sensor block) and Super CCD (a turned mosaic).

Checked on 2026-12-24 against LibRaw 0.22.2, with CC0 files. Samples, colour filter, size, turn, black level and white balance are identical in all 13:

| Mosaic | Cameras |
|---|---|
| Bayer | X-A1, X-A3, X-A5, X-T100, FinePix X100, GFX 50R |
| X-Trans | X-E1, X-T1, X-T3, X-T5, X20, X70, X-H2S |

Of 37 more files only the start was read. **Not tested with a whole file:** the GFX bodies with 16 bits, and the 12-bit packing of the X-A10, FinePix S1 and SL1000.
The crop for other aspect ratios and the lens data in the file (0xF00B, 0xF00F, 0xF010) are not used.

### Brightness of RAF

`baseline_exposure` is -0.72 minus the RawExposureBias. Before, it was minus the bias, and photos were too bright, with white skies.

**What the bias holds**, from 50 files of 45 models with this record: a fixed value of the body, exactly -1 for DR200 and -2 for DR400 (one file, XF1), and a shift for raised ISO (X70 at 6400: -1.67, X-T10 at 4000: -1.05, X-H1 at 800: -0.30)
or for the ISO below the normal range (X-T30 at 100: +1). The fixed value is -0.72 for most bodies, -0.49 for GFX, -0.58 for X20, X30 and XQ1, and 0 for X-A3, X-A5, X-A7, X-A10, X-T100, X-T200, XF10, X10, XF1, X-S1 and FinePix.

**Measured** with `tools/raw_check/brightness.py`: our export with default settings against the JPEG of the camera, median difference of the middle tones in stops, positive when ours is brighter.

| Photos | Median | Middle half |
|---|---|---|
| 62 photos of other makers with the built-in profile | -0.34 | -0.57 to +0.30 |
| 19 RAF before | +0.80 | +0.36 to +0.86 |
| 19 RAF now | -0.09 | -0.54 to +0.03 |

By maker, Nikon, Canon and most Sony are darker than their JPEG (about -0.4), Pentax and old Olympus brighter (about +0.5).

- **One number for all bodies.** With the fixed value of each body as the normal one, the bodies with 0 would be 0.3 stops too bright instead of 0.55 too dark, but this needs a list of models. The darker side is the safer one.
- **Darkest now:** X70 at ISO 6400 (-1.0), X-A3 with DR200 (-0.9), X-A5, X-T100, X100 and X-H2S (about -0.55). With DR200 the camera also lifts the shadows, which we don't do.
- **Brightest now:** X-Pro1 (+0.5).
- DR400 was only seen in files that do not open, so it follows from the rule and is not measured. The S5 Pro and S200EXR store 0 with it.

## Compressed RAF (packages B3 and B4)

Written from `docs/formats/raf-compressed.md` alone, without seeing another decoder. Lossless and lossy, Bayer and X-Trans, 14 and 16 bits.

| File in `rawdecode/src` | Job |
|---|---|
| `raf_compressed.*` | The header and its checks, the tables, one task for each stripe |
| `raf_stripe.*` | One stripe: order of the places, prediction, choice of the counter |
| `raf_coder.h` | Steps, counters and reading one number |
| `raf_layout.*` | Colour filter, lines and where their places are in the picture |
| `parallel.h` | `forEachInParallel()`. `crx.cpp` keeps its own, because it is derived from LibRaw |

- **Refused:** 12 bits and other colour filters, because no file was there to prove them, and a RAF header that names a compression without its valid header.
- Checked on 2026-12-24 with LibRaw 0.22.2: 11 CC0 files are identical (X-T2, X-T3, X-T5, X-T30 III, X-H2S, X100VI, GFX 50S, GFX50S II, GFX100S; six of them lossy).
- **Time** with reading the file from the cache of Windows, on 32 threads: 26 MP 0.10 s, 40 MP 0.14 s, 102 MP 0.24 to 0.32 s. On 4: 0.20 s for 26 MP, 0.75 s for 102 MP. On 1: 0.5 s and 1.9 s.
- **Damage** with AddressSanitizer and UBSan: 2100 copies of 6 files, no crash, no report, none longer than 10 s. `damage.py` rarely hits the sensor block behind the large JPEG, so
  most of the copies had damage in the header, the tables and the stripes, also long runs of 0 and 255.
- The test files are random bits (`makeCompressedRaf()`), so no encoder is needed. Their checksums come from LibRaw.

## Panasonic RW2 and Leica RWL (packages A1, A5, A6)

### Distortion

Tag 0x0119 has 16 signed words: checksums in 0, 1, 14 and 15, "on" in the lowest four bits of 7, a scale in 5, three terms in 8, 4 and 11, and in 12 the unit,
half of the diagonal of the sensor in pixels. A place at the distance r on the sensor belongs at (r + a r^3 + b r^5 + c r^7) / (1 + scale) in the straight picture.
ExifTool lists the words, but no formula. The formula, its direction and the unit were proved by measuring how far details are from their place in the JPEG of the camera.

- `rw2.cpp` reads the words into `Info::distortion`, `straighten()` in `native_photo.cpp` turns them round for `color::Distortion`. The renderer did not change.
- It comes before the data of Lensfun, and has the zoom of the camera, so the picture has the framing of the JPEG. `fillFrame()` alone shows up to 8 % more, but at the
  wide end of the FZ1000 the corners of that are black, because the lens does not light them. It is used when the zoom of the camera would leave the sensor.
- The checksums are not checked. Values that fold the picture are not used.
- **Measured** on 25 CC0 files with exports of 1500 pixels: bend 3 to more than 20 pixels before for wide lenses, now below 0.3 up to 750 pixels from the middle (0.8 on the FZ1000,
  whose photo has few details there). The zoom differs by at most 0.05 %.
- For the TZ60, TZ80 and TZ96 the polynomial misses the exact value by up to 6 pixels of 4896 in the outermost corner. Calculated, not seen in a photo.
- Image version 15. Edited photos with Lensfun data for a Panasonic lens look slightly different now.

### The files

RawFormat 4 was written after dcraw 9.28, 5, 6 and 8 from `docs/formats/rw2-5-6.md` and `rw2-8.md` alone, without seeing another decoder.

| File in `rawdecode/src` | Job |
|---|---|
| `rw2.cpp` | Container, metadata, presets, choice of the decoder |
| `rw2_blocks.h` | Blocks of 16 bytes, the turned sections of 0x4000 bytes, rows on several threads |
| `rw2_differences.*` | RawFormat 4 and 6. The only files that the option `PHAUSIS_PANASONIC_DIFFERENCE_CODING` leaves out, see `release.md` |
| `rw2_packed.*` | RawFormat 5 |
| `rw2_stripes.*` | RawFormat 8, one task for each stripe |

- **Black:** the tag, plus 15 in format 4 only. The darkest places of the photos fit this. **White:** all bits set, 15 less in format 6, or the listed one of the camera. LinearityLimit is
  not used: the GM1S says 2111, but its photo reaches 3335.
- **Crop:** the borders 0x04 to 0x07. The aspect ratio set in the camera (0x2F to 0x32) is ignored, as for RAF: the JPEG in the file shows the whole area in all 25 headers that have another ratio.
- **Presets:** the file names only the light. 3200, 5200, 5850 and 6600 K for tungsten, daylight, cloudy and shade are medians from 115 headers with the matrices of the cameras.
- **Distortion:** tag 0x0119, see below. No tag for dark corners is known, and compact cameras have no lens name for Lensfun, so their corners stay as dark as the lens makes them.
- **Refused:** format 8 with a curve, with low bits left out or with rows of stripes below each other (high resolution of the S1R II), because no file was there to prove them.
- In formats 4 and 6 the covered edge on the right can hold any numbers in good files. Only numbers in the picture that are too large mean damage.

Checked on 2026-12-24 against LibRaw 0.22.2: samples, size, colour filter, turn, black level and white balance are identical in all 26 CC0 files.

| RawFormat | Cameras |
|---|---|
| 4 | FZ28, FZ70, FZ1000, G3, G80, G100, GF1, GH2, GM1S, GX9, LX3, LX7, LX100; Leica D-Lux 5, V-Lux 4 |
| 5 | G9 (12 bits, high resolution), GH5S (14) |
| 6 | GH5 II (12 bits), S5 (14) |
| 8 | S9 (12 bits), S5 II (14), GH6 and G9 II (16) |

Of about 100 more models only the start of a file was read. All use these formats and have a matrix, except the DC-FZ45, which gets approximate colours.

- **Time** for opening and decoding on 32 threads: 20 MP of format 4 25 to 33 ms, format 5 19 to 30 ms, 24 MP of format 6 44 ms, 24 MP of format 8 64 to 80 ms.
- **Brightness** against the JPEG of the camera (`brightness.py`): 15 photos of format 4 median +0.32 stops (-0.66 to +0.76), 10 of the newer formats -0.15 (-1.08 for the GH5 II to +0.80 for the S9).
- **Damage** with AddressSanitizer and UBSan: 800 copies of 4 files and 2000 of the small test files of all four formats, no crash, no report.
- The test files are random bits (`makeRw2()`). Their checksums come from LibRaw.

## X-Trans: description of the mosaic (package X1)

- `color::MosaicInfo` has `PATTERN_XTRANS` and the 6 x 6 table of the active area. `color/mosaic.h` has `colourAt(mosaic, x, y)` for all code on the processor, and `cellSide()`: 2 or 3.
- The cells of the analysis, the dust search and the noise patches use them. The fringe measurement gives no result for X-Trans, so Lensfun is used.
- **A block of 3 x 3 has 5 green, 2 red and 2 blue samples only when it is aligned to the table.** Crops are not, so `sensor_cells.cpp` counts the samples of each colour. Highlights need the same care.

Bayer is unchanged: old and new cells and dust sources are equal for the four patterns, and 26 older files export the same bytes.

## X-Trans: prototype of the demosaic (package X2)

`tools/xtrans/prototype.py` is our own method and the model for the kernel. `compare_photo.py` puts it beside LibRaw and the camera's JPEG, `compare_simulated.py` measures it.

1. **Green on the row and on the column** of each red and blue place. Between two greens: 0.75 of their mean pair minus 0.25 of the next pair. Beside only one green: that one and the one behind the place, 3 to 1, and a third of the change of the own colour.
2. **Direction:** the mean change between samples of the same colour, 1 to 3 pixels apart, in a window of 9 x 5 along the row and along the column. Both greens are mixed by the squares, none is chosen.
3. **Colour:** red minus green and blue minus green are the weighted mean of the known ones in 5 x 5. Near places, places along the edge and places with a similar green count more.
4. **Green again:** sample minus this colour difference, 60 % of it, then step 3 once more.

**Stay away from**, because of patents: comparing touching green pixels in four directions and taking the best one, Markesteijn's method, neural networks, making a Bayer mosaic first.
No source of another X-Trans demosaic was read for this one. This is not the opinion of a lawyer.

**Numbers:** 16 Bayer photos at half size, where all colours are known, sampled as X-Trans. PSNR in dB of the square roots, false colour in thousandths:

| | Ours: all | Green | Brightness | False colour, mean / worst 1 % | LibRaw, 3 passes: all | Green | Brightness | False colour |
|---|---|---|---|---|---|---|---|---|
| Without added noise | 40.66 | 43.51 | 44.28 | 7.6 / 32 | 39.85 | 42.61 | 43.47 | 8.0 / 34 |
| Two stops darker, noise as at ISO 800 | 39.08 | 40.19 | 40.41 | 6.5 / 22 | 38.41 | 39.61 | 40.57 | 7.4 / 25 |
| Two stops darker, noise as at ISO 6400 | 30.71 | 31.42 | 31.60 | 15.2 / 51 | 30.50 | 31.19 | 32.32 | 17.4 / 57 |

Without added noise ours is better in 14 of the 16, by up to 1.7 dB (D5600 and D850, foliage). LibRaw is better on water (X-A3, by 1.4 dB) and D750 (by 0.3 dB).

**By eye at 200 %**, on the X-T1, X-T3, X-T5, X-H2S, X-E1 and X70:

- Branches, twigs, text, roof tiles and diagonal edges are as sharp as with LibRaw. There are no zipper edges, and fewer coloured dots in branches.
- Noise at ISO 6400 is finer and has no maze, where LibRaw shows short lines in two directions. Its brightness is noisier than LibRaw's (0.7 dB in the numbers).
- **A very fine lattice (X-T1) has purple and green false colour**, less than LibRaw, but the JPEG of the camera has none.
- Edges of clipped areas are pink. That is the highlight repair (X4).
- Coloured edges on the X-T3 and X-T5 are fringes of the lens, equal in both.
- There was no sample with hair, and only soft fabric.

**Verdict: good enough to build the kernel.** Markesteijn's method is not needed as a second stage.

**Cost, estimated and not measured:** about 150 reads of local memory for each pixel against 51 of the Bayer kernel, so three times as much: about 20 ms for 26 MP and 30 ms for 40 MP on a GTX 1080 (Bayer 6.2 ms for 24 MP).
That needs step 2 in two parts, first along the line, then across. The tile is 32 x 32 with 8 pixels around the 16 x 16, so 14 bytes for each place stay below 16 KB.

**For the kernel (X3):**

- The table goes in as three `uint`, shifted by the origin of the tile (`calculateTile()` in `detail.cpp`).
- Outside of the picture the mosaic goes on with the nearest place that is a multiple of 6 away. A mirror, as for Bayer, gives wrong colours.
- Input is white-balanced. The constant of the direction is for black 0 and white 1. The noise of green comes with `DemosaicSettings` since image version 25.
- `checkSensor()` has to accept the pattern, and the hot-pixel limit of `detail_repair` has to be off.
- DNG files with X-Trans are refused in `dng_photo.cpp`.

## X-Trans: kernel, highlights and first photos (packages X3, X4 and X5)

Image version 14. Bayer photos did not change: all 244 reference images are identical, and 13 exports of nine makes and formats have the same bytes.

- **`demosaic_xtrans.cl`** is the prototype with 32-bit numbers in groups of 16 x 16, 14.4 KB of local memory. `RGBLinearize::demosaic()` chooses it by the pattern.
  The weights of step 2 depend only on the place in the pattern, so each group calculates them once for its 36 places.
- **Against the prototype:** parts of 1201 x 900 pixels of the X-T1, X-T3, X-T5 and X-E1, borders included, differ by at most 0.02 of 65535.
- **The table** starts at the first pixel of the image that the kernel gets. `color::startingAt()` moves it for the tiles of the detail work.
- **Outside of the photo** `repeated()` (`inside()` in `highlights.cl`) goes on in steps of 6. Each kernel file has its own copy, as with `mirror()`.
- **No hot-pixel limit:** `detail_part_of_xtrans` takes the place of `detail_repair`, and `Highlights::repair()` gets the limit 0.
- **Highlights:** `highlight_colours_xtrans` takes the mean of each colour in blocks of 3 x 3, so they need not be aligned to the table. `highlight_repair` is shared and looks up the colour.
- **Private arrays with a variable index made the kernel twice as slow** on the GTX 1080 (80 instead of 37 ms). Vectors and written-out rows avoid them.

Measured on a GTX 1080, with other programs running:

| | 26 MP (X-H2S) | 40 MP (X-T5) | 24 MP Bayer |
|---|---|---|---|
| Demosaic alone | 37 ms | 57 ms | 5.4 ms |
| Loading with highlights | 90 ms | 135 ms | |
| All detail work | 540 ms | 720 ms | |

This is about twice the estimate of the prototype.

**Looked at beside the JPEGs of 13 cameras** (X-E1, X-T1, X-T3, X-T5, X20, X70, X-H2S, X-T10, X-T30, X100VI, XQ1, X-Pro1, X-H1): framing, turn and white balance are right.
Noise at ISO 4000 (X-T10) and 6400 (X70) is fine grain without maze or worms. No sample had more than ISO 6400. The highlight repair takes the purple edge off a dark clock hand in front of a lamp and adds none.

Worse than the JPEG of the camera:

- Twigs in front of a bright sky keep blue and purple fringes of the lens (X-H1). The fringes are not measured for X-Trans, and the numbers in the file are not used.
- Very saturated blue becomes violet, and orange glass that is clipped becomes pink or white (X-T10). There is no camera look for Fujifilm yet.

`damage.py` with AddressSanitizer: 900 copies of the XQ1, X-T10 and X-T3 without a failure. 60 damaged files went through the whole export without a crash.

## JPEGs without a raw file (package C17)

They are photos that can be viewed, rated, moved, renamed and recycled, but have no edits (`Document::isOnlyShown()`, `PhotoInfo::is_finished`).

| File | Content |
|---|---|
| `rawio/src/jpeg_photo.*`, `icc_reader.*` | Metadata and picture of a JPEG. Colours of a profile with matrix and curves, or of the Adobe RGB mark in the EXIF, become sRGB |
| `core/jpeg_pairs.h` | `RawNames`: which JPEGs belong to a raw file. `checkLoneJpeg()` |
| `core/src/jpeg_preview.*` | `render_preview` without the renderer |
| `desktop/app/jpeg_pictures.*`, `gpu/photo_texture.*` | The large view |
| `dev/jpeg_checks.cpp` | The simulated checks, the last part of `--check-gallery` |

- Only names decide, without case: a raw file of any kind beside the JPEG, or around a folder "JPEG" or "jpg", owns it, also when Phausis cannot
  read that raw file or the pair is doubtful for tidying. In a folder "Export" this holds only while it is listed as a subfolder.
- Not shown, and counted, are JPEGs whose raw file is not in the gallery, and those that the filter "File type" leaves out.
- Stars and flags are in `NAME.JPG.phausis.json` with an empty history. A JPEG with such a file is never tidied or moved with a raw file that
  appears later, because its own file makes the pair doubtful.
- A JPEG never gets a name or folder where it would belong to a raw file (AlreadyExists).
- Commands that edit answer Unsupported. In a group these photos fail and the others are changed. `list_photos`, `find_photos` and `get_photo_info` have
  `kind` and `editable`.
- The large view decodes twice: first just large enough for the window, then everything. The whole photo with its smaller levels is one texture, copied in
  strips of 32 MB, so zooming and moving asks for nothing. The texture stays until another photo is shown. More than 120 MP or the largest side of
  the chip is reduced, and is then not sharp at 100 %.
- Measured with 45 MP: 242 ms from Enter to the finished picture, no step of the window above 6 ms.
- Profiles with tables (most of CMYK) are ignored: CMYK is converted without a profile. Everything is shown as sRGB, as for raw photos.

## Linear and radial gradients (package C24)

The plan with the decisions, the measurements and what differs from it is [local-adjustments-plan.md](local-adjustments-plan.md). In short: the settings of all gradients
are added to the global ones for each pixel, then the picture is calculated once. A photo without gradients runs the same kernels as before.

| Part | Content |
|---|---|
| `model/edit.h` | `LocalAdjustment`: a `LinearShape` or `RadialShape` and five settings. At most 16. Positions are shares of the sensor after the correction of the distortion |
| `core/local_adjustments.h` | Adding, changing, removing, ending a drag, and the way between the sensor and the upright image |
| `CVLight/src/kernels/local_steps.h` | The sum for each pixel, with `native_log2()` and `native_exp2()`, because the tables of clspv for `log2()` made exports slow |
| `logic/gradient_tool.h` | The tool: draw, handles, cancel, and `marks()`, which says what to draw |
| `logic/photo_on_canvas.h` | Between the canvas and the photo, shared with the tool for spots |
| `app/gradient_element.h`, `app/drawn_element.h` | Draws the lines; the base class of the elements that draw a mesh of their own |
| `dev/gradient_checks.cpp`, `dev/touch_tour.cpp` | `--check-gradients <photo>`, also part of `--check`; the tour for fingers |

- An edit file with a gradient anywhere in its history has format version 2, which beta 4 opens without changing it. All others stay at version 1.
- The sliders of a gradient have names such as `local.exposure` and go through the same code as the others, with a `SliderTarget`.
- Ending a drag changes only its own gradient. When gradients were removed meanwhile, the drag is cancelled.
- Copying settings leaves gradients out unless they are chosen, and presets refuse them.

## Dust and small spots (package C18)

**Place in the renderer: the finished full-size picture of the camera's colours, after noise reduction, sharpening and highlight repair, and before
everything else.** The other places were ruled out for these reasons:

| Question | Answer |
|---|---|
| Noise reduction | Runs once for the whole photo and its result is kept. Spots are repaired in that result, so moving one repeats nothing. In the raw data every move would repeat it |
| Smaller images made by halving | Made after the repair, so a small preview, a thumbnail and an export show the same repair. Only the changed area is halved again |
| Base image for highlights and shadows | Made after the repair, otherwise a dark dust spot would leave a bright shine around the repaired place |
| Lens correction, crop, turn | Come later and move the repaired pixels like all others. Spots are circles on the sensor, also with a strong correction of the lens |
| Exports in strips | All strips read the same repaired picture, so there is no seam |
| Colours | Linear colours of the camera, so exposure, white balance and curve do not change where the program finds a source |

**Method** (`CVLight/retouch.h`, `retouch.cl`): the repaired place is the source plus a smooth correction. The difference between both rings around the
circles is averaged in 64 directions, in the square root of the light, and continued into the circle as a harmonic polynomial of the second degree
(level, slope, saddle). This is a smooth solution of the equation in "Poisson Image Editing" (Pérez, Gangnet, Blake 2003) without iterations. Directions
that do not fit, such as one with an edge, count less. The soft border lies outside of the circle: a quarter of the radius, 1.5 to 24 pixels.

**Search** (`source_search.cpp`): on the processor, in the raw samples within six radii (48 to 600 pixels), first in cells, then the best six in steps of two
pixels. It compares the rings, and what counts against a place is another brightness, something in its middle such as more dust, another amount of detail
and a little the distance. Other spots are left out. The result is stored in the edit, so an edit always gives the same picture.

**Order and undoing:** `planSpots()` puts touching spots into groups and repairs a spot later when its source touches another one. Each group keeps the pixels
it replaced (`NapalmGpu::repairSpots()`), so a move puts them back exactly and repairs only that group. Without spots nothing runs.

| Part | Content |
|---|---|
| `model/edit.h` | `Spot`: centre, radius as a share of the sensor's width (0.0005 to 0.03), source, `own_source`. At most 100. Missing in older files, which means none |
| `core/spots.h` | Adding, changing, removing, and ending a drag, which finds the source again unless the user chose it |
| `core/src/spot_commands.cpp` | `list_spots`, `add_spot`, `change_spot`, `remove_spot`. The revision is optional, because on the command line each call is a program of its own |
| `logic/spot_tool.h` | The tool: press, move, release, cancel, wheel, and `marks()`, which says what to draw |
| `app/spot_element.h` | Draws the circles |
| `dev/spot_checks.cpp` | Checks, part of `--check`; `--measure-spots` measures |

- Window: Q or the third button. A click repairs, dragging moves the circle, its edge or the wheel changes the size, the circle of the source can be dragged
  too. H hides the circles, Delete removes the selected one and never the photo. The wheel beside the circles zooms. Wheel steps within 0.4 s are one step
  of the history. The settings stay visible, so more contrast can help to see dust.
- `commitSpot()` changes only its own spot in the list the photo has then, so a drag that starts while the last one still ends loses nothing.
- Copying settings leaves spots out unless they are chosen. They replace those of the target, every source is found again there, also those the user chose,
  and between different cameras they are skipped. Presets refuse them.
- Before and after and the comparison show the photo without spots on the left. Both sides share one detail result.

| 24 MP, GTX 1080, window 1600 x 900, median | 1 spot | 50 spots |
|---|---|---|
| Click until the repaired picture | 7 ms | 8 ms |
| The same with highlights and shadows | 13 ms | 14 ms |
| Dragging, until the finished frame | 5 ms | 4 ms |
| The same with highlights and shadows | 9 ms | 9 ms |
| 49 spots at once | | 27 ms |
| Export on the command line with program start (0.95 s without spots) | | 0.98 s |

Weak spots: a large circle over a mixture of very bright and dark detail, such as branches before the sky, shows repeated or blurred parts. A straight edge
can get a small step. Then the source must be moved by hand. A spot repairs only one circle, long hairs need several.

**An automatic search for dust** could use the same parts: look for round places that are 2 to 40 % darker than their ring in the square root of the raw
samples, at several sizes, only where the ring is smooth. Dust stays at the same place of the sensor, so places found in several photos of one camera and
day are sure, and it is stronger at small apertures, which is in the photo's data. The result would be a list of suggestions for `add_spot`, shown as circles
to accept. The same small-aperture photos could make a dust map of the camera.

## Colours of the screen (package C21, M1 and M2)

The window converts everything it draws, photo and interface, from sRGB to the colours of its screen. The plan with the reasons is
[colour-output-plan.md](colour-output-plan.md).

| Part | Task |
|---|---|
| `logic/screen_matrix.h` | From what is known about the screen and the user's choice to a matrix, or to none. No window, no GPU |
| `system/screen_colours.h` | What the system says about the screen of the window. One file for each system; Linux answers nothing, so sRGB |
| `app/screen_colour_tasks.h` | Reads again after events, keeps the choice for each screen in the settings file (`screen_colours`), the dialog |
| `shaders/to_screen.glsl` | The conversion, used by all four fragment shaders |
| `dev/screen_colour_checks.cpp` | Checks and times |

- Windows is asked with `DisplayConfigGetDeviceInfo` whether it manages colours. Then nothing is converted, whatever the user chose.
- The button is beside the one for the language, below the gallery: both are settings of the whole program, and there is no dialog for settings yet.
- Rows of the matrix add up to 1 and the shader leaves equal channels alone, so greys keep their numbers.
- Pictures drawn without a screen are never converted, except in the check below.
- Layers with transparency are mixed after the conversion, so mixed colours differ a little from a conversion after the mixing: at most 10 of 255
  behind a dialog.
- Colours with alpha 0 are added to the picture (histogram). They are converted without the division by alpha.

`phausis_dev.exe --screen-primaries rx,ry,gx,gy,bx,by,wx,wy --check-screen-colours <folder> <photos>` draws with the conversion for these primaries,
compares every pixel with the calculated number and writes the pictures. It also prints what this computer says about its screen. Use copies of photos.

| GTX 1080, one frame, median | Without | With |
|---|---|---|
| 2560 x 1440 | 0.61 ms | 0.63 ms |
| 3840 x 2160 | 1.06 ms | 1.10 ms |

Never tried on a real screen: HDR or Auto Color Management on, a second monitor, an assigned profile.

## Small leftovers

- After a folder opens, the cells of the gallery show the old one until the next frame. A click that came in the same moment used a photo that was gone, which
  could crash. `Application::clickPhoto()` and `clickStar()` ask `Gallery::positionOf()` first, which gives -1 for every number that does not exist.
- `--screenshots` works with one photo and with none. `--check-gallery` needs at least one raw photo and says so. `Script::middleOf()` writes a line
  when its element is missing, instead of crashing.
- Upright photos on the cable still lie on their side. The camera can only send a file from its start, and leaving it early takes 0.41 s (camera test of
  2026-12-23: after 512 KB, 2 MB, and with a cancel), against 0.01 s for the thumbnail. The properties of a file have no orientation either.

Thumbnails out of sight (`app/idle_thumbnails.h`, `ThumbnailLoader::prepare()`):

- After 2 s without any event the gallery makes the missing thumbnails of the shown photos, one at a time on one thread with low priority, only for the
  cache on the disk. The window hears nothing about them, so nothing is drawn. Each photo is asked for once, also a broken one.
- Any event stops it before the next photo, also a dialog, a job, the editor and a window that is minimised or covered. The rest goes on after the next 2 s.
- It only runs when the system says that there is no battery or that the cable is in, and not while Windows saves energy. This is asked again every 10 s, but only while there is work left.
- Edited photos are left out, because they need the graphics chip and a render cannot be stopped. So are "All photos" and everything after the first 5,000
  photos of a folder, because the cache has room for 512 MB.
- `--check-scrolling --prepared` waits for them first. `--hide-window` hides the window of a measurement.

600 photos (24 MP, CR2) with an empty cache, 1600 x 900, hidden window: 8 to 10 s of one core, 15 ms and 1 MB of reading for each photo, no frame. After that
no processor time and no frame. Visible cells that are empty while scrolling fast the first time:

| | Without | With |
|---|---|---|
| All cores of the development computer | 0 % | 0 % |
| The program limited to one core | 78 % | 0 % |

Not tried: a computer with a battery, a slow or a network disk.

## User manual

`manual/en.html`, `manual/hu.html` and one `style.css`, without scripts and without anything from the internet. The build and the release copy the folder beside
the program. F1 and the button with the question mark open the page in the language of the window, or the English one, in the browser (`Application::openManual()`).

- The test `Manual.HasEveryKeyOnce` compares the tables of keys with `ACTIONS`: `data-actions` of a row names the actions, and its `<kbd>` are their keys.
- After a change of the window, build `phausis_dev` and make the pictures of both languages again, without a visible window, in about a minute:

      python tools/manual_pictures.py <folder with the photos>

  The photos are the CC0 files in the credits at the end of the pages (`data-photo` is the folder and name in the pictures). Missing ones are downloaded, together
  374 MB. They stand in `\Photos` and `\Fotók` of the drive while it runs, because paths are visible in the window, also those behind a `subst` drive.
  On Linux it needs `bwrap` and a display such as Xvfb. `MANUAL_LANGUAGE=en` makes only one language. It starts the program a second time with the touch layout for the pictures of a tablet.
- `dev/manual_pictures.cpp` says what is on each picture. The numbers are in the pages, in percent of the picture: check them when buttons have moved.
- The lists of cameras were checked with the program on 2026-12-24: the headers of 77 CC0 files of other CR2, ARW and ORF cameras, and five of them completely
  (EOS 6D, 80D, 1100D, ILCE-6000, E-M10). The CR2 cameras were done again later that day, see "More Canon cameras with CR2".

## Log, crash files and problem report

Decided by the owner: spdlog. It is used through its headers with `std::format`, so the programs need neither spdlog.dll nor fmt.dll. Only
`clients/log/src/log.cpp` includes it, everything else uses `log/log.h`.

**Log.** `%LOCALAPPDATA%\Phausis\logs\date_time_program_process.log`, one file for each start, the last 10 of each program. After 1 MB the older half moves
to `.1.log`, and the new half starts with the data of the computer again. Every line goes to the system at once, so there is no timer and no thread, and a
crash loses nothing. For that reason nothing may be logged for each frame or each step of a slider.
- Paths are written with `logging::quoted()` and folders with `quotedFolder()`. The problem report finds the end of a path by the quotes, and by the separator
  that the last name is a folder.
- The functions for messages to the user (`couldNotOpen()` and so on) log the technical reason, so a new message needs no second call.
- `common::WorkLog` writes all jobs of a workspace: number of files, failures, duration.
- Not in the log: positions, serial numbers, contents of edits.

**Crash.** The crashed program starts itself once more with `--write-crash-file`, and this healthy process writes the dump. The command line is made at the start.
When that fails, the crashed process writes the dump itself. Dumps have the stacks of all threads, usually 50 KB, and about 1 MB after a stack overflow. The last 5 are kept.
A program that Windows ends at once (`__fastfail`, a damaged heap) leaves no dump.

**Unexpected end.** A normal end writes a last line. A log of the window without it, that no process has open, means a crash, a power cut or the Task
Manager. The next window tells it once and adds a line to that log. Logging off counts as a normal end (`WM_ENDSESSION`). For the command line and MCP only
crashes count, because it is usual to stop them.

**Problem report.** `common::writeProblemReport()`, used by the window and by `phausis-cli problem_report`. It is not an MCP tool: the tools are the commands of
the core, and the report has data of the computer that the user should give away, not an AI program. `PrivateNames` replaces every absolute folder, also unknown ones,
with `<photos1>` and so on, and the names of the user and the computer. Dumps and an added photo go in as they are.

**Backup.** `common::writeBackup()`, `readBackup()` and `restoreBackup()`, used by the window (`BackupTasks`) and by `phausis-cli back_up` and
`restore_backup`, not by MCP. The ZIP has `manifest.json` (`format_version` 1), `edits/`, `presets/`, `looks/`, `imported.db` and `settings.json`. A new kind of
content needs a higher `format_version`, because unknown names are refused. A backup is read back after writing. `readBackup()` checks all of it in memory before
`restoreBackup()` writes the first file, and that only adds. An edit of the folder `edits` has the hash of the whole path of its photo in its name, so it is
found only where the photos have the same path. The tables in `imported.db` must be exactly those of `LAYOUT`, so whoever changes that must
still accept the old one from backups. `phausis_dev --check-backup FOLDER` presses the buttons.

`phausis_dev --crash read|throw|worker|stack|abort|kill` crashes on purpose, and `--check-report` with the same data folder then checks the notice and writes a
report into `desktop` of the data folder.

## Large view of the gallery (packages G2a to G2d)

**Stored previews**, measured on 2026-12-28 with `--measure-previews build/db/raw`, two photos per camera, files already in the memory of Windows:

| Camera | Largest preview | Read and decode |
|---|---|---|
| Canon EOS 700D | 5184 x 3456 | 97 to 118 ms |
| E-M10 Mark II, E-M1 Mark II | 3200 x 2400 | 35 to 57 ms |
| ILCE-6300, 7M2, 7M3, 7M4 | 1616 x 1080, or 1920 x 1080 for 16:9 | 8 to 15 ms |

So the previews of these Sony cameras are too small for a 4K screen and for 100 %. Changing Adobe RGB to sRGB takes about as long as decoding.

- `app/large_view.*` is the view, `app/preview_pictures.*` reads the previews on a thread of their drive and puts them into textures there. Only the shown photo and,
  after it was drawn, the next one in the direction of travel are kept. Nothing is read ahead while `system::hasSpareMemory()` is false.
- `app/filmstrip.*` has elements only for the photos in sight. A photo keeps its element while it moves, so a step changes the content of one and the place of
  the others. The sizes are in `gallery.rcss`, the code measures them. The view asks for the thumbnails: first those of the shown photo and its neighbours, then
  the others from the middle outwards, and takes the ones that the grid still has. A click counts by its place, because the elements move under the pointer.
- The bar has equal sides, so the marks and the counter stay in the middle under the shown photo of the filmstrip. A narrow window leaves out the
  date and the folder and cuts the camera and the lens, and the tip has everything. Until the file is read, after `PhotoData::PAUSE`, only the date is there.
- `#large-top` moves the window and holds the way back. The buttons of the window appear there while the mouse is over it: on Windows `TitleBar::isHovered()` tells
  that, because the system takes the mouse there. The way back is not at the right, where a double click would also close the program.
- `app/rendered_photo.*` gets pictures from the renderer: of an edited photo, of one without a preview, and at 100 % when the preview has clearly fewer pixels
  than the photo (`PreviewPictures::Stored::isFullSize()`), as with Sony. Until then the thumbnail or the preview is there, enlarged, with a sign. It loads the edits
  through `Workspace::submit()`. The whole photo and the visible part are two sides of `PictureDisplay`, so the whole one fills the gaps while the photo moves.
- Nothing is rendered while a key repeats (`holdKey()`), because a calculation cannot be stopped. Rendered photos are not read ahead yet.
- The view has its own `View`, so the wheel, dragging and the animation work as in the editor. The place stays for the next photo.
- Nothing is rendered during the zoom animation either, only when it has arrived. A kept zoom that would show the next photo smaller than at fit shows it at fit.
- Undoing or repeating an edit in this view shows the thumbnail for a moment, until the new version is rendered. The old picture is not kept for that time.
- `RestingPhoto` does not count while the view is open. Otherwise the renderer would load the photo again after each pause.
- "Next photo after a mark" shows no notice, unlike planned: the filmstrip shows the photo that was left, with its mark, right beside the middle.
- `Gallery::holdOrder()` keeps the order while the view is open, `releaseOrder()` makes it again. New photos in the folder appear only then.
- `Shared::chosenPhotos()` gives only the shown photo while the view is open, whatever is selected. Only a new folder is blocked (`ActionInfo::in_large = false`) and says so.
- When the shown photo leaves the disk, the next one becomes the only selected one, or the one before at the end. The view closes with the last.
- A renamed photo keeps its place and its picture while the file is read again under the new name. Undo looks for the old and the new name (`showChanged()`).
- After a new name `GalleryPhoto::look` is empty until it is needed. An edit that comes meanwhile still makes a new version, so `refresh()` has to know about it.
- The menu opens on the photo, not on the filmstrip, because it is always about the shown photo. `dev/large_file_checks.cpp` puts four small files into the recycle bin.
- `PictureDisplay` chooses only descriptor sets that no side is showing. Otherwise a few photos in the large view would take the one of the small map in the editor.
- Thumbnails in Adobe RGB are converted too, so the key of stored previews in the photo cache has changed: thumbnails of unedited photos are made once more.
  Those of a camera on the cable or a card before the import are not converted, because their colours are not known there.

## Black and white levels (package K1)

Image version 16, and 17 with the white level for each camera. `color/levels.h` has everything about levels, for the kernels and for the processor.

- **Black:** `LinearizationInfo` has the mean as `black_level` and in `black_offsets` what each place is above it: a repeating pattern, a list for the columns and one for
  the rows. `setBlack()` makes both. The kernels in `linearize.cl` take the offset away before they cut anything. Behind them there is one black.
- **`rawdecode::Info::black`** belongs to the places of `cfa`. Makers store red, green beside red, green beside blue, blue: `setBayerBlack()` puts them in place. The dark border
  of the EOS R, R100 and M50 confirms this order, always with RGGB. For other patterns it is the order that LibRaw uses. The 36 values of X-Trans were equal in all 23 files, so where they begin is not confirmed.
- **Scale:** one for all channels, up to the white level minus the largest offset, so a clipped sample of every channel is white.
- **White:** the smaller of the white level and `clipLevel()`, with and without highlight repair. The noise profile is converted to it.
- **`clipLevel()`** goes down from the highest value until it finds a narrow peak with more than 0.01 % of the pixels. Up to 0.01 % may lie above, these are hot pixels. Without a
  peak the white level stays. It takes 3 ms for 24 MP.
- **`SampleReader`** gives the same values on the processor: analysis, fringe measurement and look fitter use it. DNG files with finished colours have no measured clip level.

Changed pictures, in steps of 255, without a look:

| Photos | Change |
|---|---|
| Four equal blacks, white level reached: Canon CR2, Sony, X-T5, S5 | None. All 244 reference images are identical |
| Blacks that differ by 1 or 2 (EOS R, R50, M50, E-M1X, X100, K-5, K-r, GH5S) | Dark areas by up to 1.6 on average, up to 4 at +2 EV |
| Clips a little below the white level (Nikon D750, K-70) | 0.05 to 0.2 brighter |
| E-M5, clips at 3794 of 4095 | 0.11 EV brighter |
| Hot pixels above the clip level (6 photos of the 77D and one of the TZ100, of 533) | Only in blown areas with highlight repair |

Known limit: more hot pixels than 0.01 % are taken for clipped ones.

### White level for each camera

- `rawdecode/src/clip_levels.cpp` has the cameras that clip below the white level of their files: Canon 30D and 50D, Nikon D1H, D40, D200 and D700,
  Fujifilm X70, Olympus E-M5. Our own measurements, so it is not a part of `camera_matrices.cpp`, which is from LibRaw. The white level of
  the file tells the kind of raw file. `Info::white` is already the listed value, so everything behind it, also the noise figures, follows it.
- Each of them was seen in one or two files at one ISO. Whether another ISO clips lower or higher is not known, except for the 77D: it clips at
  the end of the range from ISO 100 to 6400. Two were measured but are not listed: the Panasonic
  GM1S (3311 of 4095, at ISO 100, below its lowest normal ISO) and the Canon M3 (14219 of 16383, at ISO 5000, between two full steps). Their
  other ISOs probably clip elsewhere, and a wrong number would make every photo of the camera too bright.
- Differences up to 0.5 % (0.01 EV) are not listed: D3400, D5600, D750, 1 J5, K-70, 645Z, FZ28, GF1, GH2.
- `clipLevel()` counts each place of the 2 x 2 mosaic alone, for X-Trans each colour. Green of the D700 clips 5 % below red and blue, its two
  greens each spread over 1 %, so there no peak is found. The list still makes its blown areas white.
- A clipped peak needs 10 times more pixels for each value than just below it, before it was 25 times. Noisy photos have many bright pixels below the peak.
- A listed white level of a Nikon with 14 bits was also used for its files with 12 bits (D600). It now follows the bits.
- `RendererOptions::log` tells when a photo clips more than 0.5 % below S.
- Files that clip above their white level (Canon, Sony): the white level of the file is the scale, blown areas or not.

## Exposure, black and zero (package K3)

The rules and their reasons are in [colour-correctness-plan.md](colour-correctness-plan.md), K3. Where to find them:

- `render_setup.cpp`: `blown` from the exposure and the limited baseline exposure (`roomAsShot()`), and from it the factor, the headroom and the
  whites for `clipToWhite()` in `whiteSetup()`.
- `colour_steps.h`: `photoColour()` is the only way to read the photo image: it takes the stored black off and makes blown shares neutral.
  `withoutBlack()`, `exposed()` and `exposedGrey()` are the exposure and the black. The tone kernels know no exposure any more.
- `highlights.cl`: `highlight_mark` writes the alpha of the photo image after the demosaic and after the detail work, only with repaired
  highlights and near clipped pixels, which `highlight_clipped` finds once for each photo. For the sharpening slider the alpha is in `Kept::colours`. Without the repair `clipToWhite()` cuts each channel at white, which is right only
  while white is the white of the picture. Where the exposure has made it darker, cut colours fade to white instead (`camera_white[3]` below 0, in full from 1 EV
  down). A channel that the sensor has clipped counts at least as bright as the mean of the other two. At 0 EV and above nothing changes.
- Everything that reads or writes the photo image gets its black: the demosaic (`DemosaicSettings::output_black`), `Detail::finish()` and
  `sharpen()`, `LightBase`, `Retouch`, and `NapalmGpu::read()` for the white balance picker.
- `whitesGain()` in `tone_steps.h`: how far Whites above 0 reaches. `lightNumbers()` gives it the level of blown areas after the black, and the kernel
  adds the contrast.
- Images for `loadDemosaiced()` in tests need 65535 as the last channel, 0 would mean blown.

What changes in pictures: nothing visible at exposure 0. Pushed photos without a camera look keep their shadows (a black of 0.5 % was 4 %
at +3 EV). Below 0 they get darker in the bright tones, as they already did with a camera look, and blown areas turn grey where highlight
repair is off or has nothing left. Dark noise is neither lifted nor tinted.

## Headings for days (package G3)

- `logic/photo_days.*` divides the order of the gallery into days and writes the title. `Gallery::days()` is empty when the order is not by time, and until the
  list has ended and all capture times are known. After that the headings stay when more photos arrive.
- Each day is a `GridBlock` in `GridSections`: a `Grid` and the height of its heading. `app/day_headings.*` has elements only for the headings in sight.
- A photo without a capture time has the time of its file, as in the sorting. That is UTC, so near midnight it can be in the day beside it.
- A short day leaves its row half empty, so fewer photos fit into the window. `GalleryView::assign()` keeps spare cells for full rows, otherwise scrolling over days
  of different length would make and remove elements all the time. Checks that need a certain photo in sight sort by name or use the smallest cells.
- The first photo of a day that was clicked becomes the current one. Ctrl and a click add the day.

`--measure-catalogue <photo folder>`, 9,815 photos, everything known, three runs of each version in turn on a computer that other work used too:

| | Before | With headings |
|---|---|---|
| Scrolling, 99 % of the frames | 13.6 to 16.6 ms | 13.3 to 16.8 ms |
| Scrolling, longest | 16.6 to 34.8 ms | 16.6 to 34.3 ms |
| Longest frame while a list arrives | 33 to 50 ms | 33 to 50 ms |

## Stars in XMP files (package G6)

| File | Job |
|---|---|
| `core/src/xmp_rating.*` | `readXmpRating()`: the property `xmp:Rating` from the text of a file |
| `core/src/xmp_marks.*` | `XmpMarks`: which file belongs to a photo, and the report about one that cannot be read |
| `EditFiles` | `listPhotos()` and `load()` ask it only when the photo has no readable small file of Phausis, so every client gets the same mark |

- Expat reads the files. It is a library of its own in `vcpkg.json` now, but was part of the program before, because the XMP toolkit uses it. The toolkit has to be started and stopped
  for the whole process, which `rawio` does for the DNG SDK, and builds a tree of everything. An own reader would need namespaces, entities, UTF-16 and a check of the whole file.
- A file with a DTD is refused, so no entities can be declared. More than 16 MB are not read. The whole file must be well-formed, also behind the rating, because another program may
  just be writing it. Only `rdf:Description` directly in `rdf:RDF` counts: deeper ones can be about pictures the photo was made from.
- `IMG_1.CR2.xmp` counts before `IMG_1.xmp`. When it has no valid rating, the other one is asked. A rating of 0 is valid.
- `IMG_1.xmp` counts for every raw file with this name, so for `IMG_1.CR2` and `IMG_1.DNG`. A JPEG gets it only when it has no raw file.
- An edit is saved together with the stars from the XMP file. From then on the small file counts, and later changes in the other program are not seen. Just before the first
  save the XMP file is read again, because the photo may have been loaded long ago.
- The folder watcher looks at `.xmp` files too, and the folder is listed again. `Workspace::noteForeignMark()` gives the new stars to a loaded photo, unless it has a mark of its own. A list over
  the command line or MCP does the same. "All photos" is not watched, as before. While a file is damaged, a loaded photo keeps its stars and others have none.
- Renaming a photo leaves `IMG_1.xmp` behind when another raw file has the same name (package A8), so the renamed photo loses these stars. The result names the file.
- Not read: colour labels, and stars inside of DNG and JPEG files, where Lightroom keeps them for these two kinds.

A folder with 1,000 small DNG files, `--measure-folder`: 84 ms until the photos are shown, and 0.53 s with an XMP file of 7.6 KB for each. The very first time it was 0.12 and 1.27 s.
Four files of FastRawViewer were read. All have a rating of 0.

## Groups for bursts (package G4)

| File | Job |
|---|---|
| `logic/photo_bursts.*` | The rule: `burstsOf()` finds the bursts, `bestOf()` the photo on top |
| `logic/photo_groups.*` | `PhotoGroups`: which groups are open or taken apart, and `entries()`, the list with one entry for each closed group |
| `Gallery` | `shown()` stays the list of all photos, `entries()` serves the grid, the selection, the days and the neighbours |
| `app/group_tasks.*` | The switch, the key B, the menu, the setting and the texts |
| `dev/burst_checks.cpp` | Part 16 of `--check-gallery`. `--only-groups --screenshots <folder>` takes pictures and only reads |

Which photos an action takes on a closed group, in the gallery:

| `Shared` | Actions |
|---|---|
| `chosenPhotos()`: the photo on top | Stars, flags, renaming, moving to a folder, recycle bin |
| `chosenWithGroups()`: all | Pasting and choosing settings, presets, resetting, exporting |
| `currentPhoto()`: the photo on top | Copying settings, showing in Explorer |

- In the large view and in the editor every action is for the shown photo only, as before, also when it stands for a closed group.
- Moving to a folder is not in the plan. It takes only the photo on top, like renaming. The question before the recycle bin says that the others stay.
- **A selected photo is always visible.** Hidden photos are never selected. When a filter, a new photo or another order would put a selected photo below another one, the group
  opens instead. Closing a group by hand keeps its photo on top selected.
- The photo on top stays until the group is closed again or the photo has gone, so a mark moves nothing.
- Photos without a capture time or a camera are in no group. Copying can give many files the same time.
- **A day ends a group.** A burst over midnight becomes two groups, or loses a part with fewer than three photos. The heading of a day counts the hidden photos too.
- Photos of another camera or folder can be between those of a burst. The group is where its first photo is.
- There are groups only while there are day headings: sorted by time, and when all capture times are known.
- Taking photos out of the middle of a burst can split it, because the rule is applied again.
- **Sharpest photo:** "Find the sharpest" in the menu of a group measures only its photos, with every order. `Gallery::isSharpest()` marks one when no raw photo of the group is
  left to measure. Results from sorting by sharpness count too. The photo on top changes only when the group is closed again. The large view shows no mark.
- "Do not group these" is kept by the index of the photo and ends with the next `open()`.

`--measure-catalogue <photo folder>`, 9,815 photos, everything known, three runs of each in turn while other work used the computer. With groups there are 9,537 cards.
The settings file was new for each run, because "Include subfolders" would be remembered:

| | C7 | Groups off | Groups on |
|---|---|---|---|
| Scrolling, 99 % of the frames | 13.4 ms | 13.0 to 13.4 ms | 13.1 to 13.3 ms |
| Scrolling, longest | 17.1 ms | 16.5 to 16.6 ms | 16.2 to 16.6 ms |
| Longest frame while a list arrives | 43 ms | 38 to 51 ms | 34 to 40 ms |
| New order by time | | 2.5 ms | 2.9 to 3.4 ms |

## Layouts (step T1 of the plan for two layouts)

- `logic/layout.h` has the list of layouts, what each leaves out with the reason, and `ELEMENTS`, what C++ looks for in every document. There are two:
  `computer` in the folder `ui`, and `touch` in `ui/touch` (step C3, see `touch-layout.md`).
- The choice (`StartOptions::layout`, a name or `automatic`) and the layout in use are two things. `layoutFor()` decides from the choice and the device. An unknown
  name counts as automatic. `app/layout_tasks.*` is the setting. It is saved only when the document could be loaded, otherwise the window keeps the layout before.
- What both documents have is in `ui/parts`. `<insert file="parts/x.rml"/>` puts it in as text before RmlUi reads the document (`logic/insertions.*`), so it can use
  the names of a surrounding `data-for`. The styles of the computer are loaded first, and the files in `ui/touch` change them.
- Sizes that C++ needs are attributes of `body` (`crop_reach`, `curve_reach`, `spot_reach` and others). Without them the sizes of the computer count.
- `grabs_anywhere` on a slider makes the knob go as far as the finger, wherever the row is touched.
- In RmlUi, text directly in a flex container is not drawn. It needs a `span`.
- A `data-for` over a list that becomes shorter writes warnings for the rows that go away. So all groups of the touch editor are in the document, and only one is visible.
- `Ui` loads the `main.rml` of the layout and writes every missing element into the log. Without all of them the window does not start.
- `tests/test_layout.cpp` compares each document with the actions, values, events and ids in the code, in both directions. A new action needs a place in every document or
  a reason in `logic/layout.h`. It does not see which child elements the views take out of a pattern, such as `.name` in a card.

## Photos side by side (package G5)

- `logic/side_by_side.*` knows which photos have a place and which one is active. `logic/linked_views.*` keeps their views together: one leads, and the others get
  the same length of the long side on the screen and the same middle as a share of the photo. The middle is kept where a photo ends earlier, so a
  portrait beside a landscape does not lose the place. `app/side_by_side_view.*` is the window part.
- `app/shown_photo.*` (one photo in an area: thumbnail, stored preview, rendered picture) and `app/view_thumbnails.*` came out of the large view, which uses them too.
- The active photo is the current and only selected photo of the gallery. So everything that goes through `Shared::chosenPhotos()` can only reach that one.
- `worksSideBySide()` is a list of the actions that are possible. All others only give a notice, also those that will be added. The key of `recycle` becomes `take_out`,
  whatever key the user has chosen for it.
- Three and four photos need more `PLACES`, two more sides of `PictureDisplay` and a `ViewId` for each, and rows in `side_by_side.rcss`.
- With little graphics memory (`gpu::memoryOf()`) the stored previews get a shorter longest side, and nothing is rendered because of the size. A sign says so. This is decided
  when the zoom leaves the whole photo, and half of the free memory is the limit.
- An edited photo is rendered once as a whole in full size (`app/kept_photos.*`) and then shown like a stored preview, so that zooming and dragging render nothing. It is
  asked for together with the first picture, with the priority of an export: the renderer makes the visible pictures first, works in strips, and does not
  give the photo back in between. Before that, two photos with 24 MP did not fit into the 256 MB of the renderer together, and each new region read and denoised
  both again. Without enough graphics memory only the visible part is rendered. The large view does the same once it is zoomed in.
- When both photos are finished, the next edited one in the direction of the last Up or Down is rendered the same way, if there is memory for three.
- Not there yet: reading the next stored preview ahead, exposure data, and the button for the map.
- `dev/side_by_side_checks.cpp` is part 17 of `--check-gallery`: it presses the keys of all other actions and looks at the files, the marks and the selection.
  `--measure-side-by-side <folder>` and `--screenshots <folder> --only-side-by-side` only read.

**Small map** in the editor, in the large view and here: one `OverviewMap`, so M and `editor.map_shown` count for all three. `follow()` gives it the view that is
visible. `MapView` draws it, and `app/photo_map.*` puts the pictures of a `ShownPhoto` into it: the whole one when it is there, otherwise the thumbnail. It never
asks the renderer. M is for `Scope::OnePhoto`, so an action of the grid that also works in the large view cannot have the key too.

Measured on a GTX 1080 at 1600 x 900 and 60 Hz, two photos with 24 MP, three rounds. The chips of the laptop were not measured.

| | Stored previews | Edited photos, rendered |
|---|---|---|
| C until both are there | 67 to 100 ms | 0.7 s, the first time 1.8 s |
| 100 % until both are sharp | 0.29 s | 1.4 s |
| Longest frame while zooming | 18 ms | 24 ms |
| Longest frame while dragging | 18 ms | 33.5 ms, once in 200 frames |
| Graphics memory before, at 100 %, after leaving | 111, 377, 127 MiB | 111, 375, 375 MiB, and 139 MiB after two minutes |

The renderer keeps its photos for two minutes in the gallery, as after the large view (`RestingPhoto`). The other 16 MiB stay once and do not grow.
The edited photos were measured before the map was added. In the large view the next photo at 100 % takes 15 ms with the map and 17 ms without it (median).
