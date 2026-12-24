# Fewer files per feature

Measured on 2026-12-24: the comparison slider changed 28 program files, stars and flags 26. A design review found the causes below.
The behaviour, the edit files, the commands and the MCP names stay the same in every step.

## Causes

1. Two lists of actions (`UiAction`, `KeyCommand`) and three places that dispatch them (`run`, `moveInGallery`, `act` in `application.cpp`).
2. Every value of the window is listed three times: in `WindowContent`, in the binding and in the comparison in `ui.cpp`.
3. `Application` owns the path of the picture and names every pointer tool, besides the loop of the window.
4. Features are wired by hand in `startCore`, `step`, `isSettled` and `content`.
5. A simple edit setting is written in four switches of `core`.

The modules, the split of `logic/` and `app/`, the `*_tasks` classes, the controls made from the parameter list and `render_setup.cpp` are fine and stay.

## Steps

Each step is merged alone.

| Step | What | When |
|---|---|---|
| 1 | One table of actions (`logic/actions`) with name, key and scope, and one dispatcher | After the JPEG viewer is merged |
| 2 | States of buttons come from this table; one list of window fields for binding and comparing | With 1 |
| 3 | `app/picture_flow`: requests, shown pictures, before, comparison and tones move out of `Application` | After 2, before the colours of the monitor |
| 4 | `logic/photo_tool`: one interface for crop, picker, moving the photo, compare line and spots | After dust removal is merged |
| 5 | `app/part.h` with shared services, so `Application` goes through a list of parts | Before the next function of the gallery |
| 6 | Done. `command_list.cpp` only puts the lists together. The commands are in `photo_`, `edit_`, `job_` and `file_commands.cpp`, the shared helpers in `command_support.h` | |
| 7 | Done. The entry of a plain number or switch in `param_list.cpp` names its field, and reading, writing, copying, saving and loading use it. White balance, curve, noise reduction, crop, turn, spots and the old meaning of shadows have their own code | |

Not worth it: plugins that register themselves, an event bus, a split of `main.rml` or of the texts, a layer for other platforms now.

## Rules for new features

1. A feature adds its own files. In `application.cpp`, `ui.cpp` and `command_list.cpp` it adds only lines that register it.
2. Buttons and keys go into the table of actions (from step 1).
3. The behaviour of a tool is a class in `logic/`. `app/` only connects RmlUi and SDL.
4. Pointer handling goes through `PhotoTool` (from step 4), not through another condition in `Application`.
5. Ranges, labels and defaults come from the parameter list.
6. New commands go into the `*_commands.cpp` of their area. Names never change.
7. A part asks for a frame or a time. It never draws or polls by itself.
8. Pictures stay on the graphics card. No feature reads pixels back for showing them.
9. The first version has what is needed every day. Few tests, for what could damage photos, edits or pictures.
