# TODO

State of the work on branch `devel`, January 2027. For a new computer read "Setting up another machine".

## Setting up another machine

1. Clone, check out `devel`, then run `git submodule update --init --recursive`.
2. Clone `https://github.com/siposcsaba89/vcpkg_custom_ports`. Its dng-sdk port (1.7.1) contains the change needed
   for libjxl 0.9 and later. Manifest mode gets these ports by itself and doesn't need the clone.
3. Install the packages listed in `vcpkg.json` in classic mode (not manifest mode), triplet `x64-windows`, with
   `vcpkg_custom_ports/ports` as overlay for dng-sdk and xmp-toolkit-sdk. The feature `tests` lists what
   `BUILD_UNIT_TESTS` needs, `development` what `BUILD_DESKTOP_DEV` needs. The program itself needs neither.
   Classic mode gives whatever versions vcpkg has now. Releases use manifest mode with the versions of
   `vcpkg-configuration.json` (see "Libraries" in `docs/release.md`). To use it for development too, skip this step and set
   `VCPKG_MANIFEST_MODE=ON` and `VCPKG_MANIFEST_FEATURES=tests;development` in step 4, in a new build folder. The libraries are then
   installed into that folder.
4. Create `CMakeUserPresets.json`. It is not in git because its paths are machine specific. The working one uses:
   - generator `Ninja Multi-Config`, binary dir `build/clang-cl`
   - toolchain file `<vcpkg>/scripts/buildsystems/vcpkg.cmake`
   - `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER` = `<llvm>/bin/clang-cl.exe` (22.1.8), `CMAKE_LINKER` = `lld-link.exe`,
     `CMAKE_AR` = `llvm-lib.exe`, `CMAKE_RC_COMPILER` = `llvm-rc.exe`
   - `VCPKG_MANIFEST_MODE=OFF`, `VCPKG_TARGET_TRIPLET=x64-windows`, `BUILD_EXAMPLES=ON`
   - configure and build from a Visual Studio x64 environment (vcvars64)

   To only build and test what a release has, no such file is needed: the presets `release-clang` and `release-msvc` of
   `CMakePresets.json` take everything from `VCPKG_ROOT` and `PATH`. See "The compiler and the presets" in `docs/release.md`.
5. Only to change kernels: `vcpkg install clspv:x64-windows` (on Linux `clspv:x64-linux-dynamic`) `--overlay-ports=<vcpkg_custom_ports>/ports`, or the feature `kernels` in
   manifest mode. Then run `python submodules/CVLight/tools/compile_kernels.py <vcpkg>/installed/<triplet>/tools/clspv`, or with
   the folder `vcpkg_installed/<host triplet>/tools/clspv` in the build folder.
6. Python for `tools/profile_fit`: 3.12 with numpy, scipy, tifffile, imagecodecs, pillow. Raw files are decoded by the
   `rawdecode` library, so build that first.
7. Photos are not in git. Rebuild the database with
   `python tools/profile_fit/collect.py survey build/db`, then `list`, `fetch` and `build` (see its `--help`).
   The survey reads about 2,200 forum threads and takes roughly 10 minutes.

## Next, in the suggested order

The packages and their state are in `docs/work-packages.md`, those of Android in `docs/android-plan.md` (steps) and `docs/two-layouts-plan.md` (T and P).
The list below has what is not in a plan.

**Where the work stands (2027-01-02).** Beta 4 is released, and the source is open.
- Done for the next version, with its text in `release/notes/1.0.0-beta.5.md`: linear and radial gradients (`docs/local-adjustments-plan.md`), and the import from a Canon
  camera over Wi-Fi.
- To try with gradients: the handles on a tablet, the speed on the GTX 1080, and `export_start` with a gradient.
- Ending the drag of a spot can undo a spot that was added or removed meanwhile, for example over MCP. `commitLocalAdjustment()` shows how to avoid it.
- Tried by the owner on Android: the touch gallery and the large view on the tablet, an external monitor with the tablet and the Galaxy S25, sharing, and an export with
  the screen off (tablet, all photos were there). The backup was tried only on the emulator, not on a device yet.
- Tried by the owner on Windows: the import, and the removal with "delete settings"; the edits stay. Beta 3 was installed and works.
- The import from a camera on Android still needs a try with a real one. Next: a faster export on tablets. See "Longer term".
- After that, in this order: the curves of calibrated screens (M3 of `docs/colour-output-plan.md`), stars in XMP files, then K7, K8 and the rest of K5.
- Less work for noise reduction on slow devices, and the gain of the smaller moving pictures on the S10e, are still open.
- Learned demosaic and noise reduction: a small network was tried outside the program. State, faults and next steps: `docs/learned-demosaic-plan.md`.
  Waiting for the owner: the blind comparison, and how much grain is given back.
- Colour calibration with a chart: photos of a known chart (24 patches) in daylight and lamp light give a colour profile of the user's own camera, with the error of each
  patch before and after. First the calculation on the command line, then a guided window. It also measures how right the present colours are. Needs chart photos.
- Open with the owner: whether the fade while a slider moves stays, about ten daylight photos from the Pro mode of the Galaxy S25, colour chart photos (K2).

### 1. Learning the look of the own camera
Done, see `docs/learn-look-plan.md`. Left: the HueSatMap (P13), thumbnails in the list of the photos left out, and the step in the answer of `job_status`.
It copies the camera's JPEG look. Do not call it a colour calibration, which needs a colour chart.

### 2. More cameras
91 models have at least 5 usable forum threads. Largest that we can already decode or nearly: ILCE-6000, EOS 70D,
EOS 60D, 5D Mark III, 90D and Rebel T8i (the last two are CR3), E-M5 Mark II, ILCE-6400, ILCE-7RM3.
- ILCE-9M3 and E-M1 Mark III have no usable forum photos. Their profiles copy one CC0 photo each, shot in the
  "Neutral" and "Muted" style. Replace them when Standard/Natural photos turn up.
- Provisional profiles that need more varied photos: EOS 700D (4 scenes, error 4.0), ILCE-7M4 (4, 3.2),
  E-M1 Mark II (5, 3.05), E-M10 Mark II (4, 2.5), ILCE-6300 (4, 2.1). `collect.py build --max 25` fetches more.
- The EOS 700D has 13 clean photos in Canon's "Neutral" style, which fit much better (1.4 with 8 scenes). The profile
  uses "Auto" because that is what most people shoot. Offering several styles per camera would solve this.
  The app can already choose between several profiles of a camera.
- One Sony photo of a pure blue screen (thread 20357) is left out of the ILCE-7M2 profile. With it the average error
  is 4.7 instead of 1.4. The rule is `extreme_scenes` in `multi_fit.py`, and the profile lists what was left out.
- Canon models without a known maker-note layout are rejected by `cr2_colour_data.cpp`: 1D Mark III, 1Ds Mark III, 20D, 350D, 1D Mark II.
  Run every new model through a comparison before trusting it.
- Test the 77D profile on independent photos from the owner's camera.

### 3. More raw formats in `submodules/rawdecode`
The order, the packages and what is known about each format are in `docs/raw-formats-plan.md`. CR3, NEF, PEF, RAF, RW2 and the gaps in ORF are done.
Do not copy code from dcraw or LibRaw. Compare the pixels with LibRaw on the development machine only (`tools/raw_check`).
1. Canon sRAW/mRAW, Sony lossless in medium and small size, and small NEF. They hold no mosaic: see section 10 of the plan.
2. Dark corners of Panasonic's compact cameras. Their distortion is corrected, but no tag for the light is known.

- **Noise reduction on small Intel chips.** 5.4 s for 24 MP on a NUC with HD Graphics 5500 (2015, Debian 13, Mesa `hasvk`), 13.6 s before. How is in
  `docs/implementation-notes.md`. What is left: second pass of the blocks 0.9 s, colour levels 0.7 s, demosaic 0.6 s, blurs 0.6 s. Not measured on phones and
  tablets yet. `exp()`, `log()` and divisions in the other kernels are still the slow ones of OpenCL.

### 4. Colour model
The first three points are part of `docs/colour-correctness-plan.md` (K1, K4 and K6).
- Black level: only one average value is used, not the per-row, per-column or per-pixel levels of DNG files.
- Very saturated colours outside sRGB are cut in each channel. Orange, impossible blue lights and coloured edges are repaired since beta 3, see K4.
- Early correction of the lens fringes: measure it on a tablet, and look at a photo of stars and at one with high ISO.
- The 77D, 800D and 700D use an approximate matrix below their looks. Changing it means fitting the looks again.
- Dual-illuminant profiles: group photos by white balance once a camera has enough of them.
- Sony files contain lens corrections (distortion, vignetting, colour fringing). They are not used yet.
- Two very dark Canon photos got 0.2 to 0.4 Delta E worse with the camera look than with the built-in colours.

## Longer term
- **Compare the code with open source again from time to time.** On 2026-12-29 ScanCode found no unknown licence. SCANOSS
  has suspended its free service. A comparison of fingerprints with darktable, RawTherapee, ART, LibRaw, rawspeed, RapidRAW, Lensfun and
  RmlUi found only the parts that are in CREDITS.md. It does not find code that was rewritten, or that comes from other projects.
- **Import from a camera on the cable on Android: try it with a real one.** It is written and works with a simulated camera on the emulator, also when the
  cable is pulled out in the middle. To try with the 77D: its name, picking the camera itself and one folder, a card with thousands of
  photos, the speed, thumbnails and pairs, the screen off during the import, and another app that holds the camera.
- **A faster export where the memory is shared** (asked for on 2026-12-29, for the version after beta 2). A Xiaomi Pad 8 Pro needs about 4 s for each photo,
  because with shared graphics memory or less than 4 GB only one photo has its turn (`hasLittleMemory()`). Let the steps overlap instead of whole
  photos: read and decode the next one while the graphics chip calculates, and compress and write the last one meanwhile. Only one photo is then in the
  graphics memory. First measure on the tablet how long reading, calculating and compressing take, with the screen on and off: the slowest step sets
  the limit. Watch the memory with 102 megapixels, because Android ends programs that take too much.
- **Stars in XMP files** (agreed on 2026-12-29, after beta 2): a setting "Also save stars to XMP files", off at first, so that Lightroom, darktable and others see
  the stars given here. Change only the stars and keep everything else in the file. Decide what to do with both names, `IMG_1234.xmp` (Lightroom) and
  `IMG_1234.CR2.xmp` (darktable). It writes files of other programs, so it needs tests and a review. Ask the test photographers whether they need it.
  The edits stay in our own JSON file, because no other program could use them.
- Merge the working branches of the submodules, `local-adjustments` of CVLight and `older-phones` of napalm, into their main branches.
- Bring the fixes for Android from the branch `android` of `vcpkg_custom_ports` to `main`, after a build on Windows and Linux.

## Decisions to keep
- Colour matrices of cameras: `camera_matrices.cpp` of rawdecode is shipped. It is the table of LibRaw under the CDDL 1.0, and
  most of its numbers come from Adobe. Those of newer Pentax cameras come from DNG files that the cameras have written. New cameras get their line from the same table. No Adobe profiles, neither in the fit nor in
  shipped files. Adobe DNG Converter is for internal comparison only, and its own licence terms have not been read.
- Our own readers. The library LibRaw is only for checking on the development machine and is never shipped. Three files are derived from
  it under the CDDL 1.0: `crx.cpp`, `nikon_compressed.cpp` and `camera_matrices.cpp`. No more code is taken from it.
- A camera without known colours that can be read opens with approximate colours and a notice. When the black level, the white level or
  the white balance would be wrong, it is refused. A CR2 file of the 77D, 800D and 700D is not marked, because its looks were made that way.
- Photos of the author, or only CC0, CC BY and CC BY-SA photos with a clear statement in the post. A forum post without one is
  non-commercial by the forum's terms. raw.pixls.us also holds non-commercial files, so check each one.
- Profiles that use any CC BY-SA photo are CC BY-SA 4.0, profiles from CC0 photos only are CC0 1.0.
- About 5 varied scenes make a good profile. Variety matters more than clean settings: on the 77D, dropping the
  photos with Auto Lighting Optimizer left 3 scenes and made the profile worse.

## Check tools
- `tools/look_checks`: configure with `-DCMAKE_PROJECT_render_INCLUDE=<repo>/tools/look_checks/look_checks.cmake`, then
  build `render_check`. Run everything from an empty folder, because it writes temporary files there.
  - `compare_python.py <render_check.exe> <look.json>...` compares the GPU with the Python model.
  - `render_check out <profiles dir or -> <raw files>...` renders files into `out/`. Run it once
    with the profiles folder and once with `-`, then `compare_jpeg.py <count> <sheet.png>` scores both against the
    camera JPEG.
- Remove the hook afterwards with `cmake -UCMAKE_PROJECT_render_INCLUDE build/clang-cl`.
- `look_survey_check <list of photos> <list of chosen photos> [threads]` shows which photos the survey would take. `look_fit_check` reads the second list.
- `tools/look_checks/compare_look_fit.py <look_fit_check.exe> <list of photos> <work folder>` compares `submodules/lookfit` with
  `tools/profile_fit`. `look_fit_check` is built with `BUILD_DESKTOP_DEV`.
