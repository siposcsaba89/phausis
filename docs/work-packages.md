# Work packages for steps 9 to 13

Written on 2026-12-23 after a review of the plan. The owner wants steps 9 to 12 and the parts of step 13 that need no AI model.
Update the state column when a package is merged.

| # | Package | Depends on | State |
|---|---|---|---|
| S9 | Kernels on Vulkan, preview without a copy, OpenCL removed | | Done, merged |
| A1 | Core base: jobs, image writer and analysis as services, group number, bytes in `Value` | | Done, merged |
| A2 | One place that builds the services, settings file with allowed folders, lock for one owner | A1 | Done, merged |
| A3 | Commands `list_photos`, `render_preview`, `export_start`, `job_status`, `job_cancel`; export record | A1 | Done, merged |
| A4 | Full command line generated from the command list | A2, A3 | Done, merged |
| A5 | MCP server on stdio, written by us with nlohmann-json | A2, A3 | Done, merged |
| A6 | Metadata (time, ISO, shutter, aperture, focal length); colour profile and EXIF in exported JPEGs | | Done, merged |
| A7 | `analysis`: neutral estimate, sharpness score, on the CPU; command `auto_white_balance` | A3 for the command | Done, merged |
| A8 | File functions without the window: move, rename, recycle, JPEGs beside their raw | A3, C6 | Done, merged |
| A12 | File functions without three limits: moving to another drive, photos that cannot be read, JPEGs in the subfolder "JPEG" | A8, C11 | Done, merged |
| A13 | Raw files of more cameras: CR3 (lossless and C-RAW) and NEF, except High Efficiency and small raw | A12 | Done |
| A14 | Optional, not planned now (decided 2026-12-24: the LibRaw files stay, their source is offered with the program). Own code instead of the three files from LibRaw (`crx.cpp`, `nikon_compressed.cpp`, `camera_matrices.cpp`), and a build option that leaves out CR3 and NEF. One agent writes a description of the formats, from public descriptions and sample files. Another writes the code from that description only and sees neither LibRaw nor our present files. The old files may only be used to compare results, then they go. The matrices are the hardest part: measure them from sample files, never copy the list | A13 | |
| B1 | Orientation, done once in `Geometry` | S9 | Done, merged |
| B2 | 8-bit rounding, stage format, alpha, curve error, temperature table | B1 | Done, merged |
| B3 | Clipping to camera white before the matrix | B2 | Done, merged |
| B4 | Pixel centres, then an area filter for small previews | B3 | Done, merged |
| B5 | Crop, straighten, turn by 90 degrees, without the window | B4 | Done, merged |
| B6 | The user's curve works on top of the standard curve | B2, C3 | Done, merged |
| C1 | Gallery: folder, reused grid, thumbnails with a cache, click to edit | S9, A1 | Done, merged |
| C2 | Histogram with clipping, profile choice | S9 | Done, merged |
| C3 | Curve editor | C2 | Done, merged |
| C4 | White balance picker and automatic white balance in the window | B1, A7 | Done, merged |
| C5a | Editor panel: sections that fold, row of tools | C2-C4 | Done, merged |
| C5b | Crop tool: frame, ratios, straighten, turn | B5, C5a | Done, merged |
| C5c | Export dialog with progress. Uses the dialog of C11. First one shared drop-down list for profile, language and file format | A3, C11 | Done, merged. The core writes JPEG only |
| C6 | Selection, copy style to many, group undo, batch export; the same as MCP tools | C1, A3 | Done |
| C7 | Ratings and flags (also in the file next to the photo), catalogue, sorting by sharpness | C1, A7 | Done. See "Work package C7: the window, the catalogue and sharpness" in the notes |
| C8 | Folder explorer in the gallery: tree, favourites, last folder, changes on the disk | C1 | Done, merged |
| C9 | Languages: texts of the window in one flat JSON file per language, English and Hungarian | C2-C4, C8 | Done, merged |
| C10 | Photo data panel in the gallery: opened by an i button and the key I, for the selected photo. No popup on hovering a photo. | C9 | Done, merged |
| C11 | File functions in the window: collapse all, show in Explorer, new folder, RAW+JPG mark, number of JPEGs not shown, move, rename, recycle, tidy JPEGs | A8, C6, C9 | Done, merged. Dragging photos onto a folder is left out |
| C12 | Rename several photos at once: a pattern of date, place (typed once for the group) and the original number of the camera or a new counter, by default `2020-08-01_Place_7784`, a preview of all new names, one undo for the group. Edits, camera JPEGs and `.xmp` files go along. Also as a command for the command line and MCP. | C6, C11 | Done |
| C13 | Before/after in the editor: the key Y and a button show the photo without the edits, with the same framing | C5b | Done |
| C14 | Presets: named settings in files, in the window, on the command line and over MCP | C6 | Done |
| C15 | Export as TIFF with 16 bits per colour, in the window, on the command line and over MCP | C5c | Done |
| C16 | Comparison slider in the editor: a line on the photo, before the edits on the left, with them on the right. Shift+Y and a button | C13 | Done |
| C17 | JPEGs without a raw file in the gallery, for viewing only: mark, large view, stars, file functions, filter, command line and MCP | C7, C11 | Done. See "JPEGs without a raw file" in the notes |
| C18 | Dust and small spots: circles that are repaired with an area beside them, in the window (Q), on the command line and over MCP | C13 | Done |
| C19 | Histogram of the whole photo by default, a switch in it for the visible part. The clipping numbers follow the switch. The whole photo is counted only after an edit, not after zooming or moving. Check that small clipped spots are not lost in the small picture. The help text says what is counted | Structure steps 1 to 4 | Done |
| C20 | Overview map while zoomed in: the small whole photo with a frame for the visible part, click or drag moves the view, can be hidden. Uses the same small picture as C19 | C19 | Done |
| C21 | Colours of the screen: wide screens and monitor profiles, with the choice automatic, standard or wide. Packages M1 to M3 of [colour-output-plan.md](colour-output-plan.md). Files in Display P3 (W1, W2) only if the owner wants them | Structure steps 1 to 4 | M1 and M2 done, M3 open |
| C22 | Settings window with a button in the title bar, for gallery and editor. General: language, colours of the screen, and what else is chosen only once. Keys: all actions by area with their keys, from the table in `logic/actions.h`, searchable; then changing a key, with a warning when it is taken, and back to the default. The hints on the buttons show the changed key. No second list of keys anywhere | C21, after the review of 2026-12-24 | Done. The keys are in `logic/key_table`, the window in `app/settings_window` and `app/key_page` |
| C23 | Learn the look of the own camera from the own raw photos: packages P1 to P12 of [learn-look-plan.md](learn-look-plan.md) | C22 for the window part | Done |
| C24 | Linear and radial gradients with settings of their own, in the window (L), with fingers, on the command line and over MCP: packages G1 to G5 of [local-adjustments-plan.md](local-adjustments-plan.md) | C18 | Done. Not tried on a tablet and on the GTX 1080 |
| Q1 | Colours and quantities that are right by the science: black and white levels, exposure in true stops, a tone curve and a way into the output space without hue shifts, DNG data read as defined, honest numbers, more file colour spaces, curves of the monitor. Packages K1 to K8 of [colour-correctness-plan.md](colour-correctness-plan.md), from three reviews of the raw development on 2026-12-28. D1 and D2 are decided, K4 to K8 wait for the decisions D3 to D8 of the owner | Chart photos from the owner for K2 | K1, the white level for each camera and K3 done on 2026-12-28. The looks of Olympus and OM System should be fitted again. The rest is open |

One package at a time in lane B (one set of reference images, one graphics card) and in lane C (all change the same window code).

Decided:

- The simple gallery comes right after step 9. Group functions stay last.
- The MCP protocol version is 2026-07-28: stateless, one JSON message per line on stdio. The old `initialize` is answered too.
- Thumbnails: SQLite `thumbnails.db` in the user's cache folder, JPEG of about 320 px, behind an interface in a new module `catalog`.
  The key contains path, size, time, and for edited photos the edit and a version of the image maths.
- Edited photos get a rendered thumbnail, others the preview stored in the file, turned upright.
- Copying to many photos is a job that runs single-photo commands with one group number, so not all photos are loaded at once.
- Each image fix gets its own commit and its own new reference images.

Decided for C9:

- Keys in `main.rml`, also in attributes such as `placeholder`, are replaced before the document is loaded. RmlUi's `TranslateString`
  does not see attributes, and it also runs on bound values such as file names.
- Sentences with inserted values are built in C++ as whole sentences with named placeholders. Inserted text is escaped.
- Missing keys fall back to English. Plural forms are `one` and `other`.
- Numbers and dates go through the same class (Hungarian decimal comma).
- Settings are translated by id, errors by code, history steps by action, with the stored label as the fallback.
- The language comes from the system, with a choice in the settings. The command line and MCP stay English.
- No `text-transform`, because RmlUi changes only ASCII letters.
- One test checks that no key is missing or unused.
- Sorting names puts accented letters in order.
- The language button (a globe) is at the bottom right of the gallery. A switch works at once, also with a photo open.

Decided by the owner on 2026-12-23:

- The app icon is a P flown by a blue firefly (decided on 2026-12-29, with the name Phausis RAW). `clients/desktop/icon/make_icon.py` draws it for all
  systems; small sizes have no mountains. The title bar has a simple P of its own in `ui/layout.rcss`.
- JPEGs without a raw file are shown in the gallery for viewing only, with a "JPG" mark and without editing. Done as C16.

Not now: noise reduction and sharpening (they need overlapping strips), a verdict "blurred" (thresholds need the owner's eye), an AI in the
open window, macOS (cannot be tested here), AI models.

Work with its own list of packages: the import from the camera in `import-plan.md` (done, tried with the owner's camera on Linux, not on Windows yet), the gallery in
`gallery-plan.md` (G1 and most of G2 done), Android in `android-plan.md` (the app runs).
