# Plan: PixelLight on Android tablets

Written on 2026-12-28 and changed after a review on the same day. Nothing is built yet.

## Goal

PixelLight opens, develops and sorts raw photos on an Android tablet, with an interface made for fingers. The photos come from a camera, a card or
the tablet itself. It gives the same pictures as on the desktop and is careful with the battery.

Tablets come first. A phone version comes later and gets its own layout.

## Decided by the owner

- **Two layouts, one core.** Desktop and touch are designed separately, because people use them differently. Everything below the layout is shared.
- **Zero copy** is a goal on Android too: no copy wherever the processor and the graphics chip share their memory.
- **Direct download first**, Google Play later.
- **The photos** come from the tablet itself, from phones that save raw files, for example Samsung, and perhaps from a USB drive. A camera by cable is not needed.
- **Edits made on the tablet appear on the desktop.** They lie beside the photos, so they travel with them.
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
| Compiled so far | Only for Windows. The Linux version is being made on a branch of its own, and is merged first, because Android can use a part of its fixes |
| Processor | No code for Intel or AMD processors, so ARM needs no rewrite. `char` has no sign on ARM, so it is compiled with `-fsigned-char`, as on the desktop |
| C++ library of the NDK r30 | Small samples compile with `append_range`, `std::jthread`, `std::expected`, `std::format` and `from_chars` for floats. **Missing:** time zones (`camera_source.cpp`, `problem_report.cpp`, `zip_file.cpp`) and `clock_cast` (`camera_source.cpp`, `photo_order.cpp`) |
| Kernels | Finished SPIR-V files. Nothing has to be compiled for the tablet, but its driver has to accept them |
| Needed from the graphics chip | Vulkan 1.2, 8- and 16-bit integers and buffers, writing images of any format, linear filters for 32-bit values (`missingFeature()` in `napalm_Vulkan`). Also needed but not checked at the start: `robustBufferAccess`, and `timelineSemaphore` for the window |
| Files | `core::FileSystem` is an interface, so another one can stand behind it. But it promises to replace a file in one step, a recycle bin and real paths. SQLite, `rawdecode`, `rawio`, the lens and look files open files past it |
| System | `clients/desktop/src/system` holds what differs: windows, title bar, folders, file browser, colours of the screen, power |
| Interface | RmlUi documents and styles in `clients/desktop/ui`. All sizes are already in `dp`, and fingers already reach RmlUi. `Ui`, the dialogs and the checks look up about 140 elements by their id in one main document. Its files are read from beside the program, but in an app they are inside the package |
| Libraries | Those of `vcpkg.json`. vcpkg has a triplet for Android on ARM. `dng-sdk` is our own port and was never built for it |

[A report](https://vulkan.gpuinfo.org/displayreport.php?id=39709) for the Adreno 830 has every feature that is needed. It comes from Linux in a
virtual machine, not from the driver on the tablet, so it proves nothing yet. It allows at most 1 GiB in one piece, which no code checks.

## Questions that decide everything

Each has a test, and the later packages wait for it.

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

The first version uses the permission for all files, because it is a direct download. Picked folders are needed for the Play Store. B3 measures early how
slow they are, because this could change the gallery, which must then live without the promises of `core::FileSystem` in the table above.

### One way to read photos

A reader needs only three things: the size, a piece from any place, and a name for messages. `rawdecode::Reader` is already nearly that, but only inside
`rawdecode`, and the DNG SDK, the JPEG reader and the lens and look files open paths themselves. So:

- `core::FileSystem` gets `open()`, which returns such a reader. All readers of photos take it instead of a path.
- Behind it stands a path on Windows, Linux and Android with the permission for all files, an open file that Android hands over for a picked folder, and
  a block of memory in tests. iOS would be one more.
- The names of photos stay a value that only `core::FileSystem` understands. The gallery and the edits do not take them apart.
- Writing goes the same way: edits, exports and copies ask `core::FileSystem`. Where a file cannot be replaced in one step, the new one is written and
  checked first, and the old one removed last.
- It is made on the desktop first, where every test exists, and must not make opening a photo slower.

### Raw files of phones

PixelLight only opens DNG files with an ordinary Bayer pattern (`bayerPattern()` in `dng_photo.cpp`). Samsung's Expert RAW saves finished colours for each pixel
(linear DNG), on newer phones compressed with JPEG XL, and users report the same for the Pro mode. **Such photos are refused today, on the desktop too.**
They need a way past the demosaicing, and noise reduction and colours that suit them. The DNG SDK is already built with JPEG XL. This is a package of its own (E1) and
starts with real files from the phones and the tablet.

The catalogue, the thumbnails and the settings lie in the private storage of the app. SQLite works there as usual. They are lost when the app is removed; the
edits beside the photos are not.

Also to find out: what happens to edits when the photos lie on a card that can only be read, and whether a card reader gives ordinary paths. The documents of Android
contradict each other there, so A1 tries it.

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
  copied, so it always works. All this is in the Vulkan layer (`borrowMemory()`), and nothing above it knows the system. A1 shows whether the tablet has it. If not, the decoder can write straight into
  memory that Vulkan reserved and both can use. That needs no extension, but **it does not exist yet** and would be a package of its own.
- Mobile chips draw in tiles. Multisampling that never leaves the tile costs little there, so the way the window is drawn is measured again and not
  taken over from the desktop.
- Nothing is drawn at rest. While a finger moves, one frame for each new picture.
- Measured: time of a slider step, time to open, memory, and charge used in a fixed time of editing.

## Steps

| # | Package | Depends on | Finished when |
|---|---|---|---|
| A1 | Read the tablet over the cable: Android version, features, extensions and memory of Vulkan, paths of a card reader | Tablet connected | The list is in this plan |
| A2 | Libraries for Android on ARM into `E:\vcpkg` | | All of `vcpkg.json` build, first of all `dng-sdk`, with 16 KB pages |
| A3 | Fixes for other systems: the Linux branch, time zones and file times without the missing parts of the library, `glslc` of the computer that builds | Linux branch merged | Everything except the window compiles for Android |
| A4 | The core as a program without a window, started over the cable, with the unit tests | A1, A2, A3 | The tests pass on the tablet, and a raw photo becomes a JPEG that matches the desktop |
| A5 | The same in a small app without an interface, in the foreground: time, memory, warm tablet, largest photo | A4 | Questions 1 to 3 are answered |
| **Decision** | Go on, change the plan, or stop | A5 | The owner decides |
| E1 | Linear DNG files of phones, for the desktop too | Sample files | Photos of the owner's phone and tablet open and look right |
| E2 | One way to read photos, on the desktop | G2 and the Linux branch merged | Nothing opens a photo by its path past `core::FileSystem`, and opening is as fast as before |
| B1 | The window: rotation, pace of the frames, resources from the package, the present desktop layout | A5 | The editor runs on the tablet with a mouse, in both directions |
| B2 | Going to the background and back, saving at that moment, permission | B1 | A change made just before switching to another program is there after a new start |
| B3 | Files: a trial with picked folders and with cards, times for 1,000 photos | A5, E2 | It is decided how the gallery gets its photos |
| C1 | Design of the touch layout, on paper, tried by the owner | A5 | The owner agrees with the editor and the gallery |
| C2 | What both documents must offer, and checks that run with either | C1 | The checks pass with the desktop layout as before |
| C3 | Touch layout: editor | B2, C2 | A photo can be developed without keyboard and mouse |
| C4 | Touch layout: gallery and large view | B3, C3, G2 of the [gallery plan](gallery-plan.md) | A shoot can be sorted with fingers |
| C5 | Import from a card, export, sharing, notifications | B3 | Photos come from the card and go to other programs |
| D1 | Release: signing, store or direct download, licences, manual, problem reports | C4, C5 | Beta users can install it |

A4 comes before any window, because it needs the least work to find errors in the driver and in our own code. It says nothing about speed, memory or
permissions: a program started over the cable is not treated like an app. That is why A5 follows.

## Not planned now

- A phone layout. It would grow out of the touch layout.
- iPad and iPhone. They have no Vulkan of their own.
- A synchronisation of our own. The user copies the folder or lets another program synchronise it.
- Pen pressure.
- A camera by cable. That part exists only for Windows and would be new code in Java or Kotlin.

## Risks

| Risk | What we do |
|---|---|
| The driver has errors with our kernels | A4 and A5 find out before the interface costs anything |
| Google Play refuses the permission for all files | Direct download first, picked folders for the store |
| Edits come from two devices at the same time | Decided in B3: which one wins, and that the other is kept |
| The Linux branch and the gallery change the same files | The gallery goes into `devel` first, then the Linux branch |
| Some code only fails while it runs, because it was never used on this system | The unit tests run on the tablet in A4 |
| Two layouts drift apart | One list of actions and the test for it |
| The desktop version stands still meanwhile | The packages are small, and only A3, E1 and E2 change shared code before the decision, and the desktop gains from them too |

## Questions for the owner

1. Which phone do the raw photos come from? One or two sample files of it and of the tablet decide how E1 is made.
2. How should photos and edits get from the tablet to the desktop: by cable, a USB drive, or a synchronised folder?
