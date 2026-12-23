# PixelLight architecture

Status: draft 3, reviewed twice. Nothing described here is built yet unless the text says so.

## 1. Goals and rules

PixelLight is a raw photo editor that starts from the look of the camera's own JPEG and leaves room to edit.

In order of priority:

1. Responsive at reasonable speed on small and older computers that support Vulkan.
2. Low energy use: no work when nothing changes.
3. Fully usable without a window. An AI connected through MCP can do everything the user can do.
4. Windows first, then Linux and macOS. The GPU backend and the UI can each be replaced.

Rules that every module follows:

- **R1.** The original photo is never changed.
- **R2.** The image is always calculated from a photo and an `EditState`. Neither the UI nor the renderer holds settings of its own.
- **R3.** Every change goes through a command. No client has a private way to change anything.
- **R4.** The core knows nothing about windows, Qt, ImGui, MCP or a GPU library.
- **R5.** No full-size image is copied between GPU and CPU while a slider moves.

## 2. Modules

```
clients       Qt app      ImGui app (test tool)     command line     MCP server
                   \              |                      |           /
core                  commands, documents, history, saved files, jobs
                                  |
model                 plain data, and the interfaces Renderer, PhotoSource, Analysis
                         ^               ^               ^
implementations       render           rawio          analysis
                      |                  |
building blocks      gpu              rawdecode, DNG SDK, TurboJPEG

color                 used by model and by everything above it
```

| Module | Content | May use | Starts from |
|---|---|---|---|
| `clients/*` | Presentation only | `core`, `model` | `plimgui` |
| `core` | Commands, parameter list, documents, history, saved files, jobs | `model`, `color` | New |
| `model` | `PhotoId`, `PhotoInfo`, `EditState`, `EditPatch`, `RenderRequest`, results, and the three interfaces. Data only. | `color` | New |
| `render` | Turns photo + `EditState` + request into an image | `model`, `color`, `gpu` | The kernel classes in `CVLight` |
| `rawio` | Decoders, embedded previews, metadata, JPEG writing | `model`, `color`, `rawdecode`, DNG SDK, TurboJPEG | `CVLight/raw_light`, `img_io` |
| `analysis` | Reads photos, returns facts. Never edits. | `model`, `color` | New |
| `color` | White balance, matrices, `ProfileId`, profiles, looks, curves, `Geometry`. CPU only. | Eigen | `CVLight` |
| `gpu` | Images, buffers, kernels, queues | OpenCL, later Vulkan | `napalm` |

`core`, `render`, `rawio` and `analysis` never use each other. The program's `main` creates the implementations and hands them to
the core, so the core can be tested with a fake renderer and no GPU. CMake enforces the table: each module is its own target and
links only what is allowed.

What must change in today's code:

- `color`: remove `napalm` types. `updateCameraProfile` takes a context it never uses, and `MosaicInfo` stores a
  `napalm::DataType`.
- `rawio`: remove `napalm` and OpenCV types. Loading takes a context, previews return a `cv::Mat`, and the JPEG writer takes a
  GPU image.
- The `plengine` command classes are dropped. They mix connections and parameters, and export has to reconnect the live ones.

All our own targets use C++23, moved in one step so that no header is compiled under two standards. The main gains are the
automatic `operator==`, which cannot forget a new field, and `std::expected` for functions that can fail (section 8). Modules and
coroutines are not used.

## 3. Photos

- A photo is identified by its full real path. RAW and JPEG files with the same name are two photos.
- The saved file also holds the photo's name, size and a hash of its first 64 KB. They are used only to find the edit again after a
  rename: when a photo has no edit, and an edit in the same folder matches it and names a file that no longer exists.
- A copy of a photo starts without edits, unless its saved file is copied with it.
- There is no "open" or "close" for clients. Documents and GPU images are loaded when needed and the least recently used ones
  are released under a memory limit. This suits MCP, where nothing announces the end of the work.
- `PhotoInfo` holds what belongs to the photo and not to the edit: as-shot white balance, `gain`, `shadow_scale`, orientation
  from the camera, sensor data, metadata.

## 4. Edits

### EditState

```cpp
struct EditState {
    int process_version;
    ProfileId profile;
    WhiteBalance white_balance;
    Tone tone;
};

struct EditPatch {
    std::map<ParamId, ParamValue> values;
};
```

`Tone` holds exposure, shadows and the curve. An `EditPatch` is a set of single settings, with the whole curve as one value. Presets,
copying a style and AI suggestions are all patches, so an AI can suggest an exposure without replacing the user's curve. Copying
"chosen sections" selects groups of settings.

The profile is copied only between photos of the same camera model. Otherwise it is skipped and reported.

**Fixed sections, not a list of operations.** Raw development has one correct order, so settings are named and the renderer
defines the order. Crop, lens correction, noise reduction and sharpening become new sections. Local adjustments will be one
section that holds an ordered list. A general node graph is rejected: it makes copying, comparing and the AI interface harder.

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
- A `ProfileStore` in `color` finds the data for a `ProfileId`. Profiles embedded in a photo are added by `rawio` and named by their
  content.
- If a profile is missing, the photo opens with the default one and a visible warning, and the saved name is kept.

### Positions in the image

- Stored positions, such as masks and spots, are 0 to 1 of the sensor's active area. They stay correct when the crop changes.
- Positions in commands are 0 to 1 of the whole upright, cropped image, also when the client rendered only a region of it.
- Each state has a revision number, returned by `get_edit` and `render_preview`. A command with a position must pass it. If the
  crop or rotation has changed since, the command fails with "image changed, render again" and does not hit the wrong place.
- One `Geometry` type in `color` converts between them. It is written before crop exists.
- Painted masks are stored as files next to the saved edit and named by their content.

### History

```cpp
struct HistoryEntry {
    std::shared_ptr<const EditState> state;
    std::string label;
    Actor actor;
    GroupId group;
};
```

- Each photo has its own history. Entry 0 is the state before the first edit, so every edit can be undone.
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
EditSession session = document.begin("Exposure", actor);
session.set(param::exposure, 0.5f);
session.set(param::exposure, 0.7f);
session.commit();
```

- A session is a patch being built. It holds **only the values the client has set**, never calculated ones. The preview shows the
  current state plus those values.
- `commit` applies the values to the current state and adds one history entry. `cancel` drops them.
- A slider drag is one session. An AI call is a session that begins and ends within the call.
- A session that ends without a commit is cancelled, also when its client disconnects.

### Saved files

An edited photo gets a small JSON file next to it (`IMG_1234.ARW.pixellight.json`) with the current state and the history. If the
folder is read-only, the file goes to the application data folder, under a name made from the photo's full path.

- The file is created at the first edit. Looking at a photo never creates one.
- Only one class in `core` knows where edits are stored, so the place can change later without touching anything else.
- Saving happens on a worker at most one second after a commit, and on exit. A crash can lose that last second, never the file:
  data is written to a temporary file, flushed, and swapped in.
- A file that cannot be read is renamed to `.corrupt` and reported, never overwritten.
- `format_version` describes the layout. A file from a newer PixelLight can be viewed but not changed.
  Unknown fields are kept and written back.
- The file on disk is checked when a photo is loaded and before each write. If another program changed it and there are no unsaved
  changes here, the version from disk is used with its history. Otherwise its state becomes a new entry "External change" with a
  visible notice, and the history from disk is dropped. The user's own steps stay. Nothing is merged.

The JSON file is the truth. A later SQLite catalogue holds ratings, search data and thumbnails, and can be rebuilt from the files.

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
| `list_photos`, `get_photo_info` | Find |
| `list_params`, `get_edit`, `set_params`, `reset_params` | All simple settings, including white balance |
| `set_tone_curve`, `set_profile`, `list_profiles` | Settings that are not single values |
| `set_white_balance_from_point`, `auto_white_balance` | Same as the picker and the button |
| `undo`, `redo`, `get_history`, `go_to_history` | History |
| `copy_settings` | From one photo to another, with chosen sections |
| `render_preview` | Small JPEG, histogram, share of clipped pixels |
| `export_start`, `job_status`, `job_cancel` | Long work |

Later, together with the gallery: `copy_settings` to many photos, as a job that reports failures per photo, and `undo_group`.

- Each call names the photo. The MCP layer holds no state of its own, because the protocol is stateless since version 2026-07-28.
- Job numbers are valid while the process runs. When the client goes away, the server finishes the file it is writing, cancels
  the rest, saves and exits.
- Full control means the same changes, not the same gestures. Zoom and scroll belong to a window; `render_preview` accepts a
  region instead.

### Safety

- Allowed folders come from the user's settings. Paths are resolved to their real location before the check.
- Exports get a new name when the file exists. Replacing is possible only for files PixelLight wrote itself. For this, exports
  are recorded in the saved file with size and time; a file changed since then counts as foreign.
- If deleting is added, it moves files to the recycle bin and needs confirmation by the user, for every client.
- File names and metadata are untrusted text. They are returned as separate, length-limited fields.
- Every change records who made it.

### User and AI at the same time

- Nothing is locked. Because a session holds only its own values, the AI can change white balance while the user drags exposure,
  and both changes stay. If both change the same setting, the last commit wins and both are in the history.
- One process owns the data, enforced by a lock. In the first version the MCP server runs without the app; if the app is already
  running, the server stays up and answers every call with "PixelLight is already running in another process".
- Later the app owns the core and the MCP server passes calls to it, so the user can watch the edits.

## 6. Rendering

```cpp
struct RenderRequest {
    PhotoId photo;
    std::shared_ptr<const EditState> state;
    Rect region;
    Size output_size;
    OutputFormat format;
    Priority priority;
    std::optional<ViewId> view;
};
```

- Preview, thumbnail, export and `render_preview` use the same call and the same code path.
- Order: linearise and demosaic, geometry (lens, rotate, crop, resize), colour, tone, output. Geometry may share a kernel with
  colour, as it does today.
- The demosaiced image is kept. Colour and tone always run. Tables are uploaded only when changed. More caching comes with the
  first expensive stage, noise reduction.
- A new request replaces a waiting one **with the same `view`**. Requests without a view, such as `render_preview` and export,
  are never dropped.
- `probe(photo, point, radius)` returns the average camera colour for the white balance picker.
- Reducing the size uses an area filter. Today's single bilinear read causes jagged detail in small images.
- The histogram is calculated only after a new preview.

### Image formats

The demosaiced image stays in 16-bit integers, because 16-bit float is coarser than 14-bit raw data in the brightest part. Later
stages use 16-bit float, and the preview output 8 bits. Reference images against 32-bit float must confirm this before it is final.

### Export

- One photo at a time is on the GPU.
- Work is split into strips that aim at about 8 ms each, so the preview can run in between.
- Today's demosaic processes the whole image at once in 16 x 16 blocks and needs up to 8 pixels around each block. Strips
  therefore start at a multiple of 16 and include 16 pixels of real data on each side.

### GPU layer

`napalm` stays, with changes:

- Errors are returned instead of ending the program.
- Device selection by capability, not by fixed platform number.
- The kernel cache is stored in the user's cache folder, with device and driver in its key.
- All work is submitted through one function that can take a lock, because Qt may share the queue later.
- Handing an image to the UI is a separate optional interface, not part of `Img`. The fallback is a copy of the preview.
- The CUDA backend is removed. It was never run on real data.

Order of backends: today's OpenCL, then Vulkan, then Metal if MoltenVK is not good enough. Kernels stay in OpenCL C. OpenCL is
the only backend until step 10. clspv or Slang for Vulkan is chosen then; the first experiment showed that clspv is workable.

## 7. Threads and jobs

| Thread | Work |
|---|---|
| Main thread | Client and core. Never waits for the GPU or a file. |
| Render thread | Owns the GPU context. Takes the most important request. |
| Workers | Decode raw files, embedded previews, JPEG writing, saving, analysis |

- The core has no thread of its own and no locks. It offers `post()` and `run_pending()`, and each program calls them from its own
  main loop. Work from other threads arrives through `post()`.
- Every command reports its result through a completion function on the main thread, either at once or later.
- A command for a photo that is not loaded waits in that photo's queue while a worker loads it. Commands for one photo run in the
  order they arrive.
- The MCP server reads requests on its own thread and can have several running. Each answer is sent when its command completes.
- States never change after creation, so they can be passed to other threads safely.
- Results return to the main thread as events. Clients redraw only on an event or on input.
- Priority: visible preview, visible thumbnails, export, analysis. Analysis pauses on battery.
- Every long job reports progress and can be cancelled.

## 8. Errors and tests

- Functions that can fail return a `std::expected` with an error code and a message. Exceptions from libraries are caught at the
  module border. No library ends the program.
- After a GPU failure the context is rebuilt, images are loaded again from the raw file, and the request is repeated once. Then
  the error is reported. Edits are not affected.

| Test | Needs GPU | Runs in CI |
|---|---|---|
| Colour maths against known values and the Python model | No | Yes |
| History, sessions, saved files, commands, client parity | No | Yes |
| `rawdecode` with small sample files | No | Yes |
| Reference images for each kernel and the whole pipeline | Yes | On a computer with a GPU |

## 9. How we get there

Each step leaves a working program.

1. **Experiment:** compile the kernels with clspv. This decides only the kernel language and does not hold up the next steps.
2. **Reference images** from today's pipeline, including its known bugs. They are compared as float values with a tolerance, per
   graphics chip.
3. **C++23** for all our targets, and removal of the CUDA backend and the old Qt app.
4. **`color` and `model`** separated from today's code, without `napalm` types.
5. **Core:** history, sessions, saved files, parameter and command lists, with tests that need no GPU.
6. **`rawio` and `render`** separated, still on OpenCL. Fix the known image bugs one at a time, each with new reference images.
7. **Command line, then MCP server.** Full AI control is reached here.
8. **ImGui app on the core.** The old `PixelLight` class disappears.
9. **Qt Quick app** with gallery.
10. **Vulkan backend,** then OpenGL sharing is removed.
11. **Copy style to many photos, group undo, batch export, blur detection,** then the catalogue.
12. **Linux, macOS, AI models.**

## 10. Decisions

| Decision | Choice | Main reason |
|---|---|---|
| Undo | Snapshots per photo | New settings get undo automatically |
| Edit format | Fixed sections | One correct processing order |
| Simultaneous edits | Sessions hold only their own values, no locks | User and AI do not block each other |
| Core and GPU | Interfaces in a separate `model` module | Core is tested without a GPU |
| Threads | Core on the main thread | Less code, no locks |
| UI | Qt Quick, LGPL, only in the client | Gallery and modern look. Replaceable. |
| Kernels | OpenCL C; clspv or Slang for Vulkan is chosen in step 10 | Keeps tested code |
| Truth of edits | JSON file next to the photo | Safe to move and back up |
| First full client | Command line and MCP | Proves the core has no hidden UI logic |

Not in the first version: named versions, painted masks, attached MCP, catalogue, AI models.
