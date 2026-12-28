# Plan: PixelLight on Android tablets

Written on 2026-12-28 and changed after two reviews on the same day. Built so far: A2, A3, E1a and a part of E1b. Nothing has run on the tablet yet.

## Goal

PixelLight opens, develops and sorts raw photos on an Android tablet, with an interface made for fingers. The photos come from a camera, a card or
the tablet itself. It gives the same pictures as on the desktop and is careful with the battery.

Tablets come first. A phone version comes later and gets its own layout.

## Decided by the owner

- **Two layouts, one core.** Desktop and touch are designed separately, because people use them differently. Everything below the layout is shared.
- **Zero copy** is a goal on Android too: no copy wherever the processor and the graphics chip share their memory.
- **Direct download first**, Google Play later.
- **The photos** come from the tablet itself, from phones that save raw files, first of all the owner's Galaxy S25, and perhaps from a USB drive. A camera by cable is not needed.
- **Edits made on the tablet appear on the desktop.** They lie beside the photos, so they travel with them. By cable, with a USB drive and
  with a synchronised folder: all three have to work.
- **One general way to read photos**, not one for each system, so that Android and perhaps one day iOS fit in.
- The first test device is the owner's Xiaomi Pad 8 Pro. The build tools are in `E:\tools`, the libraries go to `E:\vcpkg`.

Suggested, not decided: RmlUi stays, and native Android code does only what needs it.

## The test device

Xiaomi Pad 8 Pro: Snapdragon 8 Elite, Adreno 830, 8 or 12 GB of memory for processor and graphics together, 11.2 inch screen with 3200 x 2136 at up to
144 Hz ([maker](https://www.mi.com/global/xiaomi-pad-8-pro/specs/)). Its Android version is not known yet.

The window has three times the pixels of 1920 x 1200, and at 144 Hz a frame has 7 ms.

## What is known about the code

| Part | State |
|---|---|
| Compiled so far | For Windows, and since 2026-12-28 for Linux with GCC 14 and for Android, there without the window |
| Processor | No code for Intel or AMD processors, so ARM needs no rewrite. `char` has no sign on ARM, so it is compiled with `-fsigned-char`, as on the desktop |
| C++ library of the NDK r30 | Small samples compile with `append_range`, `std::jthread`, `std::expected`, `std::format` and `from_chars` for floats. **Missing:** time zones and `clock_cast`. `core/local_time.h` stands in for both on every system |
| Kernels | Finished SPIR-V files. Nothing has to be compiled for the tablet, but its driver has to accept them |
| Needed from the graphics chip | Vulkan 1.2, 8- and 16-bit integers and buffers, writing images of any format, linear filters for 32-bit values (`missingFeature()` in `napalm_Vulkan`). Also needed but not checked at the start: `robustBufferAccess`, and `timelineSemaphore` for the window |
| Files | `core::FileSystem` is an interface, so another one can stand behind it. But it promises to replace a file in one step, a recycle bin and real paths. SQLite, `rawdecode`, `rawio`, the lens and look files open files past it |
| System | `clients/desktop/src/system` holds what differs: windows, title bar, folders, file browser, colours of the screen, power |
| Interface | RmlUi documents and styles in `clients/desktop/ui`. All sizes are already in `dp`, and fingers already reach RmlUi. `Ui`, the dialogs and the checks look up about 140 elements by their id in one main document. Its files are read from beside the program, but in an app they are inside the package |
| Libraries | Those of `vcpkg.json`. All are built for Android on ARM, see [Building for Android](#building-for-android) |
| Learned from Linux | `napalm` and `napalm_Vulkan` need each other as static libraries, which `CMakeLists.txt` must say. `dng-sdk` needs `qDNGThreadSafe=1`, because Adobe switches its locks off on other systems, and `jxl_cms` when libjxl is static. About 60 tests use paths such as `D:/photos` and fail on other systems |

[A report](https://vulkan.gpuinfo.org/displayreport.php?id=39709) for the Adreno 830 has every feature that is needed. It comes from Linux in a
virtual machine, not from the driver on the tablet, so it proves nothing yet. It allows at most 1 GiB in one piece, which no code checks.

## Questions that decide everything

The first three have a test before the decision. The fourth is answered in B3a and B3b.

1. **Does the driver run the kernels correctly?** Not only without an error: the pictures must match those of the desktop. Chips differ in
   rounding, as Intel and NVIDIA have shown, so the comparison allows a small difference, and larger ones are looked at.
2. **Is it fast enough?** Opening a photo and moving a slider at the full size of the screen, also after some minutes, when the tablet is warm.
3. **Does the memory suffice?** The largest photo that PixelLight supports and an export, with 8 GB for everything. Android ends programs that take too much.
4. **How do we get at the photos?** See below.

## Files: the largest open question

The gallery works with folders and paths: it lists them, keeps edits beside the photos, renames, moves and deletes. Android gives programs only parts of
the storage.

| Way | What it gives | Price |
|---|---|---|
| Permission for all files (`MANAGE_EXTERNAL_STORAGE`) | Ordinary paths, so the present code works almost as it is | Google Play allows it only for some kinds of programs, and [access to media is not one of them](https://support.google.com/googleplay/android-developer/answer/10467955?hl=en) |
| Folders that the user picks (Storage Access Framework) | Allowed everywhere, and the usual way for cards and USB drives | No paths, and not the root of a drive or `Download` ([rules](https://developer.android.com/training/data-storage/shared/documents-files)). Every access goes through Android's own interface, lists are expected to be slower, and replacing a file in one step is not promised |
| The media list of Android (MediaStore) | Photos of the tablet's own camera and other programs | No free folders. Edits beside the photos are difficult. Whether it lists raw files is not confirmed. Google Play wants [a reason](https://support.google.com/googleplay/android-developer/answer/14115180) for reading all photos |

The first version uses the permission for all files, because it is a direct download. Picked folders are needed for the Play Store. B3b shows how
slow they are, because this could change the gallery, which must then live without the promises of `core::FileSystem` in the table above.

The catalogue, the thumbnails and the settings lie in the private storage of the app. SQLite works there as usual. They are lost when the app is removed; the
edits beside the photos are not. Edits of photos on a card that can only be read go to the private storage too, as they go to a folder of the program on the
desktop. They do not travel with the photos then.

Whether a card reader gives ordinary paths is not known. The documents of Android contradict each other there, so A1 tries it.

### One way to read photos

A reader needs only three things: the size, a piece from any place, and a name for messages. `rawdecode::Reader` is already nearly that. So:

- The interface goes into `model`, because `rawio` and `rawdecode` do not know `core`. `core::FileSystem::open()` returns one, and `rawio::PhotoFiles` gets a
  function for opening when it is made, as `UserLookFiles` gets its recycle bin.
- Behind it stands a path, an open file that Android hands over for a picked folder, or a block of memory in tests. iOS would be one more.
- **Names stay `std::filesystem::path`** and are taken apart as today, in more than 100 files. The rule is only: nothing except `core::FileSystem` gives a
  name to the system. For a picked folder the path is made up, a root for each folder and the names below it, and the part for Android finds the document.
- **Readers to change:** raw files, the DNG SDK, JPEG information and thumbnails, profiles, and the looks and lenses of the user. All are cheap: the DNG SDK takes
  an open file, and JPEGs are decoded from memory. SQLite stays as it is.
- **Writers to change:** exported JPEG and TIFF files and looks (`file_writer.cpp`). That is the real work, because it writes under a temporary name, goes back
  in the file and renames it.
- **A file that cannot be replaced in one step:** the new one is written completely under a temporary name and checked, the old one removed, the new one
  renamed. When an edit is missing or damaged, a complete temporary file beside it is taken.
- It is made on the desktop first, where every test exists, and must not make opening a photo slower.

### Raw files of phones

PixelLight opens DNG files with an ordinary Bayer pattern, and since E1a linear ones with finished colours (`dng_photo.cpp`). Samsung's Expert RAW saves finished colours for each pixel
([linear DNG with 16 bits](https://www.samsung.com/ca/support/mobile-devices/professional-photography-with-galaxy-expert-raw-app/)), on newer phones
[compressed with JPEG XL](https://r2.community.samsung.com/t5/CamCyclopedia/JPEG-XL-Image-Codec/ba-p/15356525). **Neither kind was
tried with a file of a phone.** What the Pro mode saves, and whether the tablet saves raw files at all, is not confirmed. Sample files decide it. Three packages, all for the desktop too:

- **E1a, open and show (built, not tried with files of a phone):** three values for each pixel in `dng_photo.cpp`, levels for each colour, a sensor without a mosaic in `model`, and an upload that skips
  the demosaicing.
- **E1b, what expects a mosaic:** noise reduction, highlights, fringes, spots, sharpness, the neutral point and learning a look. Spots, sharpness and
  the neutral point work. Noise reduction, sharpening and highlights are switched off with a message. Fringes are not measured, and looks cannot be learned.
- **E1c, ordinary Bayer files of phones:** many should open today, but corrections that a phone stores in `OpcodeList2`, such as for dark corners, are not read.

The DNG SDK is already built with JPEG XL on Windows. For Android, too.

## Two layouts

| | Desktop | Touch |
|---|---|---|
| Controls | Small and dense, many at once | Large, fewer at once |
| Sliders | Drag the thumb, type a number | Drag anywhere on the row, the value stands above the finger, a double tap resets |
| Photo | Wheel and mouse | Two fingers to zoom and move, a double tap for 100 % |
| More actions | Context menu, tips, keys | Long press and visible buttons. Nothing exists only as a tip or key |
| Panels | Always open at the side | Slide in, so that the photo gets the space |
| Selecting photos | Ctrl and Shift | A long press starts it, then taps |

**Shared:** image processing, edits, gallery logic, settings, texts, colours, icons, names of the tools, and the elements for sliders, curve and
thumbnails, in two sizes.

**Separate:** the RML documents and their sizes, the arrangement of the panels, and the code that turns gestures into the same actions.

- **The input decides, not the device.** A tablet with keyboard and mouse can use the desktop layout, a Windows laptop with a touchscreen the touch
  one. PixelLight chooses by itself at the start, and a setting changes it from the next start on, as with the graphics chip.
- **What both documents must offer** is written down before the second one is made: the ids and names that `Ui`, the dialogs and the checks use. Then the same
  checks run with either layout.
- **One list of actions.** Both layouts use `logic/actions.h`. A test names every action that a layout does not offer, so nothing is forgotten.
- **Every new feature gets its place in both layouts.** That is the lasting price of this decision.
- Sizes follow the density of the screen. No size in pixels is written into the code.

## What Android needs besides

- **Going to the background.** While the program is used, it is not expected to be ended. After switching to another one, Android can end it without a word
  to get memory. So edits are saved as on the desktop, shortly after a change, and once more at the moment the program leaves the screen, only when something
  is not saved yet. Nothing more is needed: no saving during a movement and no recovery at the next start. The window must be made again when the program
  returns, and the photo leaves the graphics memory when memory is short. Nothing handles these events yet.
  SDL reports them [to a function of its own](https://wiki.libsdl.org/SDL3/README-android), not reliably in the main loop. Before it returns, a slider that is
  being moved is finished, the saves that are due have ended on their thread, and nothing draws any more.
- **Rotating and changing the size.** Windows side by side and desktop mode change the size while the program runs. Programs made for Android 16 or later
  [cannot refuse that](https://developer.android.com/about/versions/16/behavior-changes-16) on large screens for long, and Google Play
  [requires at least that version](https://support.google.com/googleplay/android-developer/answer/11926878). `Screen` tells the driver that the drawing is
  already turned, but nothing turns it, so the picture would be wrong in one of the two directions.
- **Pace of the frames.** On Windows the program paces them itself. Android needs the mode that waits for the screen.
- **Long work.** An export or import must be announced to Android with a visible notification, otherwise it is stopped in the background. It has
  [at most six hours a day](https://developer.android.com/develop/background-work/services/fgs/timeout) and cannot start from the background.
- **Memory pages of 16 KB.** Our own libraries get them from the NDK. Finished ones are checked in A2
  ([rules](https://developer.android.com/guide/practices/page-sizes)).
- **Screen keyboard** for search, names and numbers. It covers half the window.
- **Fonts, colours and scale** of the system, and a screen with more colours than sRGB.
- **Sharing:** open a photo from another program and hand over the finished JPEG.

Native code is Kotlin or Java and is limited to this: permissions, picking folders, sharing, notifications. SDL already does the window and the input.

## Zero copy and battery

- The desktop version already calculates straight into the picture of the window, and reads the decoded photo from the memory it was decoded into when
  the driver has `VK_EXT_external_memory_host`. Without it, or when the driver refuses the memory, the photo is
  copied, so it always works. All this is in the Vulkan layer (`borrowMemory()`), and nothing above it knows the
  system. Only samples of 16 bits that fit into one buffer are used that way. A1 shows whether the tablet has it. If not, the decoder can write straight into
  memory that Vulkan reserved and both can use. That needs no extension, but **it does not exist yet**. A5 first measures
  what the copy costs, because the change reaches into everything that keeps the decoded photo.
- Mobile chips draw in tiles. Multisampling that never leaves the tile costs little there, so the way the window is drawn is measured again and not
  taken over from the desktop.
- Nothing is drawn at rest. While a finger moves, one frame for each new picture.
- Measured: time of a slider step, time to open, memory, and charge used in a fixed time of editing.

## Steps

| # | Package | Depends on | Finished when |
|---|---|---|---|
| A1 | Read the tablet over the cable: Android version, features, extensions and memory of Vulkan, paths of a card reader | Tablet connected | The list is in this plan |
| A2 (built) | Libraries for Android on ARM into `E:\vcpkg` | | All of `vcpkg.json` build, first of all `dng-sdk`, with 16 KB pages |
| A3 (built) | Fixes for other systems: time zones and file times without the missing parts of the library, `glslc` of the computer that builds | | Everything except the window compiles for Android |
| A4 | The core as a program without a window, started over the cable, with the unit tests | A1, A2, A3 | The tests pass on the tablet, and a raw photo becomes a JPEG that matches the desktop |
| A5 | The same in a small app without an interface, in the foreground: time, memory, warm tablet, largest photo, cost of the copy, and the tests for files in the shared storage | A4 | Questions 1 to 3 are answered |
| **Decision** | Go on, change the plan, or stop | A5 | The owner decides |
| E1a | Linear DNG files: open and show | Sample files | Photos of the owner's phone open and look right |
| E1b | Linear DNG files: everything that expects a mosaic | E1a | Each tool works or says why not |
| E1c | Corrections in the Bayer files of phones | Sample files | No dark corners |
| E2 | One way to read and write photos, on the desktop | G2 of the [gallery plan](gallery-plan.md) | Nothing gives a path to the system past `core::FileSystem`, and opening is as fast as before |
| B1 | The window: permission for all files, rotation, pace of the frames, resources from the package, the present desktop layout | A5 | The editor runs on the tablet with a mouse, in both directions |
| B2 | Going to the background and back, saving at that moment | B1 | A change made just before switching to another program is there after a new start |
| B3a | Files with the permission: cards, USB drives, times for 1,000 photos | B1 | The gallery works with a real folder of the owner |
| B3b | Files of picked folders, only needed for Google Play | E2, B3a | The same photos open without the permission |
| C1 | Design of the touch layout, on paper, tried by the owner | A5 | The owner agrees with the editor and the gallery |
| C2 | What both documents must offer, and checks that run with either | C1 | The checks pass with the desktop layout as before |
| C3 | Touch layout: editor | B2, C2 | A photo can be developed without keyboard and mouse |
| C4 | Touch layout: gallery and large view | B3a, C3, G2 of the gallery plan | A shoot can be sorted with fingers |
| C5 | Import from a card, export, sharing, notifications | B3a | Photos come from the card and go to other programs |
| D1 | Release as a direct download: signing, licences, manual, problem reports | C4, C5, E1b | Beta users can install it |
| D2 | Google Play | D1, B3b | The store accepts it |

A4 comes before any window, because it needs the least work to find errors in the driver and in our own code. It says nothing about speed, memory or
permissions: a program started over the cable is not treated like an app. That is why A5 follows.

## Building for Android

Needed: the NDK r30, ninja, and a vcpkg that is a full git clone. The paths come from the environment, here those of the owner's computer:

```sh
export VCPKG_ROOT=E:/vcpkg
export VCPKG_DEFAULT_HOST_TRIPLET=x64-windows
export ANDROID_NDK_HOME=E:/tools/android-sdk/ndk/30.0.16248370
cmake --preset release-android -DVCPKG_MANIFEST_MODE=OFF
cmake --build --preset release-android
```

`VCPKG_MANIFEST_MODE=OFF` takes the libraries that are installed in `VCPKG_ROOT`. Without it vcpkg builds them into the build folder, as with the
other presets. That way was only planned by vcpkg (`--dry-run`), not built. It needs the new `dng-sdk` and `xmp-toolkit-sdk` in `vcpkg-configuration.json`, or
until then `VCPKG_OVERLAY_PORTS` with the folder `ports` of `vcpkg_custom_ports`, branch `android`.

The libraries were installed into `E:\vcpkg` with this, from a folder without a `vcpkg.json`:

```sh
vcpkg install eigen3 nlohmann-json spirv-headers "libjpeg-turbo[turbojpeg]" dng-sdk rmlui "sdl3[core]" "spdlog[core]" sqlite3 volk \
    vulkan-headers vulkan-memory-allocator zlib gtest --triplet=arm64-android-pixellight --host-triplet=x64-windows \
    --overlay-triplets=<PixelLight>/cmake/triplets --overlay-ports=<vcpkg_custom_ports>/ports \
    --clean-buildtrees-after-build --clean-packages-after-build
```

- **The oldest Android is 13** (API 33), in the triplet and in the preset. The list of calls after a crash (`backtrace`) needs it.
- **The C++ library is inside the programs** (`c++_static`), so each is one file for A4. In the app, only one of our own libraries may use C++ then.
- Libraries and programs have pages of 16 KB, checked in the finished files.
- `dng-sdk` needed `qAndroid=1`, its locks, a repaired error message and `liblog`, which libjxl uses. The XMP toolkit needed `ANDROID_ENV=1`.
- Meson refuses paths with a drive letter when it builds for Android on Windows. The triplet works around it.
- `shaderc` is a library of the building computer in `vcpkg.json`, and `find_program` finds its `glslc`.
- The recycle bin and the places to import from answer as on other unknown systems: not supported, and none.

For A4:

- The programs carry debug information, `pixellight-cli` has 295 MB with it. `llvm-strip` of the NDK removes it before copying to the tablet.
- Over the cable `HOME` is probably not writable. `XDG_DATA_HOME` decides where the settings and the catalogue go.
- Tests that read files of the repository (`profiles`, `lenses`, sources) have the path of the building computer compiled in and will not find them.

## Not planned now

- A phone layout. It would grow out of the touch layout.
- iPad and iPhone. They have no Vulkan of their own.
- A synchronisation of our own. Another program does it.
- Pen pressure.
- A camera by cable. That part exists only for Windows and would be new code in Java or Kotlin.

## Risks

| Risk | What we do |
|---|---|
| The driver has errors with our kernels | A4 and A5 find out before the interface costs anything |
| Google Play refuses the permission for all files | Direct download first, picked folders for the store |
| The same photo is edited on two devices | As today: PixelLight does not overwrite an edit that it has not read. The other one is shown, and its own becomes a step to undo. A second edit file made by a synchronising program is never deleted |
| Exports fail on cards and shared storage, because `file_writer.cpp` uses a hard link, which they probably do not have | The tests for files run there in A5 |
| Some code only fails while it runs, because it was never used on this system | The unit tests run on the tablet in A4 |
| Two layouts drift apart | One list of actions and the test for it |
| The desktop version stands still meanwhile | The packages are small, and only A3 and the E packages change shared code before the decision, and the desktop gains from them too |

## From the tablet to the desktop

| Way | What is needed |
|---|---|
| USB drive | The app writes to it, photos and edits together. B3a tries it |
| Synchronised folder | Nothing on the desktop. Two edit files after a conflict are both kept |
| Cable | On Windows the tablet appears like a camera. To check: whether the import takes the edits along with the photos. If not, that is added to it |

## Still open

- Sample files of the Galaxy S25, one from Expert RAW and one from the Pro mode, and one of the tablet. E1a to E1c wait for them, nothing else does.
