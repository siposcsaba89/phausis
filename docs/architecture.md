# Phausis architecture

Status: draft 4. Steps 1 to 12 of section 9 are done, and of step 13 the catalogue, the measured sharpness and Linux, see [implementation-notes.md](implementation-notes.md). macOS and AI models are not built yet
(first experiment: [learned-demosaic-plan.md](learned-demosaic-plan.md)).

## 1. Goals and rules

Phausis is a RAW photo editor that starts from the look of the camera's own JPEG and leaves room to edit.

In order of priority:

1. Responsive at reasonable speed on small and older computers that support Vulkan.
2. Low energy use: no work when nothing changes.
3. Fully usable without a window. An AI connected through MCP can do everything the user can do.
4. Windows first, then Linux and macOS. The GPU backend and the UI can each be replaced.

Rules that every module follows:

- **R1.** The original photo is never changed.
- **R2.** The image is always calculated from a photo and an `EditState`. Neither the UI nor the renderer holds settings of its own.
- **R3.** Every change goes through a command. No client has a private way to change anything.
- **R4.** The core knows nothing about windows, RmlUi, MCP or a GPU library.
- **R5.** No full-size image is copied between GPU and CPU while a slider moves. The preview is not copied either, except on
  computers where no other way works (section 6, "Way to the screen").

## 2. Modules

```
clients             RmlUi app         command line         MCP server
                         \               |               /
core                  commands, documents, history, saved files, jobs
                                  |
model                 plain data, and the interfaces Renderer, PhotoSource, ImageWriter, Analysis
                         ^               ^               ^
implementations       render           rawio          analysis, lookfit
                      |                  |
building blocks      gpu              rawdecode, DNG SDK, TurboJPEG

color                 used by model and by everything above it
```

| Module | Content | May use | Starts from |
|---|---|---|---|
| `clients/*` | Presentation only | `core`, `model` | New. A small command line exists since step 7 |
| `clients/log` | The log and the crash files of the three programs. The modules below return errors or report them, and never write into it | spdlog, only in `log.cpp` | New |
| `core` | Commands, parameter list, documents, history, saved files, jobs | `model`, `color` | New |
| `model` | `PhotoId`, `PhotoInfo`, `EditState`, `EditPatch`, `RenderRequest`, results, and the interfaces. Data only. | `color` | Done in step 4 |
| `render` | Turns photo + `EditState` + request into an image | `model`, `color`, `gpu` | Done in step 7. The kernels are still in `CVLight` |
| `rawio` | Decoders, embedded previews, metadata, profile files, JPEG and TIFF writing | `model`, `color`, `rawdecode`, DNG SDK, TurboJPEG, zlib, nlohmann-json | Done in step 7 |
| `catalog` | Cache for thumbnails, small image helpers for them. The searchable catalogue of photos. The list of imported files | `core` (interfaces `ImportedStore`, `PhotoCatalogue`), `model`, `color`, SQLite | Done in packages C1 and I1 |
| `analysis` | Reads photos, returns facts. Never edits. | `model`, `color` | New |
| `lookfit` | Learns the look of a camera from raw photos and the pictures the camera stored in them. CPU only | `model`, `color`, Eigen | New |
| `color` | White balance, matrices, `ProfileId`, profiles, looks, curves, sensor types, `Geometry`. CPU only. | Eigen | Done in step 4 |
| `gpu` | Images, buffers, kernels, queues | Vulkan | `napalm`. Done in step 9 |

`core`, `render`, `rawio`, `analysis` and `lookfit` never use each other. The program's `main` creates the implementations and hands them to
the core, so the core can be tested with a fake renderer and no GPU. CMake enforces the table: each module is its own target and
links only what is allowed.

All our own targets use C++23, moved in one step so that no header is compiled under two standards. The main gains are the
automatic `operator==`, which cannot forget a new field, and `std::expected` for functions that can fail (section 8). Modules and
coroutines are not used.

## 3. Photos

- A photo is identified by its full real path. A JPEG is a photo only when no raw file has its name. It can be viewed, rated and moved, but not edited.
- The saved file also holds the photo's name, size and a hash of its first 64 KB. They are used only to find the edit again after a
  rename: when a photo has no edit, and an edit in the same folder matches it and names a file that no longer exists.
- Moving or renaming a photo ends the old photo and makes a new one. An event with both paths links them (`PhotoMoved`). A document never
  gets another key. The recycle bin sends `PhotoRemoved`.
- A copy of a photo starts without edits, unless its saved file is copied with it.
- There is no "open" or "close" for clients. Documents and GPU images are loaded when needed and the least recently used ones
  are released under a memory limit. This suits MCP, where nothing announces the end of the work.
- A document is **loaded** when its `PhotoInfo` and its saved edit have been read. It holds no pixels. Changing a setting needs none.
- A document is not released while it has waiting commands, an open session or unsaved changes.
- The renderer owns all pixel memory and keeps its own limit.
- `PhotoInfo` holds what belongs to the photo and not to the edit: as-shot white balance, `gain`, `shadow_scale`, orientation
  from the camera, a description of the sensor, metadata with make, model and picture style, and the photo's own colour profiles.
  There is always at least one, and it carries the calibration that camera looks need.

## 4. Edits

### EditState

```cpp
struct EditState {
    int process_version;
    ProfileId profile;
    WhiteBalance white_balance;
    Tone tone;
    Detail detail; // noise reduction, sharpening
    Framing framing;
    Spots spots; // small round places that are repaired
    LocalAdjustments local_adjustments; // linear and radial gradients with settings of their own
};

struct EditPatch {
    std::map<ParamId, ParamValue> values;
};
```

`Tone` holds the exposure, the other settings for light and the curve. An `EditPatch` is a set of single settings, with the whole curve as one value. Presets,
copying a style and AI suggestions are all patches, so an AI can suggest an exposure without replacing the user's curve. Copying
"chosen sections" selects groups of settings.

The profile is copied only between photos of the same camera model. Otherwise it is skipped and reported.

In a patch, the profile is a string made of its name and version. White balance copied from a photo in `AsShot` is the mode, not the
calculated numbers. A patch that holds both `AsShot` and a temperature or tint is rejected.

**Fixed sections, not a list of operations.** Raw development has one correct order, so settings are named and the renderer
defines the order. Lens correction becomes a new section. Local adjustments are one
section that holds a list. A general node graph is rejected: it makes copying, comparing and the AI interface harder.

### White balance

- Two modes: `AsShot` and `Custom`. In `AsShot` no numbers are stored; `get_edit` returns the calculated values separately.
- Setting temperature or tint switches to `Custom`. If only one of them was set, the other comes from the values calculated at the
  moment it is applied.
- Automatic white balance and the neutral picker write `Custom` values, so results stay the same when the algorithm improves.
- Changing the profile keeps `AsShot` as shot, and keeps the numbers of `Custom`.
- If the file has no as-shot value, `AsShot` uses the profile's default.

### Versions of the image maths

- `ProfileId` is a name and a version. A released profile version never changes; a better fit is a new version.
- `process_version` starts at 1 with the first public release. Until then results may change.
- It is raised only when reference images differ visibly. The renderer keeps every released version, and a photo keeps its look
  until the user updates it. This has a lasting cost, so versions should be rare.
- If a profile is missing, the photo opens with the default one and a visible warning, and the saved name is kept.

### Profiles

- A camera can have several profiles, for example one for each picture style. `ProfileStore` in `color` returns all of them for a
  camera, each with its `ProfileId`, label, picture style and quality. The UI and `list_profiles` show the same list.
- Name and version are fields in the profile file. A file without them, or with a pair that is already taken by different content,
  is rejected with a message.
- Profiles embedded in a photo stay in its `PhotoInfo`, named by their content, and are searched before the store.
- The approximate profile is not named by its content, because it can differ from photo to photo. It is always `approximate@1` and
  means "calculated from this photo", so it can be copied. If the calculation changes after the first release, the version is raised
  and the old calculation is kept.
- A camera look needs the white balance calibration of the photo, so the store builds the final profile from the `ProfileId` and that
  calibration.
- The default is chosen in this order: a real profile embedded in the photo, as in DNG files; the profile for the picture style the
  photo was taken with; the one marked as default for the camera; the approximate profile built from the photo's own data.
- Every `EditState` holds a real `ProfileId`. For an unedited photo, entry 0 of the history holds the default. It is chosen when the
  photo is loaded and again when the list of profiles changes. The first commit freezes entry 0, so a profile added later never
  changes an edited photo, also not after undo.
- The list of profiles never changes after it is created. Installing a profile makes a new list on the main thread, so other threads
  can read theirs without a lock.
- Looks of the user are files in the folder `looks` of the application data, in the same format (`model::LookLibrary`, `rawio::UserLookFiles`).
  Their names end with a random number, so they never meet a look of the program. A file never changes and is never replaced: the label and
  the choice for a camera and style are in `choices.json`. Photos never start with a look that is not chosen there.
- A file can come from a stranger, so its size, depth, texts and values are limited, and `color::checkLook` must accept it.

### Positions in the image

- Stored positions, such as masks and spots, are 0 to 1 of the sensor's active area. They stay correct when the crop changes.
- Positions in commands are 0 to 1 of the whole upright, cropped image, also when the client rendered only a region of it.
- Each state has a revision number, returned by `get_edit` and `render_preview`. A command with a position must pass it. If the
  crop or rotation has changed since, the command fails with "image changed, render again" and does not hit the wrong place.
  The spot commands can do without it and then use the current state, because on the command line each call is a program of its own.
- One `Geometry` type in `color` converts between them. It also holds the distortion of the lens.
- Painted masks are stored as files next to the saved edit and named by their content.

### Crop, angle and turn

- `Framing` holds three settings: `crop`, `angle` (-45 to 45 degrees) and `turn` (0, 90, 180 or 270 degrees). Both turn the picture clockwise, seen
  on the finished image. `turn` comes after the camera's own orientation, which stays in `PhotoInfo`.
- The crop is a rectangle in 0 to 1 of the sensor's active area, like every stored position. With an angle it is turned around its own centre.
- What is stored is what the user wanted. Where the turned rectangle reaches over the edge of the photo, `Geometry` makes it smaller around its centre
  and keeps its proportions. The stored crop does not change, so going back to the old angle brings the old crop back.
- A turn shows the same part of the photo, turned. An angle keeps the centre of the crop.
- So the image never shows anything outside the photo, whatever a patch, a copy from another photo or a saved file contains.

### History

```cpp
struct HistoryEntry {
    std::shared_ptr<const EditState> state;
    std::optional<Action> action;
    std::string label;
    Actor actor;
    GroupId group;
};
```

- Each photo has its own history. Entry 0 is the state before the first edit, so every edit can be undone.
- The **action** says what the step did: `set:` with the name of the setting, such as `set:exposure`, or `set_several`,
  `reset_settings`, `copy_settings`, `white_balance_point`, `auto_white_balance`, `set_crop`, `original` or `external_change`. In the
  code it is a `ParamId` or an `Operation`, never text. The names do not depend on a language and never change after a release.
- The core makes the English label from the action when the step is made. The command line, MCP and the saved file use the label. The
  window can translate the action, and shows the label when there is none.
- States never change after they are created. Undo and redo move a position in the list.
- A new edit after an undo removes the undone entries.
- The **current state** is the entry at the history position, also after an undo.
- A commit that changes nothing adds no entry.
- At most 100 entries plus entry 0 are kept. The oldest after entry 0 are removed first.
- A change to several photos adds one entry to each, with the same random `GroupId`.
- **Undo in the editor acts on one photo.** Undoing a group is a gallery action: it moves back one step on each photo whose
  current state is that change, and reports the photos it skipped. The list of photos in a group is kept only while the program runs.
- Ratings, flags and other gallery actions have a separate history.

Rejected: actions that each know their own reverse. Every feature would need correct reverse code, and one mistake damages the
history.

### Edit sessions

```cpp
EditSession session = document.begin(param::exposure, actor);
session.set(param::exposure, 0.5f);
session.set(param::exposure, 0.7f);
session.commit();
```

- A session is a patch being built. It holds **only the values the client has set**, never calculated ones. The preview shows the
  current state plus those values.
- `begin`, `set` and `cancel` need a loaded document and never wait. `commit` is a command and takes its place in the photo's queue.
  It applies the values to the current state and adds one history entry. `cancel` drops them.
- The preview is calculated again when the session or the current state changes.
- `set` checks each value and converts it to the type of the parameter. Numbers that are not finite are rejected. Curve points are
  sorted, and a curve needs at least two points with different x, or none.
- Setting `AsShot` in a session removes temperature and tint from it, and the reverse.
- A slider drag is one session. An AI call is a session that begins and ends within the call.
- A session that ends without a commit is cancelled, also when its client disconnects.

### Saved files

An edited photo gets a small JSON file next to it (`IMG_1234.ARW.phausis.json`) with the current state and the history. If the
folder is read-only, the file goes to the application data folder, under a name made from the photo's full path. When another photo already
has a file there under the same path, as on a reused memory card, the name also gets the photo's size and hash.

- The file is created at the first edit or rating. Looking at a photo never creates one.
- Only one class in `core` knows where edits are stored, so the place can change later without touching anything else.
- Saving happens on a worker at most one second after a commit, and on exit. A crash can lose that last second, never the file:
  data is written to a temporary file, flushed, and swapped in.
- A file that cannot be read is renamed to `.corrupt` and reported, never overwritten. The photo loads without edits. This is not a
  load failure.
- `format_version` describes the layout. A file from a newer Phausis can be viewed but not changed: commands
  that change the photo fail.
  Unknown fields are kept and written back.
- Each step of the history is stored with its `action` and its `label`. The label of a step in a file is never rewritten. A step
  without an action, or with one that only a newer version knows, opens normally: it has no action here, keeps its label, and an
  unknown action is written back as it was.
- The file on disk is checked when a photo is loaded and before each write. If another program changed it and there are no unsaved
  changes here, the version from disk is used with its history. Otherwise its state becomes a new entry "External change" with a
  visible notice, and the history from disk is dropped. The user's own steps stay. Nothing is merged.

- When Phausis moves a photo, it copies the edit to the new path, moves the photo and then removes the old edit. A crash can leave a
  second copy of the edit, never less. An edit from the application data folder goes beside the photo in its new place.
- The rating (0 to 5) and the flag are fields of this file, next to the history and not in it. A file with a rating and an empty history
  is no edit.

The JSON file is the truth. The SQLite catalogue holds ratings, search data and sharpness, the thumbnails are in a file of their own. Both can be rebuilt from the files.

## 5. Commands and parameters

One list describes every setting, another describes every action:

```cpp
using ParamValue = std::variant<bool, int, float, std::string, ToneCurve>;

struct ParamInfo {
    ParamId id;
    std::string name;
    std::string label;
    std::string unit;
    ParamType type;
    ParamLimits limits;
    DefaultRule default_rule;
};
```

`ParamLimits` is a number range or a list of allowed names. Actions have a name, an argument schema, a handler, and flags for
read-only, destructive and long-running.

Slider ranges, command line options and MCP tool schemas are generated from these lists. Three tests protect this:

1. Each control in a UI names the parameter or command it uses. An unknown or missing name fails the test.
2. The same script run directly and through MCP must give the same `EditState`.
3. Every parameter must change `EditState`, survive saving and loading, and be undoable.

### MCP tools, first version

| Tool | Purpose |
|---|---|
| `list_folders`, `list_photos`, `get_photo_info` | Find. `kind` tells raw photos from JPEGs, which commands that edit refuse |
| `find_photos` | Search by rating, flag, edited, camera, lens, ISO, day, kind and name, in a folder or in everything known, in pages |
| `list_params`, `get_edit`, `set_params`, `reset_params` | All simple settings, including white balance |
| `set_tone_curve`, `set_profile`, `list_profiles` | Settings that are not single values |
| `set_white_balance_from_point`, `auto_white_balance` | Same as the picker and the button |
| `set_crop` | Leaves a part of the image, given in positions of the last preview |
| `list_spots`, `add_spot`, `change_spot`, `remove_spot` | Dust and small spots. The program finds the area a spot is repaired with |
| `list_local_adjustments`, `add_linear_gradient`, `add_radial_gradient`, `change_local_adjustment`, `remove_local_adjustment` | Exposure, contrast, highlights, shadows and saturation of a part of the photo |
| `undo`, `redo`, `get_history`, `go_to_history` | History. Each step has its action, empty when not known, and its label |
| `copy_settings` | From one photo to another, with chosen sections |
| `list_presets`, `save_preset`, `apply_preset`, `rename_preset`, `delete_preset` | Named settings of the user. Saving leaves out the framing and the white balance unless they are named |
| `list_looks`, `use_look`, `rename_look`, `delete_look`, `import_look`, `export_look` | Looks of cameras: those of Phausis and those of the user |
| `check_look_photos`, `learn_look` | Jobs on a folder or a list of photos: which looks can be learned from them, and learning one. The look is saved, but not in use |
| `render_preview` | Small JPEG, histogram, share of clipped pixels |
| `export_start`, `job_status`, `job_cancel` | Long work |

For many photos, each a job that reports failures per photo:

| Tool | Purpose |
|---|---|
| `copy_settings_many`, `set_params_many`, `reset_params_many`, `auto_white_balance_many`, `apply_preset_many` | The same change to many photos, as one group |
| `rate_photos` | Rating and flag |
| `measure_sharpness` | Sharpness for sorting in `find_photos` |
| `undo_group`, `redo_group` | One step back or forward on the photos of a group |

Files, also as jobs where they take many:

| Tool | Purpose |
|---|---|
| `move_photos`, `rename_photo` | With the edit, `.xmp` files and the JPEG of the camera |
| `preview_rename_photos`, `rename_photos` | Many photos by a pattern of date, place and number. The first changes nothing. `undo_group` takes the names back |
| `list_paired_jpegs`, `move_paired_jpegs` | JPEGs the camera wrote beside its raw files |
| `create_folder`, `delete_empty_folder` | Over MCP only inside the allowed folders. A folder with content stays, hidden files count |
| `list_import_sources`, `list_new_photos`, `preview_new_photos`, `import_photos`, `read_collection`, `mark_days_imported` | Import from a camera on the cable, a card or a folder, whole days or single photos. Nothing on the source changes |
| `recycle_photos` | Not over MCP, because nobody can confirm there. The command line needs `--yes` |

- Each call names the photo. The MCP layer holds no state of its own, because the protocol is stateless since version 2026-07-28.
- Job numbers are valid while the process runs. When the client goes away, the server finishes the file it is writing, cancels
  the rest, saves and exits.
- Full control means the same changes, not the same gestures. Zoom and scroll belong to a window; `render_preview` accepts a
  region instead.

### Safety

- Allowed folders come from the user's settings. Paths are resolved to their real location before the check.
- Exports get a new name when the file exists. Replacing is possible only for files Phausis wrote itself. For this, each export is
  recorded with its full path, size and time in one list in the application data folder, never in the file next to the photo. An
  export is not an edit, so exporting an unedited photo creates no file next to it. A file that changed since then, or is not in the
  list, counts as foreign. Losing the list is therefore safe.
- No command deletes a photo without a copy. `recycle_photos` moves it to the recycle bin and needs confirmation by the user, for every client. A file that
  the bin would perhaps not keep is refused.
- Moving and renaming never replace a file and never choose another name by themselves.
- Moving to another drive is the only way that deletes a photo file. The files of a photo are copied, read back from the drive, compared and
  named, and only then the originals are deleted for good, as a file manager does. If one file fails, the photo stays whole in the old place. If
  the originals cannot be deleted, both are photos of their own with their edits. `FileSystem::removeCopied()` accepts only the proof of
  `DriveCopy`, a `VerifiedCopy`. There is no command that deletes photos.
- A JPEG goes with a raw file only when it surely comes from the camera: the only raw and the only JPEG of this name, same capture time and
  camera in the EXIF, written within 5 seconds, not exported by Phausis or saved by another program. Any doubt leaves it where it is. The same holds for a JPEG in
  the subfolder "JPEG" or "jpg", which goes to the one of the new place. A new one is named "JPEG".
- An imported file counts as such only when its copy has been read back and compared. `ImportSource` has no function that changes anything.
- File names and metadata are untrusted text. They are returned as separate, length-limited fields.
- Every change records who made it.

### User and AI at the same time

- Nothing is locked. Because a session holds only its own values, the AI can change white balance while the user drags exposure,
  and both changes stay. If both change the same setting, the last commit wins and both are in the history.
- One process owns the data, enforced by a lock. In the first version the MCP server runs without the app; if the app is already
  running, the server stays up and answers every call with "Phausis is already running in another process".
- Later the app owns the core and the MCP server passes calls to it, so the user can watch the edits.

## 6. Rendering

```cpp
struct RenderRequest {
    PhotoId photo;
    std::shared_ptr<const EditState> state;
    std::shared_ptr<const color::CameraProfile> profile;
    color::ColorTemperature white_balance;
    Rect region;
    Size output_size;
    OutputFormat format;
    Priority priority;
    std::optional<ViewId> view;
};
```

- Preview, thumbnail, export and `render_preview` use the same call and the same code path.
- The core finds the profile and turns `AsShot` into numbers before the request. The rules for missing profiles and as-shot white
  balance then exist only once.
- `main` gives the renderer the `PhotoSource` interface. From it the renderer reads `PhotoInfo` and sensor data.
- Order: linearise and demosaic, geometry (lens, rotate, crop, resize), colour, tone, output. Geometry may share a kernel with
  colour, as it does today.
- The demosaiced image is kept, after its noise reduction and sharpening. The linear mosaic is kept too, to repeat them with other
  settings. Colour and tone always run. Tables are uploaded only when changed.
- A new request replaces a waiting one **with the same `view`**. Requests without a view, such as `render_preview` and export,
  are never dropped.
- `probe(photo, point, radius)` returns the average camera colour for the white balance picker.
- Reducing the size uses an area filter. Halves of the demosaiced photo are kept on the GPU for it, clipped to white. They depend on the white
  balance and the profile, not on other settings.
- The histogram is calculated only after a new preview.

### Image formats

The demosaiced image stays in 16-bit integers, because 16-bit float is coarser than 14-bit raw data in the brightest part. Later
stages use 32-bit float, for previews and exports alike. 16-bit float was planned, but in the reference exports it was off by up to
0.0022 and left fewer than 2000 of 37000 levels in a bright 16-bit export. The preview output has 8 bits.

### Export

- One photo at a time is on the GPU.
- Work is split into strips that aim at about 8 ms each, so the preview can run in between.
- Today's demosaic processes the whole image at once in 16 x 16 blocks and needs up to 8 pixels around each block. Strips
  therefore start at a multiple of 16 and include 16 pixels of real data on each side.

### GPU layer

`napalm` stays, with changes:

- Done: errors are thrown instead of ending the program, and `render` turns them into a `model::Error`.
- Done: device selection by capability, not by fixed platform number.
- Done: the kernel cache is stored in the user's cache folder, with device and driver in its key.
- Done: all work is submitted through one function that takes a lock, because the UI draws on the same device later.
- Done: handing an image to the UI is a separate optional interface, not part of `Img`. The window offers its own `VkImage`s and
  the renderer writes into them. The renderer finishes writing before it hands the image over.
- The CUDA backend is removed. It was never run on real data.

Vulkan is the only backend since step 9. Metal follows if MoltenVK is not good enough. `napalm` keeps its division into a general part
and a backend for that. How the Vulkan backend works:

- `napalm` accepts a device made by somebody else, because the window and the kernels must use the same one. Without a window it creates its own.
- A finished buffer is copied on the GPU into a `VkImage` of the window.
- Programs are loaded from SPIR-V.
- A kernel knows for each argument whether it is a buffer, an image or a number, and whether it is written. From this `napalm` places
  the barriers.
- The drawing code of the window stays outside `napalm`. They share only the device, the lock around its queue and the finished image.

Kernels stay in OpenCL C and are compiled by clspv when Phausis is developed, never on the user's computer. The SPIR-V files are
in the repository, so building Phausis does not need clspv, and a test finds files that are older than their source. A kernel is
ported to Slang only if clspv gives trouble with it: a crash, a wrong picture or poor speed on one of the graphics makers.

Rules for the kernels: no 16-bit float arithmetic, because many graphics chips lack it (images stored as 16-bit float are fine). 8 and
16-bit buffers and integers are optional in Vulkan, and so are groups of 256. They are checked at the start, and a missing one is a clear error.

### Way to the screen

The kernels run on the Vulkan device of the window, so the finished preview never leaves the graphics memory. A copy through main memory
costs energy on every update, and the time is needed for more processing steps, faster screens and HDR. It remains only for a graphics
chip that can show the window but lacks a feature of the kernels, and for the test renderer.

`render` offers a small interface, `render::Display`, which the window implements: it names the device and gives an image of the asked size.
`model` sees only an opaque `DisplayImage`, and `core` knows nothing of it. Only a request with `for_window` gets such an image. Exports,
thumbnails, the command line and MCP get pixels in main memory.

The finished image is handed over like this: the render thread waits until the GPU is done and only then gives the image to the window.
Three images take turns, and a newer request replaces one that has not started. With semaphores a slow kernel would hold up the whole window.
The kernels use a separate compute queue where the chip has one, otherwise the queue of the window under its lock.

### User interface

The final app uses RmlUi with SDL 3, both from vcpkg. Layout and style are RML and RCSS files.

- Each control carries the name of its core parameter or command. Ranges, units and defaults come from the lists in `core`, never
  from RML files.
- The preview is shown as a texture owned by the renderer. The RmlUi backend must never delete it.
- The app draws only on input, on an event from the core, or while a transition runs. Otherwise it sleeps.
- The gallery creates elements and textures only for visible items and a few rows around them, and reuses them while scrolling.
- We write ourselves: gallery grid, curve editor, histogram, menus, resizable panels, and undo in text fields. New controls and the
  drawing backend live in our code. Small fixes to RmlUi itself are patches in our own vcpkg port and are offered to the project.
- RmlUi's own Vulkan renderer creates its own device, and in version 6.3 it draws no gradients. We use our own small renderer from the
  experiment of step 6. It has no `box-shadow`, filters or masks, so the style sheets do not use them. RmlUi has no Metal backend.
- The top bar is also the title bar: photo name, Gallery/Edit switch, search and window buttons. The window keeps its normal system
  frame, so moving, snapping, resizing and the shadow stay with the system. The code for each system is in one file of the client.
  Where it is missing, or when the user asks for it, the app shows the normal title bar.
- Fonts are shipped with the app and must allow it. The fonts of Windows do not.
- Screen readers are not supported, because RmlUi has no support for them. If they become a requirement, the UI library must change.
  The fallback is Qt Quick from ready-made packages.

## 7. Threads and jobs

| Thread | Work |
|---|---|
| Main thread | Client and core. Never waits for the GPU or a file. |
| Render thread | Owns the GPU context. Takes the most important request. Two threads of the renderer read the sensor data for it. |
| Workers | Decode raw files, embedded previews, JPEG writing, saving, analysis |

- The core has no thread of its own and no locks. It offers `post()` and `run_pending()`, and each program calls them from its own
  main loop. Work from other threads arrives through `post()`.
- Moving files is a command in the queue of the photo. It does not load the photo, so it also works when the photo cannot be read. It is refused while an edit session is open, waits for unsaved changes and works on a
  worker. Then the document is dropped, and commands behind it end with an error that names the new path.
- Every command reports its result through a completion function on the main thread, either at once or later.
- A command for a photo that is not loaded waits in that photo's queue while a worker loads it. Commands for one photo run in the
  order they arrive.
- If the photo cannot be read, every waiting command of that photo completes with the load error. The next command tries to load it
  again.
- A command that needs pixels, such as the white balance picker, keeps its place until the result is there. Later commands for that
  photo wait, the preview does not.
- A command for two photos, such as `copy_settings`, joins both queues at the same moment and runs when it is first in both and both
  are loaded. Because all commands join in one order, two of them can never block each other. If either photo fails to load, the
  command leaves both queues, names that photo in its error, and changes nothing. The commands of the other photo continue.
- The MCP server reads requests on its own thread and can have several running. Each answer is sent when its command completes.
- States never change after creation, so they can be passed to other threads safely.
- Results return to the main thread as events. Clients redraw only on an event or on input.
- Priority: visible preview, visible thumbnails, export, analysis. Analysis pauses on battery.
- Every long job reports progress and can be cancelled.

## 8. Errors and tests

- Functions that can fail return a `std::expected` with an error code and a message. Exceptions from libraries are caught at the
  module border. No library ends the program. `color` returns only a message, and its caller adds the code.
- After a GPU failure the context is rebuilt, images are loaded again from the raw file, and the request is repeated once. Then
  the error is reported. Edits are not affected. With the NVIDIA driver this does not help after a reset of the graphics device: then the
  program must be started again.

| Test | Needs GPU | Runs in CI |
|---|---|---|
| Colour maths against known values and the Python model | No | Yes |
| History, sessions, saved files, commands, client parity | No | Yes |
| `rawdecode` with small sample files | No | Yes |
| Queue, strips, checks and failures of the renderer, with a fake GPU | No | Yes |
| Reference images for each kernel and the whole pipeline | Yes | On a computer with a GPU |

## 9. How we get there

Each step leaves tested parts that stay. From step 6 to step 8 there is no program with a window. The owner does not use the app before
it is done, so nothing is built only to bridge the time.

1. **Experiment:** compile the kernels with clspv. This decides only the kernel language and does not hold up the next steps.
2. **Reference images** from today's pipeline, including its known bugs. They are compared as float values with a tolerance, per
   graphics chip.
3. **C++23** for all our targets, and removal of the CUDA backend and the old Qt app.
4. **`color`** separated from today's code, and the new module **`model`**, both without `napalm` types.
5. **Core,** with tests that need no GPU, in three parts: edits, sessions and history; loading, queues and saved files; parameter and
   command lists.
6. **ImGui app removed, and an experiment for the way to the screen.** OpenCL writes an image that Vulkan shows without a copy
   (`cl_khr_external_memory`, `cl_khr_external_semaphore`), with RmlUi drawing on our Vulkan device. The experiment lists what RmlUi's
   Vulkan backend cannot draw. Other graphics chips are tested later, with the real app.
7. **`rawio` and `render`** separated, still on OpenCL, with a small command line that renders a photo. The pictures do not change.
8. **RmlUi app, first part:** own title bar, one photo, sliders made from the parameter list, undo and saving.
9. **Kernels on Vulkan,** as a second backend in `napalm`, compared with the reference images and with OpenCL. Then OpenCL and the
   sharing are removed.
10. **Full command line, then MCP server.** From here on, each new editing function must work in the window and in MCP.
11. **Editor complete:** curve, histogram, profiles, picker, zoom, export. The known image bugs are fixed one at a time, each with new
    reference images.
12. **Gallery,** with copy style to many photos, group undo and batch export.
13. **Catalogue, blur detection, Linux, macOS, AI models.**

## 10. Decisions

| Decision | Choice | Main reason |
|---|---|---|
| Undo | Snapshots per photo | New settings get undo automatically |
| Edit format | Fixed sections | One correct processing order |
| Simultaneous edits | Sessions hold only their own values, no locks | User and AI do not block each other |
| Core and GPU | Interfaces in a separate `model` module | Core is tested without a GPU |
| Threads | Core on the main thread | Less code, no locks |
| UI | RmlUi, MIT, only in the client | Small, modern look, control over window and GPU. Replaceable. |
| Kernels | OpenCL C, compiled by clspv for Vulkan; Slang only where clspv gives trouble | Keeps tested code, one change at a time |
| Vulkan for the kernels | Right after the first window | One image for kernels and display on every graphics maker |
| Truth of edits | JSON file next to the photo | Safe to move and back up |
| Order of the clients | Thin window first, then command line and MCP | The way to the screen is the largest risk |

Not in the first version: named versions, painted masks, attached MCP, catalogue, AI models.
