# Plan: Phausis on Android tablets

Written on 2026-12-28 and changed after two reviews on the same day. Done so far: A1 except for the card reader, A2, A3, A4, E1a and a part
of E1b. A5 is measured from the cable, but not inside the app, because the tablet refused the installation. The core runs on the tablet. See
[What A5 found](#what-a5-found). The desktop window runs there as an app since B1, see [The window on Android](#the-window-on-android).

## Goal

Phausis opens, develops and sorts raw photos on an Android tablet, with an interface made for fingers. The photos come from a camera, a card or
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

- **Import into a picked folder may change the date of the file** (2026-12-28). Android does not let a program set it there, so the copy has the day of copying as
  "modified". The name of the file and the date taken inside the photo stay as they are, and the import window says so. With access to all files, and on
  computers, a copy keeps its date as before.

Suggested, not decided: RmlUi stays, and native Android code does only what needs it.

## The test device

Xiaomi Pad 8 Pro, read over the cable on 2026-12-28 ([maker](https://www.mi.com/global/xiaomi-pad-8-pro/specs/)):

| | |
|---|---|
| System | Android 17 (API 37), HyperOS 4, Linux 6.6, memory pages of 4 KB |
| Processor | Snapdragon 8 Elite (SM8750P), 6 cores up to 3.5 GHz and 2 up to 4.3 GHz |
| Memory | 8 GB, 7.2 of them for the system and programs, about 2 free with nothing of ours running |
| Screen | 11.2 inch, 3200 x 2136, up to 144 Hz, density 440 |
| Graphics | Adreno 830, Vulkan 1.3.284, driver of Qualcomm from May 2026, compiler E031.47.18.56 |
| Needed features | All there: everything in `missingFeature()`, `robustBufferAccess`, `timelineSemaphore`, linear filters and writing for 32-bit images |
| **Missing** | `VK_EXT_external_memory_host`, so the decoded photo is copied. `VK_ANDROID_external_memory_android_hardware_buffer` is there. No 64-bit floats, which nothing uses |
| Limits | 1 GiB in one piece of memory, 2 GiB in one buffer, images up to 16384 x 16384, 32 KB of shared memory in a group, 1024 pixels in a group |
| Memory types | One is visible to the processor, cached and in the graphics memory at the same time, as the decoder would need it |
| Queues | One of its own only for calculations |

No card reader was connected, so its paths are still unknown.

The window has three times the pixels of 1920 x 1200, and at 144 Hz a frame has 7 ms.

## What is known about the code

| Part | State |
|---|---|
| Compiled so far | For Windows, and since 2026-12-28 for Linux with GCC 14 and for Android, there without the window |
| Processor | No code for Intel or AMD processors, so ARM needs no rewrite. `char` has no sign on ARM, so it is compiled with `-fsigned-char`, as on the desktop |
| C++ library of the NDK r30 | Small samples compile with `append_range`, `std::jthread`, `std::expected`, `std::format` and `from_chars` for floats. **Missing:** time zones and `clock_cast`. `core/local_time.h` stands in for both on every system |
| Kernels | Finished SPIR-V files. Nothing has to be compiled for the tablet. Its driver accepts all of them since three were rewritten, see [What the tablet taught us](#what-the-tablet-taught-us) |
| Needed from the graphics chip | Vulkan 1.2 or 1.1 with extensions, 8- and 16-bit integers and buffers, writing images of any format, linear filters for 32-bit values (`missingFeature()` in `napalm_Vulkan`). Also needed but not checked at the start: `robustBufferAccess`, and `timelineSemaphore` for the window |
| Files | `core::FileSystem` is an interface, so another one can stand behind it. But it promises to replace a file in one step, a recycle bin and real paths. SQLite, `rawdecode`, `rawio`, the lens and look files open files past it |
| System | `clients/desktop/src/system` holds what differs: windows, title bar, folders, file browser, colours of the screen, power |
| Interface | RmlUi documents and styles in `clients/desktop/ui`. All sizes are already in `dp`, and fingers already reach RmlUi. `Ui`, the dialogs and the checks look up about 140 elements by their id in one main document. Its files are read from beside the program, but in an app they are inside the package |
| Libraries | Those of `vcpkg.json`. All are built for Android on ARM, see [Building for Android](#building-for-android) |
| Learned from Linux | `napalm` and `napalm_Vulkan` need each other as static libraries, which `CMakeLists.txt` must say. `dng-sdk` needs `qDNGThreadSafe=1`, because Adobe switches its locks off on other systems, and `jxl_cms` when libjxl is static. About 60 tests use paths such as `D:/photos` and fail on other systems |

No code checks that one piece of memory has at most 1 GiB on this chip. In A5 the driver also gave images of 1.5 GiB that kept their content. The largest
supported camera, with 102 MP, needs 779 MiB for one image. Only DNG files from 134 MP on come above 1 GiB.

**An older phone (2026-12-28):** the Galaxy S10e (Exynos 9820, Mali-G76, 5.3 GB, Android 12) has Vulkan 1.1.177. Everything in `missingFeature()` and
`timelineSemaphore` is there: 8-bit values, `float16_int8` and timeline semaphores as extensions of 1.1, and linear filters for 32-bit values. Our kernels are SPIR-V 1.3, which Vulkan 1.1 takes.
Its limits: 384 threads in a group and 32 KB of shared memory, of which the kernels need 256 and 16 KB, and buffers of at most 256 MiB, where `napalm` gives an error for a larger one. Its driver calculates correctly: all tests of the kernels pass, and the first developed photo is the same as on the PC.

**The whole app on it (2026-12-29):** the owner switched between the two layouts, developed a CR3 of the EOS R10 with 24 MP and exported it in 6.4 s, without
a crash or a warning. The first picture came about 3 s after opening the photo, and a moving one took 42 to 81 ms. The owner has used the tablet on an external monitor, and it works well (2026-12-29). It also works with the Galaxy S25 on a monitor (2026-12-29).

What is done for it (branch `older-phones`):

- `napalm_Vulkan` accepts Vulkan 1.1 with `VK_KHR_8bit_storage` and `VK_KHR_shader_float16_int8`. A device with 1.2 is made exactly as before.
- With 1.1 the instructions of clspv that only describe the kernels are left out, because they need an extension there. All kernels are valid for Vulkan 1.1 with and without them (`spirv-val`).
- Tried on the PC by treating the GTX 1080 as a device with 1.1: the tests of `napalm_Vulkan` and `render` pass, and two exports are the same files.
- The triplet `arm64-android31-pixellight` has the libraries for Android 12, and the preset uses it.

**The app is one for all devices** and can be installed from Android 12 and Vulkan 1.1 on. It chooses while it runs, and a device with the newer way uses exactly that:

| Where | Newer way | Older way, only where the newer is missing |
|---|---|---|
| `gpu/device.cpp` | Vulkan 1.2, as before. Such a chip is preferred when a computer has both | Vulkan 1.1 with `VK_KHR_timeline_semaphore` and the extensions of `KernelFeatures` |
| `collation_android.cpp` | `ucol_*` of the system from API 33 on | `android.icu.text.Collator` through JNI (`java_collation_android.cpp`) |
| `crash_linux.cpp` | `backtrace` from API 33 on | `_Unwind_Backtrace` |

- The functions of API 33 are weak symbols behind `__builtin_available`, and the compiler refuses a call without that check. Apart from them the library needs the same 467 symbols
  of the system as the one built for 33.
- **On the phone** both ways of sorting give the same keys for 47 names (letters of Hungarian and German, digits, emoji, broken text) in three languages, 2.1 to 2.6 µs for each name instead of 0.3 to 0.4.
  The test of the crash report passes with the older way.
- **On the PC,** with the GTX 1080 treated as a device with 1.1, all 133 checks of the editor pass and the validation layer reports nothing.
- **The app runs on the phone** (2026-12-28): the question for access, the window on Vulkan 1.1.177, folders and the editor, with raw files of the D7200, D750 and X-T2. The first picture
  came 2.9 s after opening the first photo. The owner was using it, so speed was not measured in the app.
- **Exports work** since names are given without `link()` or `renameat2()`, which the shared storage of Android 12 refuses. The same app runs on the tablet with Android 17 and Vulkan 1.3.
- **Moving a slider:** one picture of 1600 x 1065 takes 0.14 s there. So `MovingSize` measures the pictures of the program itself. After three in a row
  above 40 ms, a moving picture gets the number of pixels that needs about 33 ms, but at least 0.3 megapixels, because the small whole photo behind it is hardly less sharp than that.
  During a movement the size only goes down. It can grow when the next one starts, after three pictures below 20 ms.
  - Only pictures that began right after another one count as slow. Otherwise loading, noise reduction or an export would be in the time. Pictures with other settings for sharpening or noise never count.
  - A device that is fast enough, such as the tablet with 9 to 14 ms, keeps the sizes it had. The log says when the size changes.
  - By calculation the phone gets about 780 x 520. **Not measured there yet**, because the phone was unplugged. A comparison uses the size, but does not measure.
- **Still open:** the texts and handles on the small screen, and photos above 24 MP.

## Questions that decide everything

The first three have a test before the decision. The fourth is answered in B3a and B3b.

1. **Does the driver run the kernels correctly?** Yes, after repairs: three kernels in A4 and `highlight_mark` after A5. Not only without an error: the pictures must match those of the desktop. Chips differ in
   rounding, as Intel and NVIDIA have shown, so the comparison allows a small difference, and larger ones are looked at.
2. **Is it fast enough?** Opening a photo and moving a slider at the full size of the screen, also after some minutes, when the tablet is warm.
   From the cable with the screen off: opening yes, the slider only at half the size. To be repeated in the app.
3. **Does the memory suffice?** The largest photo that Phausis supports and an export, with 8 GB for everything. Android ends programs that take too much.
   From the cable yes, also with 102 MP. Whether Android lets an app take that much is open.
4. **How do we get at the photos?** See below.

## Files: the largest open question

The gallery works with folders and paths: it lists them, keeps edits beside the photos, renames, moves and deletes. Android gives programs only parts of
the storage.

| Way | What it gives | Price |
|---|---|---|
| Permission for all files (`MANAGE_EXTERNAL_STORAGE`) | Ordinary paths, so the present code works almost as it is | Google Play allows it only for some kinds of programs, and [access to media is not one of them](https://support.google.com/googleplay/android-developer/answer/10467955?hl=en) |
| Folders that the user picks (Storage Access Framework) | Allowed everywhere, and the usual way for cards and USB drives | No paths, and not the root of a drive or `Download` ([rules](https://developer.android.com/training/data-storage/shared/documents-files)). Every access goes through Android's own interface, lists are expected to be slower, and replacing a file in one step is not promised |
| The media list of Android (MediaStore) | Photos of the tablet's own camera and other programs | No free folders. Edits beside the photos are difficult. Whether it lists raw files is not confirmed. Google Play wants [a reason](https://support.google.com/googleplay/android-developer/answer/14115180) for reading all photos |

**Wish of the owner (2026-12-28):** people may not use an app that wants all files, so it should be able to do with less: the camera folder, a USB drive or other folders that the user
allows. Picked folders do this. The aim is that they are the normal way and the permission for all files is an offer for those who want it. A small trial comes first, right after B2: the time
to list 1,000 photos, to open one, and to replace an edit safely, on the internal storage, a card and a USB drive.

The first version uses the permission for all files, because it is a direct download. Picked folders are needed for the Play Store. B3b shows how
slow they are, because this could change the gallery, which must then live without the promises of `core::FileSystem` in the table above.

The catalogue, the thumbnails and the settings lie in the private storage of the app. SQLite works there as usual. They are lost when the app is removed; the
edits beside the photos are not. Edits of photos on a card that can only be read go to the private storage too, as they go to a folder of the program on the
desktop. They do not travel with the photos then.

Whether a card reader gives ordinary paths is not known. The documents of Android contradict each other there. It has to be tried with a card reader on the
tablet, at the latest in B3a.

### Picked folders in the app

The first part of B3b (step P5b) is done. At the first start the user picks a folder, or allows all files. More folders come with the button for opening a folder. Android keeps the permissions.

- **`clients/picked` is the file system.** `PickedFiles` is a `core::DiskFileSystem`, so ordinary paths work as before. A picked folder has a made-up path: `/picked/primary/DCIM/Camera` is the
  document `primary:DCIM/Camera`. The id is computed from the path, so no map can be out of date and no folder is searched for a name. This works only for Android's own storage, cards and drives.
  Folders of cloud programs are refused.
- **C++ reads and writes with the descriptor.** Only names, lists, creating, renaming and deleting go through `PickedFolders.java`.
- **"name (1)":** the name is looked up first, one change at a time, and the name of the returned document is compared after it. A wrong one is taken back, and the answer is AlreadyExists. Another program
  can still take the name in between; this too is noticed and nothing is replaced.
- **Missing or not readable:** a file is only called missing when Android says so. A pulled drive or a lost permission is an error, so no edit is taken for deleted.
- **When the app returns** to the front, the open folder and the tree are read again.

What is not possible or not done:

- **Android does not let us set the date of a file in a picked folder** (error 13); `FileSystem::keepsDates()` says so. Only the import does without the date, and its window tells it. Moving photos
  from another drive into a picked folder is refused, and moving out of one to another drive leaves the originals.
- **The import** keeps the names; a name that another photo has gets a number, as everywhere. The date of a file there never decides whether a photo is known: the date inside the photo does. A photo
  without one is offered again when the record is lost, but the copy is compared with the file there and nothing comes twice. The gallery shows it under the day of the import.
- Android moves and renames in two steps. A crash between them leaves a whole copy with its temporary name in the folder of the day, and the next import of that photo removes it.
- Deleting a folder is refused, because Android would delete its content too. There is no recycle bin.
- Left: the remembered list, lists in the background, the problem report by sharing, taking a picked folder off the list, allowing all files later from inside the app, showing "Pictures/Trip" and
  not `/picked/primary/Pictures/Trip` in all texts (the export does it), picking one file (a look) without the permission.

`MeasureActivity` has the trial for it: `picked FOLDER OWN` checks every promise of the file system, `picked_kill FOLDER STEP` and `picked_kill_in_the_middle FOLDER STEP` end the program inside a save
and an export, `picked_after FOLDER` checks what is left, and `picked_times FOLDER PHOTO` measures. `picked_import CARD FOLDER`, `picked_import_other`, `picked_import_kill CARD FOLDER STEP`,
`picked_import_kill_in_the_middle` and `picked_import_after` do the same for the import. FOLDER is a made-up path of an empty test folder. On the emulator (Android 16), with every
step of a save killed, the edit and the export were whole each time. Medians: 1,000 files 707 ms, one look whether a file is there 3.0, opening a photo 9.3, one safe save 71. The import was killed at 12 points, also in the
middle of a photo and between the two steps: no half photo had its name, and the next import brought the rest. Not tried: Android 12, a real tablet, a USB drive, an import from a real card, a
power cut, and an edit in a picked folder that cannot be written.

### One way to read photos

A reader needs only three things: the size, a piece from any place, and a name for messages. `rawdecode::Reader` is already nearly that. So:

- The interface goes into `model`, because `rawio` does not know `core`. `rawdecode` knows neither and has a small one of its own. `core::FileSystem::open()` returns one, and `rawio::PhotoFiles` gets a
  function for opening when it is made, as `UserLookFiles` gets its recycle bin.
- Behind it stands a path, an open file that Android hands over for a picked folder, or a block of memory in tests. iOS would be one more.
- **Names stay `std::filesystem::path`** and are taken apart as today, in more than 100 files. The rule is only: nothing except `core::FileSystem` gives a
  name to the system. For a picked folder the path is made up, a root for each folder and the names below it, and the part for Android finds the document.
- **Readers (done, step P3 of the [plan for two layouts](two-layouts-plan.md)):** raw files, the DNG SDK, JPEG information and
  thumbnails, profiles and looks. The DNG SDK gets a stream of ours, and JPEGs are decoded from memory. SQLite and the lens data of the program stay as they are.
- **Writers to change:** exported JPEG and TIFF files and looks (`file_writer.cpp`). That is the real work, because it writes under a temporary name, goes back
  in the file and renames it.
- **A file that cannot be replaced in one step:** the new one is written completely under a temporary name and checked, the old one removed, the new one
  renamed. When an edit is missing or damaged, a complete temporary file beside it is taken.
- It is made on the desktop first, where every test exists, and must not make opening a photo slower.

### Raw files of phones

Phausis opens DNG files with an ordinary Bayer pattern, and since E1a linear ones with finished colours (`dng_photo.cpp`). Samsung's Expert RAW saves finished colours for each pixel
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
  one. Phausis chooses by itself at the start, and a setting changes it from the next start on, as with the graphics chip.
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
  system. Only samples of 16 bits that fit into one buffer are used that way. **The tablet does not have it.** The decoder can write straight into
  memory that Vulkan reserved and both can use, and the tablet has such memory. That needs no extension, but **it does not exist yet**. **A5 measured the copy:**
  10 to 19 ms for 20 to 40 MP and 61 ms for 102 MP, 2 to 3 % of the time to the first picture, and for that moment the size of the sensor data once more (41 to
  207 MB). That is not worth the change now, because it reaches into everything that keeps the decoded photo.
- Mobile chips draw in tiles. Multisampling that never leaves the tile costs little there, so the way the window is drawn is measured again and not
  taken over from the desktop.
- Nothing is drawn at rest. While a finger moves, one frame for each new picture.
- Measured: time of a slider step, time to open, memory, and charge used in a fixed time of editing.

## Steps

| # | Package | Depends on | Finished when |
|---|---|---|---|
| A1 (done, except for the card reader) | Read the tablet over the cable: Android version, features, extensions and memory of Vulkan, paths of a card reader | Tablet connected | The list is in this plan |
| A2 (built) | Libraries for Android on ARM into `E:\vcpkg` | | All of `vcpkg.json` build, first of all `dng-sdk`, with 16 KB pages |
| A3 (built) | Fixes for other systems: time zones and file times without the missing parts of the library, `glslc` of the computer that builds | | Everything except the window compiles for Android |
| A4 (done) | The core as a program without a window, started over the cable, with the unit tests | A1, A2, A3 | The tests pass on the tablet, and a raw photo becomes a JPEG that matches the desktop |
| A5 (done) | The same in a small app without an interface, in the foreground: time, memory, warm tablet, largest photo, cost of the copy, and the tests for files in the shared storage | A4 | Questions 1 to 3 are answered |
| **Decision** | Go on, change the plan, or stop | A5 | The owner decides |
| E1a | Linear DNG files: open and show | Sample files | Photos of the owner's phone open and look right |
| E1b | Linear DNG files: everything that expects a mosaic | E1a | Each tool works or says why not |
| E1c | Corrections in the Bayer files of phones | Sample files | No dark corners |
| E2 | One way to read and write photos, on the desktop | G2 of the [gallery plan](gallery-plan.md) | Nothing gives a path to the system past `core::FileSystem`, and opening is as fast as before |
| B1 (done) | The window: permission for all files, rotation, pace of the frames, resources from the package, the present desktop layout | A5 | The editor runs on the tablet with a mouse, in both directions |
| B2 (done) | Going to the background and back, saving at that moment, little memory | B1 | A change made just before switching to another program is there after a new start |
| B3a | Files with the permission: cards, USB drives, times for 1,000 photos | B1 | The gallery works with a real folder of the owner |
| B3b | Files of picked folders, as the normal way and for Google Play. First a small trial, right after B2 | E2, B3a | The same photos open without the permission |
| C1 (done) | Design of the touch layout, on paper, tried by the owner | A5 | The owner agrees with the editor and the gallery |
| C2 (done) | What both documents must offer, and checks that run with either | C1 | The checks pass with the desktop layout as before |
| C3 (built, the owner is trying it) | Touch layout: editor | B2, C2 | A photo can be developed without keyboard and mouse |
| C4 (built, the owner still has to try it) | Touch layout: gallery and large view | B3a, C3, G2 of the gallery plan | A shoot can be sorted with fingers |
| C5 (built, except for a real card) | Import from a card, export, sharing, notifications | B3a | Photos come from the card and go to other programs |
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
other presets. That needs `dng-sdk` 1.7.1#1 and `xmp-toolkit-sdk` 2025.03#1, which are on the branch `android` of `vcpkg_custom_ports`. Until they are
pushed and `baseline` in `vcpkg-configuration.json` names their commit, set `VCPKG_OVERLAY_PORTS` to the folder `ports` of that branch.

The libraries were installed into `E:\vcpkg` with this, from a folder without a `vcpkg.json`:

```sh
vcpkg install eigen3 nlohmann-json spirv-headers "libjpeg-turbo[turbojpeg]" dng-sdk rmlui "sdl3[core]" "spdlog[core]" sqlite3 volk \
    vulkan-headers vulkan-memory-allocator zlib gtest --triplet=arm64-android31-pixellight --host-triplet=x64-windows \
    --overlay-triplets=<Phausis>/triplets --overlay-ports=<vcpkg_custom_ports>/ports \
    --clean-buildtrees-after-build --clean-packages-after-build
```

**On Linux** the host triplet is `x64-linux`. To keep the libraries of the desktop as they are, install these into a folder of their own: `vcpkg install` gets
`--x-install-root=<folder>`, `--x-buildtrees-root` and `--x-packages-root` in addition, and `cmake` gets `-DVCPKG_INSTALLED_DIR=<folder>`. `glslc` comes from
`shaderc` for the host triplet, or `-DGLSLC=<path>` names another one, such as the one of the desktop libraries.

- **CMake 4.5 on Linux** looks for C++ modules with the standard library of the computer, and `find_package(Threads)` fails. The triplet switches that off.
- **The oldest Android is 12** (API 31), in the triplet, the preset, the manifest and `build_app.sh`. A function of a newer API needs a check while running, in Java `SDK_INT`.
- **The C++ library is inside the programs** (`c++_static`), so each is one file for A4. In the app, only one of our own libraries may use C++ then.
- Libraries and programs have pages of 16 KB, checked in the finished files.
- `dng-sdk` needs `qAndroid=1`, its locks, a repaired error message and `liblog`, which libjxl uses. Both need `ANDROID_ENV=1` for XMP.
- Our code is compiled without joined multiplications and without the vector code of Eigen (`CMakeLists.txt`), so that it rounds like the desktop.
- Meson refuses paths with a drive letter when it builds for Android on Windows. The triplet works around it.
- `shaderc` is a library of the building computer in `vcpkg.json`, and `find_program` finds its `glslc`.
- The recycle bin and the places to import from answer as on other unknown systems: not supported, and none.

### Running the tests on a tablet

Everything lies in `/data/local/tmp/phausis`, where programs started over the cable may write and run. USB debugging must be on. In Git Bash, set
`MSYS_NO_PATHCONV=1`, or it changes the paths of the tablet.

1. Remove the debug information of each `*_tests` and of `phausis-cli` with `llvm-strip` of the NDK (295 MB become 11), copy them to `bin` with
   `adb push` and make them executable.
2. Copy `profiles` and `lenses` to `bin`, beside the programs.
3. Some tests read files of the repository, whose path on the building computer is compiled in. On the tablet a path like `D:/Projects/PixelLight` is
   relative. So copy `profiles`, `lenses`, `submodules/core/src` and the test files of `submodules/rawio` to a folder of that name below the working folder.
4. `HOME` is not writable there, so start each program like this:

```sh
cd /data/local/tmp/phausis && mkdir -p tmp home
export TMPDIR=$PWD/tmp HOME=$PWD/home XDG_DATA_HOME=$PWD/home/data XDG_CACHE_HOME=$PWD/home/cache XDG_CONFIG_HOME=$PWD/home/config
bin/core_tests
```

`desktop_tests` also needs `clients/desktop/ui`, `src` and `tests`, `clients/android/src` and `manual` in the folder of step 3. The window itself has no
tests on Android. `GpuBorrowedMemory` is skipped without `VK_EXT_external_memory_host`, and `GpuRendererMemory` runs only
on Windows. All others pass.

To compare pictures, export the same photos on both as TIFF with 16 bits. JPEG hides small errors behind those of its compression.

### Measuring on a tablet

`clients/android_measure` measures the core. It is one program for the cable, `phausis-measure`, and the activity `MeasureActivity` inside the app, with the
same commands. It is built with the preset for Android and never on a desktop. `clients/android/build_app.sh` packs it, see [The window on Android](#the-window-on-android).

```sh
adb push <photos> /sdcard/Phausis-test/
adb shell "am start -n app.phausis/app.phausis.measure.MeasureActivity --ei sample 500 --es commands 'open 5 /sdcard/Phausis-test/a.ARW ; steady 10 0 /sdcard/Phausis-test/a.ARW'"
adb exec-out run-as app.phausis cat files/results.txt
```

| Command | What it does |
|---|---|
| `open N FILES` | Opens each photo N times, with the time of each stage |
| `copy N FILES` | Only the copy of the sensor data into graphics memory |
| `slider N SCALE PAUSE FILE` | N pictures for each control. SCALE 0.5 is half the size of the screen, PAUSE the ms from one picture to the next, 0 for none |
| `steady MINUTES PAUSE FILE` | The same for minutes, with the thermal status |
| `hold SECONDS FILES` | Opens the photos and keeps the last one, to read the memory meanwhile |
| `images`, `limit MB` | Reserves very large images; lets the program have only so much more memory |
| `files SHARED OWN`, `folder N PARENT`, `watch SECONDS FOLDER` | The core's own functions for files, in new folders below the ones given |
| `cli WORDS` | A command of `phausis-cli` |

Next to `results.txt` lie `samples.csv` with the memory, the battery and the thermal status, and `exits.txt`, which says how Android ended the app before.

### The trial of picked folders

Built, tried on the emulator and by the owner in an empty folder of the tablet. Open: `DCIM/Camera`, a card and a USB drive. Without commands `MeasureActivity` shows a page for the finger, in Hungarian. **A long press on the icon of Phausis offers it as
"Mappák próbája".** It is a task of its own beside the window. The results stand on the page and in `files/folder_trial.txt`:

```sh
adb exec-out run-as app.phausis cat files/folder_trial.txt
```

| Button | What it measures |
|---|---|
| 1. Mappa kiválasztása | Android's own dialog. The permission is kept, and each start of the page says which ones are still there and can be read |
| 2. Fájlok listázása | One query with all columns, twice, then with all subfolders (at most about 20,000 files) |
| 3. Legnagyobb nyers kép olvasása | Opening, the first MB and everything: through Java, with `pread` on the descriptor, through `/proc/self/fd`, and with the path when all files are allowed |
| 4. 1000 próbafájl készítése és listázása | Makes 1,000 files of 1 KB in the test folder and lists them |
| 5. Biztonságos mentés próbája | What happens when a name exists, 20 safe saves, and a save that is killed after each step (`SaverProvider` is a process of its own that ends itself) and then repaired |
| 6. Próbamappa törlése | The test folders in all picked folders |
| 7. Listázási módok összehasonlítása | The ways to list, five times each, in the picked folder and in the 1,000 files of button 4. It works without the permission for all files, and proves the ways with paths only without it |

**The owner's files are safe by construction.** Only `TestFolder` writes, renames and deletes. It takes names, not documents, and finds them in its own folder
`Phausis-proba-<mark>`. Each name must begin with the mark, which is random for each installation. A folder is deleted only when a new list of it is empty. Below `DCIM` and
outside of Android's own storage it refuses to work. The results name no file or folder of the owner.

**What the emulator showed** (Android 16; the internal storage and a virtual card with vfat behave the same, with and without the permission for all files):

- **Nothing replaces a file.** Creating a file with a name that exists and renaming to it both succeed, but the file is then called `proba (1).xmp` and the old one stays. No error tells it,
  so the returned document must be asked for its name. Moving to a folder that has the name is refused, and nothing changes.
- **`"rwt"` loses data.** The file has 0 bytes as soon as it is open. A kill there left an empty file.
- **`/proc/self/fd` cannot be opened** (error 13), also with the permission for all files. Libraries need the descriptor itself or our reader, not a path made of it.
- **The root of the card** cannot be picked, as documented.
- **Listing is the slow part:** about 1 ms for each file, and the second time is not faster. 1,000 files take 20 times as long as with paths.
- **Every search by name lists the whole folder.** The first version did that for each of the 1,000 files it deleted and was stopped after minutes. P5 must keep the document ids of a list.

**Safe order for saving,** which left a complete file after a kill at each of the six steps:

1. Create `x.new`, write, `fsync`, close. Check that it got this name.
2. Rename `x` to `x.old`, if there is one.
3. Rename `x.new` to `x`. Check the name.
4. Delete `x.old`.

Repair before reading or saving, when a list shows `.new` or `.old`:

| There is | Do |
|---|---|
| `x` | It is complete. Delete `x.new` and `x.old` |
| No `x`, a complete `x.new` | Rename it to `x`, then delete `x.old` |
| No `x`, `x.new` missing or not complete, `x.old` | Rename `x.old` to `x`, then delete `x.new` |
| Only an `x.new` that is not complete | The very first save was cut off. Delete it |

Phausis does it more simply and needs no mark: a temporary file is never read, only the old one gets its name back (`core/src/file_replacing.cpp`). Between 2 and 3 other programs, such as the desktop on a synchronised folder, see no `x` for a moment.
A kill does not show what a power cut or a pulled drive does: `fsync` reaches the content, but nothing reaches the renames.

| | Emulator, internal | Emulator, card | Tablet, internal | Tablet, `DCIM/Camera` | Tablet, card | Tablet, USB drive |
|---|---|---|---|---|---|---|
| 1,000 files, first and second list | 1098 and 837 ms | | 618 and 623 ms, later 525 and 509 | not offered | | |
| The same with paths | 46 ms | | 42 ms | not offered | | |
| Creating one of them | 38 ms | | 10 ms | not offered | | |
| The folder of the owner: files, first and second list | | | 31 files, 24 of them raw: 33 and 23 ms, with paths 2 | | | |
| Opening a raw file with a descriptor, with a path | 9.4 and 0.7 ms | 7.4 and 0.4 ms | 129 MB: 386 ms the first time, then 17 to 21, and 0.4. Files of 1 KB: 3.1 to 6.1 and 0.2 to 0.5 | | | |
| Reading all of it the first time | not useful | not useful | 129 MB in 59 ms with a descriptor; 53 MB in 30 ms with a path | | | |
| One safe save with searching | 110 ms | 86 ms | 51 ms, at most 58 | not offered | | |
| Creating, writing, one rename, deleting | 11, 8, 15, 12 ms | 11, 7, 10, 9 ms | 4, 2, 9, 7 ms | not offered | | |
| Creating or renaming to an existing name | " (1)" | " (1)" | " (1)" | not offered | | |
| A complete file, or none for a first save that was cut off, after each kill and repair | yes | yes | yes, all 10, twice. The page said "HIBA", because its check counted the folder of button 4 as a leftover; corrected | not offered | | |
| Permission after a new start, after pulling the drive | yes, – | yes, – | | | | |

**Can a list be faster?** Not the first one, or only by a third. Every later one can: about 10 ms instead of 900. Measured on the emulator (Android 16) with 1,000 small files in
`Pictures`, no permission for all files or for photos unless named, medians of 5 to 7 runs:

| Way | Time | Notes |
|---|---|---|
| Today's query with six columns | 930 to 1030 ms | Our own loop is 3 ms of it. The provider fills all rows before it answers, so none can be shown earlier |
| Without `COLUMN_FLAGS` | 660 to 740 ms | Asking for still fewer columns, or keeping a `ContentProviderClient`, gives nothing more |
| Four queries at once | 1470 to 1740 ms for all four | Helps with several folders, not with one. On the virtual card only 3030 |
| Only the folder's own document, for its time | 3 ms | Changes when a file is created, renamed or deleted, not when one is written in place |
| `stat` by path for 1,000 known names | 6 ms, 214 ms right after a start of Android | Gives size and time, also of `.xmp`, though `readdir` shows nothing. Seen in the source, not promised by the documentation |
| The folder opened with `openFileDescriptor(…, "r")`, read with `readdir` | 270 to 420 ms to open, 1800 to 2400 the first time, then 1.3 ms for each reading | Names only, new files included. Opening makes Android scan the folder with all its subfolders. Not documented |
| MediaStore with `READ_MEDIA_IMAGES` | 4 to 8 ms, paths 17 to 25 ms | No CR3, RWL, `.xmp` or edit files. Google Play wants a declaration |
| Paths or MediaStore without a permission | 0 files | A picked folder does not open its paths for `readdir` |

- **On the tablet** (Android 17, 1,000 files, medians): today's query 595 ms, **without flags 282**, only the ids 267, four at once 428 for all four, the folder's time 0.8, `stat` for 1,000 known
  names 6.8, the open folder 69 ms to open and 23 for each reading. The folder's time changed after a new file. The permission for all files was on, so whether `stat` works without it on this
  tablet is not known. The first opening of the 129 MB file took 386 ms, once; the reason is not known. If it is so for every photo, P5 must open the next ones early.
- **Why it is slow:** for each file `ExternalStorageProvider.isRestrictedPath` compares every folder above it with `Android/data`, `obb` and `sandbox`. That is about 30 file calls, more in deeper
  folders (four levels more cost 100 to 200 ms). It is the same in the source of Android 17. It is skipped for USB drives, so they should be faster; not measured.
- **Noticing changes:** `notifyChange` for the children, a kept cursor and a `FileObserver` on the path all told of new, changed, renamed and deleted files at once while the app ran.
- **For P5:** keep the last list with ids, sizes and times, and show it at once. Then read the folder's time and `stat` the known names. Query again, without flags, when the folder's time or a
  size or time differs, when `stat` fails, and once in the background for each folder in a session. The last one is needed because the documentation does not promise `stat`, and because
  other systems may not change the time of a folder on a card.

## What the tablet taught us

**The driver calculates wrong with small arrays in a kernel whose index is only known while it runs.** Three kernels were affected:

| Kernel | What happened | Now |
|---|---|---|
| `highlight_repair` (and `highlight_mark`, which shares its loop) | It did not compile (error -13). With only that array replaced, it gave white and wrong places | `float3` instead of `float[3]` |
| `detail_add_larger`, part of the noise reduction | **It ran and passed all tests, but was wrong.** Brightness noise was left in the picture, up to 22 of 255 steps with X-Trans | `float4` instead of `float[4]` |
| `kernel_histogram` | The sum was right, but pixels were counted in the wrong colours, because the index had 8 bits | An index with 32 bits |

- The desktop gives the same bits as before: all 247 reference images are identical.
- Other arrays work: those with a fixed index once the loops are unrolled, those shared by a group, and those of `retouch_fit`, `highlight_colours` and
  `detail_dct`. New kernels should avoid the first kind.
- An error like the second one is only found by running a kernel alone on both chips with the same input, or by comparing 16-bit pictures. Test pictures that
  only have to look right let it through.

**Pictures of the tablet and the desktop** (GTX 1080), with `IMAGE_VERSION` 19, in steps of 8 bits. Untouched, edited, with three repaired spots, and with less
exposure and more whites:

| Photo | Mean difference | Largest | Pixels above 1 step |
|---|---|---|---|
| Nikon Z 6 | 0.007 to 0.013 | 1.6 | at most 53 of 24 million |
| Canon EOS R6 | 0.007 to 0.013 | 0.8 | none |
| Fujifilm X-T2 (X-Trans) | 0.009 to 0.023 | 2.5 | at most 6,774 of 24 million, when edited |

What remains is rounding: each noise reduction kernel alone differs only in the last bits of its 32-bit numbers. Finished JPEGs differ by up to 8 steps in single
pixels, because the compression rounds once more.

**In our own code:**

- Android does not let programs make hard links in this folder, so new files could not be finished there. They now get their name with `renameat2`, which also never replaces
  another file. A hard link is only tried where that is unknown. The shared storage knows it too (A5).
- A profile is recognised by a hash of its numbers. ARM rounded them differently, so an edit from the desktop would not have found its profile on the tablet. See
  the compiler settings above.
- The file system does not tell when a file was created.

**Times seen,** started over the cable, not a measurement: one photo from the start of the program to the finished JPEG 4.4 s (Z 6), 1.9 s (EOS R6) and 4.8 s (X-T2).
The first use of a kernel costs up to 0.3 s for its compilation.

## The window on Android

`clients/android` makes the app `app.phausis` from `clients/desktop`. SDL's Java files come from the source of the same SDL version that vcpkg has built,
because SDL refuses to start with others. After `cmake` has configured the folder, this builds what is missing and packs it:

```sh
sh clients/android/build_app.sh <repository>/build/release-android E:/tools/android-debug-key
```

**To give away** there is a second variant, `app-release/Phausis-VERSION-android.apk` with its `.sha256`, or `-trial-key.apk` while there is no `release-key.sha256`:

```sh
export PHAUSIS_KEY_FILE=... PHAUSIS_KEY_ALIAS=... PHAUSIS_KEY_PASSWORD_FILE=...
sh clients/android/build_app.sh --release <repository>/build/release-android
```

- `PHAUSIS_KEY_PASSWORD` can hold the password instead of a file. The version is set when configuring, `-DPHAUSIS_VERSION=1.0.0-beta.1`.
- It has no measuring program, cannot be debugged and takes no arguments from other programs. In the manifest, `development` marks what is left out.
- **Every update needs the same key.** With another one Android refuses it, and removing the app first loses the settings, the catalogue and the edits that are not beside their photos.
- `--release` refuses a version that is no beta or final one and an app that can be debugged. With the fingerprint of the permanent key in `clients/android/release-key.sha256` it
  refuses every other key; without that file the result is named `trial-key`. Keep the file `.debug` of each release: crash reports name only places, and this has the names.
- **Sizes** in MB, 2026-12-29:

| | APK | Library in it | Library installed |
|---|---|---|---|
| Before | 22.4 | 10.6 | 26.5 |
| Only names that Java looks up are exported (`exports.map`), in both variants | 19.4 | 7.6 | 17.7 |
| Release, without the measuring program | 12.0 | 7.6 | 17.7 |

- The rest is the manual 3.0, lenses 0.6, fonts 0.4, licences 0.2, everything else 0.2. Unused code was removed before too (`--gc-sections`).
- **Not done, because it gains little:** joining equal functions (0.2 MB, and crash reports would name the wrong one), R8 (less than 0.06 MB). An uncompressed library
  (`extractNativeLibs="false"`) makes the download 10 MB larger.
- **Installing** on the owner's tablet: copy `app/Phausis.apk` to `/sdcard/Phausis-test` and tap it in the file manager. `adb install` is refused there.
- **Version:** the script gives the library the number of GitVersion, such as `1.0.0-alpha.647`, and `versionName` is what the library shows. With changed tracked files,
  or without GitVersion (`dotnet tool restore` installs it), it is the daily name, such as `0.0.0-dev (1857360)`. Two branches with as many commits have the same number.
- **`versionCode`** is the time of packing in minutes since 1970. Android refuses to install a smaller one over a larger one, and removing the app first would lose the
  settings, the catalogue and the edits that are not beside their photos. With the number of commits this would happen with every older branch. So what was packed last can always be installed. To go back to an older file, pack that commit again.
- **Files of the program** are copied from the package to the private storage once after each installation, because our libraries open them as ordinary files.
  They go into the package with `jar`: `aapt2` writes `\` into their names on Windows, and Android does not find them.
- **The window** comes and goes with the app. `Graphics::leaveWindow()` gives it back, and the next frame opens it again. Its size is the one SDL tells,
  because the driver may still tell the old one after the tablet was turned.
- **The bars of Android** are dark with light buttons, also when Android itself is light. The theme `Phausis` (`app/res/values/styles.xml`) says so, and `darkenBars()` says
  it again whenever the window comes back or turns. The colour of the bars, the window behind them and our own layout are all set to the
  dark ground, although plain Android 16 ignores the first. Android's own layer for contrast behind the three buttons is off. On the owner's tablet the bar had turned white. An
  emulator with plain Android 16 never showed that, only the layer, which was dark there. So the cause is not proven; HyperOS probably chose the colour itself. With this change the
  bar is dark there too, and the owner finds two-finger zoom and the long press good (2026-12-28).
- **Leaving the screen** ends a drag and saves at once (`Workspace::saveNow()`). An edit was still there when the app was killed 0.7 s later.
- **Fingers:** `TouchGesture` decides once for each touch, after 12 dp, whether it scrolls or moves something, and presses nothing before. A slider starts after 6 dp when the
  finger goes clearly sideways, because the owner found it slow to grab.
  A finger that rests on a slider for 0.1 s has it (`slider_hold` in the settings, from at once to 0.5 s, chosen by the owner), and then every pixel counts. In both cases the value does not jump by the way the finger had gone before. An element says with the
  attribute `touch` what a finger can move there: `sideways` for sliders, `grab` for the line of the comparison, `photo` for a photo, `free` for scroll bars and the like. With `curve` and `tool` it depends on the point. The touch code of RmlUi presses at once, which would change a slider
  whenever somebody scrolls. A pen is still a mouse.
- **Everything else a finger can grab** feels like a slider: the points and the line of the tone curve, the frame of the crop, the circles of the spots and the line of the comparison with its handle. They take hold after
  `slider_hold`, or after 6 dp in any direction, without a jump, and then every pixel counts: `PhotoTool::takeHold()` and `CurveTool::takeHold()` switch off the small way that a mouse has to go first.
  `needsOf()` in `touch_gesture.cpp` says what each target needs. A short grab is still half of a double tap, and after a tap the next hold at that place takes at least 0.3 s, so that a double tap removes a point of the curve.
- **Fingers taken away by the system** (`SDL_EVENT_FINGER_CANCELED`) take the change back, as a second finger does. Leaving the screen still keeps it.
- **Two fingers** zoom and move a photo where an element says `photo` under both of them, in the editor, the large view and with two photos (`View::pinch()`), with the limits of the
  wheel and not while cropping. Everywhere else they do nothing. The second finger takes back what the first one is just changing: a slider, a point of the curve, a crop or a
  spot. So a hand laid down by accident changes nothing, but a slider has to be moved again. After one of the two is lifted, the other goes on moving the photo.
- **A finger that rests** for 0.5 s asks `TouchInput::Gestures::hold`, which now opens the context menu; the touch layout can do something else there. Where nothing opens, lifting
  the finger is still a tap. The menu has items of 40 dp then.
- **While a slider moves** the picture has at most 1.75 megapixels (`pictureSize()`), on Android only. A slow device gets fewer, see "An older phone" above.
- **Off or explained:** deleting (no recycle bin yet), showing a file in a file manager, finding cameras and cards. A card can be chosen as a folder.
- **An emulator** with an ARM64 app and the graphics card of the computer is good for trying everything except speed, memory and the driver.
  On Linux the image `android-36;google_apis;x86_64` runs the ARM64 app. With `-gpu host` on a GTX 1080 new letters are damaged, with `-gpu swiftshader` they are right.

### Other programs, and long work

- **Exports** go to `Pictures/Phausis` unless the user chooses another folder. Android allows this without any permission, but only for files that end like pictures, also while they are written:
  `PickedFiles::temporaryName()` names them `.photo.jpg.<number>.tmp.jpg` there. Hidden files do not appear in galleries. Finished ones are given to the media scanner; in a picked folder Android does it itself.
- **Sharing** (`SharedFiles.java`): each shared file gets an address with a random number. The provider looks the number up in its own list and never takes a path from an address. It gives only reading, only
  for the program that the user chose, for a week, and not when size or date of the file have changed. At most 500 at once.
- **Long work** (`WorkTasks`, `WorkService.java`): after 2 s, or when the user leaves earlier, a service of the type `dataSync` shows progress and a button to cancel. It covers all jobs except
  measuring sharpness, which rests in the background, and the search in the dialog for learning a look. It begins with `startService()`: after `startForegroundService()` Android ends a program whose work is
  done too early. After a refusal, or the six hours of Android 15, the work goes on as before, and the service is tried again when the app returns.
- **The service holds a partial wake lock** while it is in the foreground, for ten minutes after each step at most, so the work also goes on with the screen off.
- **Exports carry no position today.** If one is ever exported, Share leaves it out by default.
- **The manual** opens in `ManualActivity`, straight from the package. The WebView gets neither JavaScript nor network nor other files. Links to the internet go to the browser.
- Tried on the emulator with Android 16 and a picked folder. Its `swiftshader` cannot export, `host` can, with damaged pictures.

**Measured inside the app** on the tablet, median, with the core alone (`MeasureActivity` is part of the app):

| | EOS R6 | ILCE-7M4 | X-T5 | GFX100S |
|---|---|---|---|---|
| First picture | 443 ms | 655 ms | 947 ms | 1.8 s |
| Finished picture | 2.8 s | 4.5 s | 6.2 s | 13.0 s |

A slider step takes 39 to 41 ms at 3200 x 2133 and 9 to 14 ms at half of that, as from the cable. The window shows its first frame 0.3 s after the start. The GFX100S opened
twice in the real app; at least 1.35 GB of the tablet stayed available. Android ended the app once (`LOW_MEMORY`) with this photo while another program calculated one of the same size.

**Still missing:** handles large enough for fingers (C1), the licences in the About page (D1).

## Little memory, and leaving the program

- **Android hardly warns any more.** Since Android 14 a program gets `onTrimMemory` only when its window disappears and when it is in the background. Android 17 also limits the
  memory of each program. So Phausis looks at `MemAvailable` itself (`system::spareMemory()`, 512 MB less than Android says) and does not wait for a warning.
- **In front,** `MemoryTasks` gives back in steps (`reliefFor()`): prepared photos, kept pictures, kept noise reduction, other photos. Never edits or the visible picture.
- **Before each heavy step** the renderer asks whether the memory is there (`Scheduler::makeRoom()`) and gives back the same things first. When it is still not enough, the screen
  shows the photo without noise reduction and sharpening, with the notice for it. An export fails with a message instead.
- **An export of another photo** may take the memory of the visible one, but only after nobody has used that for 5 s. It waits until then.
- **In the background,** after 3 s, all photos leave the graphics memory and only exports go on. Android stops the whole program some seconds later, and an export goes on after
  the return. The finished picture stays, so it is there at once after the return, and the photo is loaded behind it.
- **SDL tells these events only to a watcher,** never through the queue. While a watcher runs, `SDL_PushEvent()` of every other thread waits. `WakeUp` therefore uses
  `SDL_PeepEvents()`; before that, leaving with an unsaved edit could block the program for good.
- Windows and Linux know no such limit: `spareMemory()` is empty there, and nothing of this happens.

**Measured on the tablet** with the GFX100S, `MemAvailable` in MB:

| | Available |
|---|---|
| Before opening | 2752 |
| Lowest while opening | 947 |
| Finished picture on the screen | 2010 |
| 3 s after Home | 3200 |
| Back in the editor | 2160 |
| Lowest during its export while another photo was open | 1198 |
| The same with 870 MB taken by another program | 750 |

The driver gives back 1.2 GB within 80 ms, so the renderer looks once more after 150 ms before it says that memory is missing. With 2130 MB before opening, the photo was
shown without noise reduction, and its export failed with the message and left no file. Android ended nothing. Its own memory limit (Android 17) is off on this tablet.

## What A5 found

Measured on 2026-12-28 with `phausis-measure`, **started over the cable, with the screen off and locked**. The installation of the app was refused with
`INSTALL_FAILED_USER_RESTRICTED: Install canceled by user`. An app in the foreground gets other clocks and less memory, so times and memory have to be repeated in it.
During the measurements the two fast cores stayed at 1.0 GHz. The clock of the graphics chip cannot be read.

**Photos with blown areas got wrong pixels, other ones each time; this is repaired.** `highlight_mark` got the same image to read and to write, for which OpenCL
promises no result (`clSetKernelArg`). So did `detail_finish`; no other kernel does. Both now read a copy of 256 rows and write into the photo, strip after strip
(`strips.h` in CVLight). One `read_write` image would need `shaderStorageImageReadWithoutFormat`, which about 14 % of the Windows entries on gpuinfo.org do not have.

- Three exports as TIFF with 16 bits are the same file, with the Sony and with the GFX100S. All 247 reference images of the desktop are identical.
- Against the desktop, in steps of 8 bits:

| Photo | Mean difference | Largest | Pixels above 1 step |
|---|---|---|---|
| ILCE-7M4 | 0.010 | 51 | 1,225 of 33 million, 11 of them above 10 (before the repair 30,972 and 19,111) |
| GFX100S | 0.006 | 3.7 | 8 of 102 million |
| X-T5 | 0.009 | 1.5 | 7 of 40 million |

- The pixels of the Sony that are left are the same each time, single ones at strong edges. Their cause was not searched.
- With 102 MP it costs 23 MB, and about 60 ms of the 13 s until the finished picture: `detail_finish` 36 to 73 ms, `highlight_mark` 275 to 302 ms (median of 3).
- **Since then it costs less than before the repair.** `highlight_mark` works only near clipped pixels and is left out for a photo without any. Moving the
  sharpening slider copies and marks nothing, because the marks are kept with the reduced noise; only the brightness goes through a strip. All pictures are the
  same bits as with the copies, on both chips. Medians in ms: with the undefined results, with the copies, and now:

| | GTX 1080, ILCE-7M4 | GTX 1080, GFX100S | Tablet, ILCE-7M4 | Tablet, GFX100S |
|---|---|---|---|---|
| `highlight_mark` for the finished picture | 36 / 39 / 6 | 110 / 120 / 0 | 91 / 110 / 25 | 277 / 311 / 0 |
| `detail_finish` | 3 / 7 / 7 | 10 / 19 / 19 | 15 / 33 / 32 | 37 / 79 / 79 |
| Until the first picture | 265 / 270 / 238 | 753 / 765 / 652 | 651 / 680 / 555 | 1862 / 1914 / 1480 |
| Until the finished picture | 755 / 770 / 708 | 2200 / 2231 / 2000 | 4546 / 4626 / 4402 | 13279 / 13069 / 12507 |
| A step of the sharpening slider, without drawing | 49 / 56 / 15 | not kept, see below | 118 / 150 / 31 | not kept |

- The GFX100S has no clipped pixel. With a large white sky (EOS, 24 MP, GTX 1080) `highlight_mark` still needs 22 ms instead of 26, and the slider 11 instead of 36.
- With 102 MP the reduced noise is too large to be kept, so each change of the sharpening does the whole detail work again: 1.4 s and 11 s.

**Opening** in ms, the file read from the storage each time, median (worst) of 10, with 102 MP of 6:

| | EOS R6, 20 MP | ILCE-7M4, 33 MP | X-T5, 40 MP | GFX100S, 102 MP |
|---|---|---|---|---|
| Decoding | 120 (126) | 142 (145) | 218 (245) | 386 (397) |
| Colour fringes | 83 (95) | 123 (134) | none | 311 (338) |
| Copy and demosaic | 201 (209) | 320 (341) | 604 (635) | 954 (972) |
| First picture | 25 (26) | 39 (41) | 36 (39) | 92 (97) |
| **Until the first picture** | **453 (494)** | **663 (684)** | **907 (940)** | **1814 (1869)** |
| Noise reduction | 2433 (2494) | 3852 (3871) | 5298 (5403) | 11361 (11439) |
| **Until the finished picture** | **2892 (3017)** | **4558 (4706)** | **6245 (6328)** | **13146 (13220)** |
| First picture, new program, 5 times | 478 (522) | 653 (674) | 907 (946) | 1840 (1875) |
| First picture, kernels not compiled yet, 3 times, worst | 1254 | 1210 | 1855 | 2821 |

**Slider** in ms, ILCE-7M4 with a camera look, 200 pictures each without a pause, median (worst):

| | 3200 x 2133 | 1600 x 1067 |
|---|---|---|
| Exposure | 42.6 (46.0) | 11.2 (18.7) |
| Shadows | 43.6 (49.6) | 11.2 (15.1) |
| Curve | 44.4 (48.5) | 11.0 (14.4) |
| Temperature | 44.0 (50.5) | 14.3 (26.9) |
| Above 16.7 ms | all | 1 of 200, with temperature 47 of 200 |

No setting stays below 8.3 ms. The desktop needs 6.5 ms (NVIDIA) and 11.3 ms (Intel) for the full size. Without the histogram and in one piece instead of four strips the
full size takes 32 ms instead of 37 (3 times each).

**After ten minutes without a pause** the slider went from 42.4 to 44.2 ms (4 % slower), the first picture from 654 to 821 ms (26 %, 3 times each) and the finished one from
4.5 to 4.9 s. The surface went from 35.4 to at most 44.4 °C, the battery from 30.4 to 36.9 °C, and the thermal status stayed 0. The battery lost 192 mAh, about 2 %, although
the cable was charging it.

**Memory** in MB, the peak of the program with its graphics memory: 592 (R6), 841 (7M4), 2181 (GFX100S), an export of the GFX100S 2162. About 3540 were free
before. Three photos in a row give the memory back each time. With less address space Phausis leaves out the noise reduction or ends with "not enough graphics
memory"; only with 300 MB more than at the start did a library of Android end the program. **Not tried:** a large photo on the screen while another one is exported, about 4 GB by estimate.

**Files in the shared storage**, with the functions of the core:

| Operation | Result |
|---|---|
| Edit beside a photo; replacing in one step, 300 times while another thread reads | Works, never missing or half written |
| Export as JPEG and TIFF without replacing | Works with `renameat2`. Hard links are refused there |
| Renaming, moving inside, to the private storage and back | Works, the edit comes along, the photo keeps its bytes |
| Changing only upper and lower case of a name; names with `:` or `?` | Refused, nothing is lost |
| Deleting a photo | Refused: there is no recycle bin on Android. It needs one of its own |
| Changes in a folder | Seen when the folder is read again. Nothing reports them by itself |
| 1,000 photos as the gallery lists them, 20 times | 205 ms (222), in the private storage 7 |

All tests of `rawio` pass there. Of 18 tests of `core` one fails, `ToAnotherDrive.OnARealDisk`, because this storage has no write protection. Power loss, a card
reader and the permission of an app were not tried.

**Ideas for speed:** half the size while a finger moves (42 to 11 ms), no histogram during the movement and one strip (about 5 ms).

## Not planned now

- A phone layout. It would grow out of the touch layout.
- iPad and iPhone. They have no Vulkan of their own.
- A synchronisation of our own. Another program does it.
- Pen pressure.
- A camera by cable. That part exists only for Windows and would be new code in Java or Kotlin.

## Risks

| Risk | What we do |
|---|---|
| The driver has errors with our kernels | A4 found three and they are repaired. A fourth, found in A5, was an error of ours and is repaired. Another chip or a new driver can have others: the GPU tests and the comparison of 16-bit pictures run again there |
| Google Play refuses the permission for all files | Direct download first, picked folders for the store |
| The same photo is edited on two devices | As today: Phausis does not overwrite an edit that it has not read. The other one is shown, and its own becomes a step to undo. A second edit file made by a synchronising program is never deleted |
| Exports fail on cards and shared storage, because they may know neither `renameat2` without replacing nor hard links | The shared storage of the tablet knows `renameat2` (A5). Cards are open until B3a, and older versions of Android were not tried |
| Some code only fails while it runs, because it was never used on this system | The unit tests pass on the tablet. The window follows in B1 |
| Two layouts drift apart | One list of actions and the test for it |
| The desktop version stands still meanwhile | The packages are small, and only A3 and the E packages change shared code before the decision, and the desktop gains from them too |

## From the tablet to the desktop

| Way | What is needed |
|---|---|
| USB drive | The app writes to it, photos and edits together. B3a tries it |
| Synchronised folder | Nothing on the desktop. Two edit files after a conflict are both kept |
| Cable | On Windows the tablet appears like a camera. To check: whether the import takes the edits along with the photos. If not, that is added to it |

## Still open

- **Everything else a finger can grab feels like the sliders** (asked for by the owner, 2026-12-28; built 2026-12-29, see "The window on Android"). The setting is now called "Hold to grab"
  ("Megfogás ujjal"). Curve points and spots were tried with simulated fingers in the layout of the computer, but neither the comparison line nor a curve point by one pixel. The owner still has to try on the tablet:
  - A point of the tone curve, the frame and corners of the crop, a spot and the line of the comparison: whether 0.1 s is right for them too, and whether a hand laid down moves something too easily.
  - A finger that lets go can move the point by its last pixel or two. Sliders do the same.
  - Scrolling the panel from an empty part of the curve, and the double tap that removes a point.
  - A finger that rests on the circle of a spot takes it and no longer opens the menu. Beside the circles the menu still opens after 0.5 s.
- The paths of a card reader or USB drive on the tablet: connect one and look again.
- Sample files: one of the tablet, and daylight photos of the Galaxy S25. Two from Expert RAW and one from the Pro mode are there, all taken indoors.
