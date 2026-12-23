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
| 6. Way to the screen: experiment | Not started. Needs a computer with Intel or AMD graphics. |
| 7. `rawio` | Done on 2026-12-23. All 179 reference images are bit-identical, 259 tests need no GPU. |
| 7. `render`, and later steps | Not started |
| 8. Window, part 1 | Done on 2026-12-23 on the branch `desktop-app`, with a test renderer. 17 more tests need no GPU. |

## Decided by the owner

- Edits are saved in a file next to each photo. The place may change later.
- The old Qt app (`PixelLight/`) and the CUDA backend were deleted in step 3.
- C++23 instead of the planned C++20. C++26 is not used, because compilers support it only in part.
- MCP must offer every editing function the UI has.
- Computers without Vulkan do not need support.
- OpenCL C is preferred over GLSL.
- OpenCL stays the only backend for the kernels until step 12. The choice between clspv and Slang for Vulkan is made then.
- Before other work on speed: responsive on small computers and low energy use.
- RmlUi instead of Qt Quick for the final app, after trying a test program.
- The ImGui app was removed before the new window exists. Nothing is built that the final app does not keep.
- The final app draws its own title bar, after trying it in the test program.

Still open: whether an AI must be able to edit in the open app window right after the first MCP version, or later.

## Step 1: kernels through clspv

All seven kernel files (22 kernels) compile with clspv `a2f3e19d` and pass `spirv-val`, without changes. On a GTX 1080 (driver 582.66)
every kernel loads as a Vulkan pipeline except the first one in `tone_mapping.cl`, which crashes the driver. The kernels were not run
on images, so their results on Vulkan are unknown; only a 3D table read was run. No other GPU was tested. No kernel was changed.

To fix before the Vulkan backend:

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

clspv has no official binaries. The source is in `D:\Projects\clspv` and our build of the tools in its `bin` folder.
To build again, limit the parallel jobs: 32 ran out of memory.
Compile with `clspv --spv-version=1.3 --use-native-builtins=pow file.cl -o file.spv`.

## Step 2: reference images

`tools/reference` holds the renderer (`reference_render.cpp`), the list of photos (`photos.txt`) and `reference.py`, which creates
references and compares later results with them.

Configure a separate build folder with `-DCMAKE_PROJECT_plengine_INCLUDE=<repo>/tools/reference/reference.cmake`, build
`reference_render`, then run from the repository:

```
python tools/reference/reference.py create  <reference_render.exe> <photo folder> reference
python tools/reference/reference.py compare <reference_render.exe> <photo folder> reference
```

- Python needs numpy and pillow. The photo folder is the one that contains the paths in `photos.txt`.
- `compare` renders again and ends with exit code 1 when an image is outside the tolerance. It writes pictures of the differences
  to `reference/<chip>_failed`. A run takes about 20 seconds, or 50 when many images fail.
- One set is 179 images and 3.8 GB. `/reference/` is not in git: keep a copy, because it can only be made again from the old code.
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
- `Geometry` knows only the orientation. Crop and free rotation are added to it later.
- Removed because nothing used them: the counter that numbered profiles, `fit_poly` and `eval_poly`.

Build the tests with `-DBUILD_UNIT_TESTS=ON` (needs gtest) and run `ctest -C Release`. Each module also builds alone, without a GPU
library. For `model`, install `color` first.

`test_before_move.cpp` compares the module exactly with values from the code before the move (`CVLight` commit `612adab`). They include a
DNG-style profile with two illuminants and hue/sat maps, which the reference images do not cover. `before_move_values.h` is generated by
`print_before_move_values.bat` from that commit. Never generate it from the new code.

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

The saved file `IMG_1.CR2.pixellight.json` has one line per history entry. `position` is the current entry, so the current state is not
stored a second time. `photo_name`, `photo_size` and `photo_hash` find the edit after a rename. A missing setting gets its default value.

Decided while building, because the architecture leaves it open:

- The limit for documents is a number (200), not an amount of memory, because they hold no pixels.
- Saving starts 0.5 s after the first unsaved commit. A failed save is reported once and tried again after 2 s, then 4 s, up to every 60 s.
- Revision numbers start at the current time in milliseconds, so a number from before a restart is rejected too. The picker accepts older
  revisions of the same loaded photo, because no setting changes the geometry yet. When crop exists, `Document::isSameImage` must check it.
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
- The Linux and macOS part of `file_system.cpp` was never compiled.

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
reader for camera looks are removed from `CVLight`. The other half of step 7, `render`, is not started.

| Class | Job |
|---|---|
| `PhotoFiles` | Implements `model::PhotoSource`: CR2, ARW and ORF through `rawdecode`, DNG through the DNG SDK. |
| `readProfileFiles` | Reads `profiles/*.json` into a `color::ProfileStore` and returns a message for each file it had to leave out. |
| `JpegFiles` | Implements the new interface `model::ImageWriter`: a JPEG in memory or in a file. |

- One object can be used by several threads. The global start and stop of the SDK libraries is counted over all objects.
- Each call opens the file again, and `readInfo` does not decode the pixels.
- All values and samples are those of the loader before the move. `rawdecode` now also reads the lens and the picture style.
- Every error is a `model::Error` that starts with the file name. Files with X-Trans, other mosaics or no mosaic give `Unsupported`.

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

Not checked: the Linux and macOS part of `file_writer.cpp` was never compiled.

`mosaic_train_data_gen` reads photos through `rawio` too. With `CVLIGHT_DATA_COLLECTION=ON` it builds, but on the GTX 1080 it stops with OpenCL
error -5 when it reads the result of `sub_sampling_demosaic_image`. That code was not changed.

## Step 8, part 1: the window

`clients/desktop` is the real window: RmlUi 6.3 and SDL 3 on our own Vulkan device. It has no real picture yet, because it knows only
`model::Renderer`. Until `render` is there, `pixellight.exe` opens photos and saves edits, and says that it cannot show the picture.

| Program | Use |
|---|---|
| `pixellight.exe [photo]` | For users. Options: `--native-title-bar`, `--log-frames`, `--validate` |
| `pixellight_dev.exe --fake-renderer [photo]` | Shows the preview stored in the file, brighter or darker, with a badge "TEST RENDERER". `--shared` uses shared images, `--delay 250` makes it slow. |
| `pixellight_validated.exe` | The same with mimalloc, which the validation layer of vcpkg needs. Set `VK_ADD_LAYER_PATH`. |

Build it with `BUILD_DESKTOP=ON`, or configure `clients/desktop` alone, which needs neither napalm nor CVLight. `BUILD_DESKTOP_DEV=ON` adds
the two test programs. `--check <folder>` tries the window by itself, with copies of the photos `IMG_7784.CR2` and `IMG_7253.CR2` of that
folder; `--measure` and `--screenshots <folder>` do what they say. They use their own input events and ignore the real mouse.

How it is divided:

| Folder | Content |
|---|---|
| `src/logic` | Controls from the parameter list, the change in progress, zoom, reasons to draw. No window, no GPU |
| `src/gpu` | Device, swapchain, our RmlUi renderer, the picture from memory or as a shared image |
| `src/app` | RmlUi elements, main loop, `PictureSource` |
| `src/system` | One file for Windows and one for Linux. The Linux file was never compiled. |
| `ui` | Layout and style. They name no setting; the style may add colours to a rail. |
| `dev` | Test renderer and checks. Not part of `pixellight.exe` |

- Text uses Segoe UI from the Windows font folder. It must not be copied or shipped. Inter (SIL Open Font Licence) is shipped for
  computers without it.
- A frame waits at most 8 ms for its picture, so slider and picture usually change together. A slow renderer never stops the window.
- Pictures from memory have at most 1 megapixel while something moves, then full size.
- Class names in RCSS are global: a class `empty` on the panel once got the layout of the empty canvas. No check found that.

The way for shared images is ready but not used by a real renderer: the window creates three images and exports their memory. The writer
takes one, writes, waits until it has finished and only then hands it over. The test writer is a second Vulkan device, not OpenCL.
If `render` calculates with Vulkan, it can use the device of the window and needs no export.

Measured with the test renderer on the GTX 1080, before the change of the font:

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
- Two PixelLight programs can change the same photo at the same time.
- Lost graphics device: the edits are saved and the program closes. It does not start the device again. Never tried.
- The program has no icon of its own.
- Not tested: other graphics chips, two screens with different scaling, touch, the message box when saving fails at the end.

## User interface test

`D:\Projects\rmlui_test` is a small photo editor window with RmlUi 6.3, SDL 3, OpenGL 3.3 and OpenCL. It is not part of this repository.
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

Not tested for the title bar: two screens with different scaling, and a taskbar that hides itself. Linux and macOS need their own code.

Not tested: integrated graphics, AMD, Intel, Linux, macOS, RmlUi on Vulkan, and scaling other than 100 % beyond one view at 150 %.

Qt Quick was not tried. Building it with vcpkg filled the drive: the debug build alone needs about 30 GB. Use ready-made packages if Qt is
ever needed.

## Step 6: the ImGui app is gone

`submodules/plengine/examples` and `viewer_check` are removed. The last commit with them is `f94b6ee`. The camera profiles moved to
`profiles/`. Worth keeping from it: shared images are released first, then the compute context, then the window with its graphics context.
napalm's OpenGL sharing has no user in this repository now. It stays until the experiment has decided the way to the screen.

The owner's computer (GTX 1080, driver 582.66) lists `cl_khr_external_memory_win32` and `cl_khr_external_semaphore_win32`, with opaque
Win32 handles for images. No image has been shared yet.

## Known bugs

Found by reading the code. Not reproduced by running the app, unless the text says so.

Image quality:

- No clipping to camera white before the colour matrix, so bright highlights may turn magenta (`hsv_map_correct.cl`).
  Reproduced: the snow in the reference photo `white_sky` is pink with the built-in profile, and with the look at lower exposure.
- 8-bit export cuts off decimals instead of rounding (`kernel_convert.cl:18-20`). Confirmed in all reference exports.
- `hue_sat_map_kernel` and `hue_sat_map_lt_kernel` never set alpha, so it holds leftover values. Not visible today, because the tone
  step writes its own alpha. The references store only red, green and blue.
- Small previews use one bilinear read from the full image, which causes jagged detail (`hsv_map_correct.cl:204-211`).
- Pixel centres are slightly off in the same step.
- Preview and export pass the position matrix in different layouts. Harmless until panning or rotation exists.
- Orientation is read but never used.
- Exports have no colour profile and no EXIF data.
- One entry of the colour temperature table looks like a printing error in the source book: 0.24702 at 3077 K, probably 0.24792
  (`color/src/color_temperature.cpp`, `temp_table`). It is about 0.0009 too low compared with its neighbours, or roughly 30 K. The DNG SDK
  seems to have the same value.
- `CCT2xy` returns (0, 0) from 20000 K and below 1600 K (`color/src/conversion.cpp`).
- The temperature slider starts at 1000 K, but the table ends near 1667 K (`color/src/color_temperature.cpp`, `temp_table`).

Loading and GPU:

- An error is created but never thrown in the curve code: an unsupported curve type leaves the table unchanged and reports nothing in a release build
  (`color/src/curve.cpp`, end of `calculateLookUpTable`). There the table is also right only for the default width of 1025.
- `updateCameraProfile` reads two colour matrices and two temperatures also when the profile has only one
  (`color/src/profile.cpp:59-62, 77-78`). Profiles from `rawio` always have two.
- `UserCameraProfile` keeps a plain pointer to its profile (`color/include/color/profile.h`), which must not outlive a list of profiles.
- Two curve points with the same x divide by zero (`color/src/curve.cpp:285`).
- `CVLight` cannot be configured with `BUILD_TESTING=ON` here: its old test needs Boost.Test, which is not in `vcpkg.json`.
- OpenGL textures of shared images are never deleted, so memory leaks with every opened photo (`napalm_OpenCL/src/cl_img.cpp`).
- An OpenCL error ends the program (`napalm_OpenCL/src/cl_utils.cpp`).
- The kernel cache is written to the current folder and does not depend on the device (`napalm/program_store.cpp`).
- The sample `napalm_simple` stops with OpenCL error -30 (invalid value) when it writes an image. Reproduced, also with the code
  from before step 3.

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
- `multi_fit.py --looks` labels photos without an entry in `ATTRIBUTION.json` as CC0 from raw.pixls.us. This is wrong for own photos
  and must be corrected before such a profile is published.
- `multi_fit.py --looks` fails when the listed files are in subfolders. Copy them into one folder first.
