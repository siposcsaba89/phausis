# Plan: ready for a second layout and for picked folders

Written on 2026-12-28 from the code of `devel` (e0ae20e). Nothing was built or run for it; the counts come from searches of the source.

**State:** T1 is done (2026-12-28), see "Layouts" in [implementation-notes.md](implementation-notes.md).

**Wishes of the owner since then:** at most three layouts: computer, tablet, later phone. Smaller wishes become settings inside a layout. Every device can
choose its layout: "automatic" or a named one, so a tablet with a monitor, a mouse and a keyboard can use the one for computers. The setting appears in
the window together with the second layout.

## 1. What stands in the way of a second layout

Already shared, so it is not written twice:

- **Values:** one struct and one data model (`logic/window_content.h:46`, bound in `app/ui.cpp:285`).
- **Actions:** one table (`logic/actions.h:108`).
- **Events:** 25 callbacks (`app/ui.cpp:306-421`).
- **Dialogs and menus:** made from data (`app/dialogs.h:85`).
- **Loading another document:** `Application::reloadWindow()` (`application.cpp:375`) already does it, and the views attach again (`Explorer::moveTo`, `GalleryView::moveTo`, `forgetElements`).

What is in the way:

| # | Problem | Where | Today it would |
|---|---|---|---|
| a | One document is fixed, and the two tests of the UI files read it by name | `ui.cpp:18`, `ui.cpp:183`, `tests/test_window.cpp:108`, `tests/test_texts.cpp:41` | leave a second document unchecked: texts, actions, icons |
| b | Ids and classes that a document must have are spread over 14 files and written down nowhere. `main.rml` has 57 ids, the checks in `dev/` use all of them | `ui.cpp:425-436` (16, checked); `folder_view.cpp:51-55`, `large_view.cpp:237-240`, `side_by_side_view.cpp:399-412`, `file_tasks.cpp:140,146,178`, `application.cpp:1459`, `gallery_view.cpp:67-69` (templates taken by position) | crash or do nothing without a message. Not checked before use: `ui.cpp:539` (`help`), `:631` (`search`), `:665` (`.settings`), `folder_view.cpp:53` |
| c | Sizes that RCSS and C++ must agree on are constants in C++ | `gallery_view.cpp:18-26`, `gallery_view.h:35-36` (and again in `main.rml:344`), `folder_view.cpp:15`, `folder_view.h:20-22`, `day_headings.h:16`, `dialogs.cpp:20-30`, `dialog_tiles.cpp:14-17` | be written twice, or larger cells and rows overlap in the lists that C++ places |
| d | Fingers are one mouse. Other fingers are thrown away, and there is no long press | `touch_input.cpp:31-33`, `touch_gesture.h:17-33` | give no zoom with two fingers and no context menu |
| e | 50 of 120 actions have no button, only a key or the context menu (`recycle`, `rename`, `rate_0` to `rate_5`, `pick`, `ungroup`, `search`, all `go_*` and `select_*`) | `logic/actions.h`, against `act('…')` in `main.rml` | be unreachable. Selecting needs Ctrl and Shift (`gallery_view.cpp:523-564`). About 100 tips appear only under a mouse (`ui.cpp:560-582`) |
| f | The checks in `dev/` (31 files) find elements 238 times by selector, press keys 414 times, right-click 21 times, and use the actions directly twice | `dev/script.cpp:176-246` | not run with a touch document, as C2 asks |

Smaller than it looks:

- **Sliders:** `Editor::pressSlider` (`logic/editor.cpp:164`) already moves relative to the finger when the press is inside `half_thumb`. A touch document only has to pass a large value in `Ui::press` (`ui.cpp:479`) to get "drag anywhere on the row".
- **Zoom:** `View::zoomBy` at a point exists (`application.cpp:1803`), so two fingers need no new logic.
- **Two sizes of shared elements:** RmlUi 6.3 has `Context::ActivateTheme`, and the style sheets already use `@media`. A theme block in `controls.rcss` and `dialogs.rcss` should do, but this was not tried.

## 2. What stands in the way of picked folders

46 lines in 17 files give a path to the system past `core::FileSystem`, where the path can be a photo folder of the user. Another 51 lines touch only private or program files and stay as they are: log, kernel cache, SQLite, settings lock, `ui`, texts, profiles, lenses, own looks. The implementation itself, `file_system.cpp` and the recycle bins, is not counted.

| Group | Lines | Where |
|---|---|---|
| Reading a photo | 7 | `rawio/src/failure.cpp:28,49,52` (`openForReading`, 7 callers in `photo_files.cpp` and `look_reader.cpp:32`); `rawdecode/src/reader.h:42` and `rawdecode.cpp:213` (from `native_photo.cpp:174`); `dng_photo.cpp:136` takes the open file |
| Writing an export or a look | 10 | `rawio/src/file_writer.cpp:55,98,125,168,175,197`; `jpeg_files.cpp:20,31`; `clients/cli/src/run.cpp:226,248` |
| Questions of the clients | 9 | `application.cpp:210,577,617`; `logic/editor.cpp:80`; `logic/gallery.cpp:299,336`; `logic/photo_listing.cpp:201`; `cli/src/run.cpp:102`; `clients/android/src/main.cpp:51` |
| Folder tree, drives, watching, file manager | 10 | `system/folders_windows.cpp:23,83`; `folders_linux.cpp:25,39`; `folder_watcher_linux.cpp:110,131,167`; `folder_watcher_windows.cpp:57,151`; `file_browser_windows.cpp:47`. Android compiles the two Linux files |
| Cameras and cards | 10 | `core/src/import_places_linux.cpp` (8), `import_places_windows.cpp` (2). Android answers "none" |

Three more things that the count does not show:

- **Eight private file systems.** `core::DiskFileSystem` is made on the spot for photo folders at `photo_listing.cpp:34,115,128,161,206`, `application.cpp:194`, `cli/src/run.cpp:346` and `mcp/src/main.cpp:160`. Another one given to `Program` (`common/src/program.cpp:75`) would not reach them.
- **The picker throws the document away.** `MainActivity.java:160-172` (`pathOf`) turns the picked tree into a path, and `folder_dialog_android.cpp:21` reports "the chosen place has no path" otherwise.
- **The problem report** is written with `std::ofstream` (`common/src/zip_file.h:31`) to `Download` (`clients/android/src/main.cpp:42`). Picked folders cannot give that folder.

## 3. Steps

Each step is merged alone. T is for touch, P for picked folders.

| # | What | Why now | Files | Checked by | Size | Needed for |
|---|---|---|---|---|---|---|
| T1 (done) | **A layout is a value, with one list of what a document must offer.** New `logic/layout.h`: `Layout`, its folder (`ui`, `ui/touch`), the ids that code uses, and for each layout the actions it does not offer, each with a reason. `Ui` loads the document of the layout and checks the ids in one place. `StartOptions::layout`, `--layout=`. The two tests of the UI files go through all layouts and enforce the rule of section 5 | It is C2 in small. Without it the first touch document is unchecked | `logic/layout.h` (new), `app/ui.cpp`, `ui.h`, `application.h`, `start.cpp`, `tests/test_window.cpp`, `tests/test_texts.cpp`, `CMakeLists.txt` | `ctest -R "UiFiles\|TextFiles"`, and one start of the window | small | C3, C4 |
| T2 (done) | **Long press and two fingers.** See `android-plan.md`. `TouchGesture` gets a long press and a second finger. `TouchInput` gets two more callbacks. `openContextMenu` takes a point. Two fingers call `shownView().zoomBy()` and `pan()` | It does not depend on the design, and it makes the present layout usable on the tablet (B1 is being tried) | `logic/touch_gesture.*`, `app/touch_input.*`, `application.cpp` (`connectTouch`, `openContextMenu`), `tests/test_touch.cpp` | `--gtest_filter=Touch*`, then the owner's hand on the tablet | medium | C3 |
| T3 (done) | **The lists take their sizes from the document.** Each view reads its sizes from attributes of its own element, with today's numbers as the default, so `main.rml` does not change | Only when C4 starts. The editor (C3) does not need it | `gallery_view.*`, `folder_view.*`, `day_headings.*`, `dialogs.cpp`, `dialog_tiles.cpp` | `pixellight_dev --check-gallery` once | small | C4 |
| P1 (done, see below) | **One file system for photo folders, and a test that counts.** The eight private `DiskFileSystem` and the nine questions of the clients use the one of `Program`. `FileSystem` gets "is this a folder". A new test searches the source for direct access outside a list of allowed files | It is on the desktop, away from the design, and it makes "nothing past `core::FileSystem`" (E2) a number that only goes down | `photo_listing.cpp`, `gallery.cpp`, `editor.cpp`, `application.cpp:194-217,572-625`, `core/file_system.*`, `cli/src/run.cpp`, `mcp/src/main.cpp`, one new test | The new test, and `--gtest_filter="Folder*:Gallery*:Files*"` of `desktop_tests` | small to medium | P3, P4, P5 |
| P2 (built, to be tried on the tablet) | **The trial of B3b, and the dead packing goes.** Commands in `MeasureActivity` time a picked tree: list 1,000 photos, open one, write an edit under another name and rename it; on the internal storage, a card and a USB drive. Remove `clients/android_measure/build_app.sh` and its manifest | It decides whether the gallery must change and how large P5 is. No shared code | `clients/android_measure/app/…/MeasureActivity.java`, `clients/android/build_app.sh`, `docs/android-plan.md` | On the tablet, by the owner. Numbers go into `android-plan.md` | small to medium | P5, decision 2 |
| P3 (done, see below) | **Readers** (first half of E2). The interface with size, a piece and a name goes into `model`. `FileSystem::open()` returns one, `rawio::PhotoFiles` gets the opening function. The DNG SDK reads through it; JPEGs are decoded from memory | After P1 | `model` (one header), `core/file_system.*`, `rawio/src/failure.*`, `photo_files.cpp`, `native_photo.cpp`, `dng_photo.cpp`, `look_reader.cpp`, `common/src/program.cpp` | Tests of `rawio`. Reference images once at the end. Time to open, because the plan forbids it to get slower | medium | P5 |
| P4 (done, see below) | **Writers** (second half of E2). Also the pictures that the command line writes with `--output`. Exports and looks are written through the file system, also where a file cannot be replaced in one step. A TIFF goes back to its start, which `core::NewFile` cannot do yet | After P3, same files | `rawio/src/file_writer.*`, `jpeg_files.cpp`, `look_writer.cpp`, `core/file_system.*`, `core` export, `cli/src/run.cpp` | Tests of `rawio` and of the export in `core`, plus one new test with a file system that cannot replace. Never skipped: it writes the user's files | medium to large | P5 |
| P5a (done, see below) | **The shared part of P5.** Edits are saved safely where nothing can be replaced in one step, and what a crash has left there is found again | It is on the desktop and needs no tablet | `core/src/file_replacing.*` (new), `file_saver.cpp`, `file_system.*`, `edit_files.*`, `file_changes.cpp` | Tests of `core`, with a crash and a failure at each step | small | P5b |
| P5b (first part done, see `android-plan.md`, "Picked folders in the app") | **Picked folders on Android** (B3b). Done: the file system for made-up roots, picking, the folder tree, reading again when the app returns. Left: the remembered list, reading lists in the background, the problem report by sharing, a recycle bin | Last | `clients/picked`, `clients/android` (C++ and Java), `system/folders_android.cpp`, `folder_dialog_android.cpp` | The tests of `core` for files against it on the tablet, and the owner's folder without the permission | large | D2, and D1 by decision 2 |

**What P1 made different from this plan:**

- `Program` gets the file system instead of making it, because the command line, MCP and the window need it before there is a `Program`. Each program makes one: `run()` of the command line, `runServer()` of MCP, and `StartOptions::files` for the window. Android can put another one there.
- There was a ninth private one: the problem report reads the photo and its edits. It gets the file system of the program now. Only its ZIP file is still written directly.
- The question in `clients/android/src/main.cpp` was changed too. The folder tree (`system/folders_*.cpp`) was not: it is in the group of P5, and it stops after 1,000 entries, which `FileSystem` cannot do.
- `clients/common/tests/test_file_access.cpp` has the list of what is left, with the step that removes each. It replaces the counts in section 2. A smaller number must be written into the list, so it cannot grow again. It searches for names of functions, so it does not see a path given to another library, or `std::filesystem::absolute`, which `explorer.cpp` and `start.cpp` use and P5 must look at.

**What P3 made different from this plan:**

- The interface is `model::FileReader` in `model/file_reader.h`: size, name, and `read(offset, piece)`, which returns fewer bytes only at the end of the file. It has no position, so
  threads can share one without a lock. Windows still reads for them one after the other, so whoever wants to read side by side opens the file twice. Today each call of
  `PhotoFiles` opens its own reader, and only once; before, a raw file was opened twice.
- `rawdecode` does not use `model`, which would bring `color` and Eigen with it. It has its own small `rawdecode::Source`, and `native_photo.cpp` connects the two. `RawFile` cannot open a path
  any more. `rawdecode::openSource()` does that for the C interface and the example, so `file_source.cpp` stays in the list of `test_file_access.cpp`.
- **All looks** are read through the opening function, also those of the program and the user, because one function reads them all. So the file system for Android must know
  ordinary paths beside picked folders. The lens data is still read directly.
- `core::opener()` makes the opening function from a file system.
- The errors are the same, with rare exceptions on Windows, because `core` sorts the system errors differently from the C library. A drive without a card gives "cannot open the file" and not
  "no permission to read the file". When a drive fails in the middle of a JPEG, the error is "cannot read the file"; before, the JPEG counted as damaged or was shown in part.
- Opening did not get slower. Reading and decoding the samples, before and after, files in the memory of Windows: CR2 145 and 135 ms, compressed RAF with 40 megapixels 96 and 79 ms, with
  102 megapixels 225 and 168 ms, DNG 186 and 184 ms; a JPEG at half size or larger 42 and 40 ms. The stream of the C++ library had read in pieces of 4 KB. All 247 reference images are identical.

**What P4 made different from this plan:**

- The interface is `model::FileWriter` in `model/file_writer.h`: append, write the start again (for TIFF), finish. A file has its name only after `finish()`; without that nothing is left of it.
  `core::saver()` in `core/file_saver.h` makes the function for it from a file system. `rawio` has no code for the system any more, only its own words for the errors.
- The safe writing is there once, above `core::FileSystem`: a temporary name with a random part, everything on the disk, then `rename()` for a new file or `replace()` for an old one.
  So a file system for Android only has to give the small steps.
- **Where nothing can be replaced in one step,** `FileSystem::replacesInOneStep()` says no. Then the old file gets the name `x.pixellight-old`, the new one gets its name, and the old one goes.
  When a crash leaves only the old name, the next save of the same file gives it back first. An export has no mark that shows whether it is complete, so the old file comes back and not the new one.
- The choices and the files of the user's looks in the program's own folder go the same way, because the same code writes them.
- New on the way: the command line writes `--output` under a temporary name too, so a crash leaves no part of a picture. A large export is brought to the disk every 16 MB and not only at the end.
  On Linux, `rename()` of the file system now uses `link()` where the system cannot rename without replacing, as `rawio` did. Only where links do not work either, it looks first and then renames.
  A small program tried the saving on Linux with GCC, also on a full disk and on a drive without `RENAME_NOREPLACE`. The changed files of `core` and `rawio` were checked with the compiler of the NDK.

**What P5a did:**

- The safe order is there once, in `replaceFile()`, for exports and for `writeInOneStep()`. Edits: write `x.tmp` and bring it to the disk, rename `x` to `x.pixellight-old`, rename `x.tmp` to `x`,
  remove the old one. On ordinary drives it is still one step.
- **Edits need no mark that they are complete,** other than `android-plan.md` says. A temporary file is never read, and the old edit loses its name only when the new one is completely on the disk.
  So `x` or `x.pixellight-old` is always a whole edit. A crash in the middle gives the old edit back, as on ordinary drives. The format of the edits did not change.
- **Reading only gives a name back** (`bringBack()`): it renames `x.pixellight-old` to `x` when there is no `x`, and never replaces or removes anything. When that happens between two steps of a
  save, the save notices it and starts its steps again, three times at most. Only saving removes a left old file.
- Lists look for it in the names they have read anyway, so they ask the disk nothing more. This works on all systems, because a card from the tablet can come to a computer.
  Loading an edit asks once more, only when there is no edit beside the photo.
- An old file left beside a finished one goes along when its photo is moved or recycled, so it cannot become the edit of another photo.
- `replacesInOneStep()` gets the file, because one file system has picked folders and ordinary paths.

**What P5b must know:**

- `rename()` must give AlreadyExists when the name is taken. Android gives the file the name "name (1)" and no error, so P5b must look at the returned name and take the step back.
  `createFile()` has the same rule. `NewFile::rewriteStart()` needs a descriptor that can go back. A missing file must give NotFound, also in `rename()`. `write()` must write over a left
  `x.tmp` and not make "x.tmp (1)".
- `replacesInOneStep()` must be true for the program's own folders. Presets, settings and lists there have no repair before reading.
- `exists()` is asked several times for each save, so it must use the kept document ids and not search the folder. They must follow each rename.
- In a folder where nothing can be written, a left `x.pixellight-old` stays as it is and is not shown.
- **The remembered list** belongs below `core::FileSystem`, into the one for Android, because only there listing is slow. It keeps for each folder its time and for each file the name, id, size and
  time. It needs a small interface of its own with two functions, `load(folder)` and `save(folder, list)`; a new class of `catalog` on top of its private `CacheFile`, as `PhotoCache` is, can hold it in the cache folder. `fileNames()` and `listFiles()` answer from it at once.
  Checking it runs on a worker and tells a difference as a change of the folder, the way the folder watcher does, so the gallery needs nothing new. Each write, rename and removal of our own changes the list too.
  Before a save the edit itself is read and never the list.

Order by use for touch: T1, T2, then C3 itself; T3 before C4. C3 adds files (`ui/touch/*`), texts and perhaps fields in `window_content.h`.

**At the same time, in three working folders:**

| Lane | Steps | Fights over |
|---|---|---|
| Touch | T1, T2, T3, C3 | `application.cpp` with the files lane: T1 changes line 184, P1 lines 194-217, so one small conflict by hand. `clients/desktop/CMakeLists.txt` (list of files). `ui/texts/*.json` with every feature that adds a text |
| Files on the desktop | P1, P3, P4, one after the other | Among themselves `core/file_system.h`, `rawio`, `program.cpp`, so not in parallel |
| Android | P2, later P5 | `clients/android/build_app.sh` and `MainActivity.java` between P2 and P5. `docs/android-plan.md` with everybody, so each lane writes only its own section |

## 4. What should not be cleaned up

| Suspicion | Verdict |
|---|---|
| `application.cpp` does too much and most features touch it | **Half right, and no reason for a split.** 22 of the 47 commits since 2026-12-24 touched it, 11 of them with at most 6 lines. The five large ones (30 to 48 lines) were new views of the whole window and the first touch code. T1 and T2 need about 30 lines in it. A split would conflict with every open branch and help neither work |
| The two `main.cpp` repeat the start | **Wrong.** About 10 lines of 27 and 61: the loop over the options and the function that makes the renderer. The rest is in `start.cpp` |
| The two `build_app.sh` repeat the packing | **Right, but the answer is to delete one** (P2). About 12 lines are the same. `clients/android/build_app.sh:28-30` already packs `libmeasure.so` and `MeasureActivity` into the app |
| `android_measure` may no longer be needed | **The folder is needed, its own app is not.** Keep `src`, the cable program and `MeasureActivity.java`: P2 needs them. Lost with the script: an app with its own private storage, and the tests of `core` and `rawio` inside an app (`build_app.sh:18-20`). The second is three lines in the other script if B3a wants it. Measuring inside the real app shares its settings, catalogue and data lock |
| The name `clients/desktop` is wrong | **Right, and not worth it now.** 362 files have `namespace desktop`, 97 use `desktop::`, 22 places outside name the folder. If ever: only the folder and the targets, on a day without open branches |

Also leave alone:

- `main.rml` in one piece.
- The `Ui` class.
- One class for all element lookups: the views keep their own, and T1 only lists and checks the ids.
- The 51 private file accesses.
- The checks in `dev/`: they stay checks of the desktop layout (decision 1).
- SQLite.

## 5. The rule against drifting apart

**A layout document contains only names from the shared lists, and must contain everything from them that its list of exceptions does not name.** The shared lists are actions, values of `WindowContent`, event callbacks, ids, texts and icons. The exceptions are in `logic/layout.h`, each with its reason ("by scrolling", "in the menu", "no keys on touch"). Ids have no exceptions, because the code uses them without asking. Only `app/start.cpp` (the option), `app/application.cpp` (the choice) and `app/ui.cpp` (the document) include `logic/layout.h`; `app/touch_input.cpp` may join them.

So a new feature that adds an action or an id fails the test until it has a place in both documents or a written reason.

The cheapest check is the text test of T1, without a window or a graphics card, in milliseconds. For each layout it reads the RML files and compares:

- `act('…')`, `on_…` and `enabled_…` with `ACTIONS`, in both directions, minus the exceptions;
- `{{…}}` and `data-…` names with `forEachField`;
- event names with the list in `ui.cpp`;
- `id="…"` with the required ids (`ELEMENTS`), and the ids that `src/app` looks up with the same list;
- text keys and icons, as today.

One more test finds other files that include `logic/layout.h`.

## 6. Decisions of the owner

Not decided yet. Until then the work assumes the suggestions for 1 and 3. 2 is open.

1. **Must all checks of the window pass with the touch layout, as C2 says?** They click desktop elements with mouse and keys, so this means writing most of the 31 files again. Suggested: no. The logic tests and the test of section 5 run for both, and the touch layout gets one short tour of its own in C3.
2. **Does the first download version (D1) still ask for all files?** If not, P3 to P5 must be finished before D1 and run beside C3 and C4. If yes, they can wait for Google Play. Suggested: do P1 and P2 now in any case, and decide with the numbers of P2.
3. **Do dialogs and menus get a touch document of their own, or the same one with larger sizes?** Suggested: the same one. They are made from data, and a second document would double every dialog for good. The designer who draws the touch layout should know this now.
