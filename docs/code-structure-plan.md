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
| 1 | One table of actions (`logic/actions`) with name, key and scope, and one dispatcher | Done |
| 2 | States of buttons come from this table; one list of window fields for binding and comparing | Done |
| 3 | `app/picture_flow`: requests, shown pictures, before, comparison and tones move out of `Application` | Done |
| 4 | `logic/photo_tool`: one interface for crop, picker, moving the photo, compare line and spots | After dust removal is merged |
| 5 | `app/part.h` with shared services, so `Application` goes through a list of parts | Before the next function of the gallery |
| 6 | `command_list.cpp` is split by area, as presets, search and import already are | After dust removal is merged |
| 7 | Simple settings are read and written through the parameter list | After 6 |

Done differently in steps 1 to 3:

- A field of `WindowContent` that only a button used is gone. Those that other elements use too (`folders_shown`, `info_shown`, `with_subfolders`,
  `in_gallery`, `shows_before`, `tool`, `can_change`, `can_mark`) stay beside the state of the button.
- The struct and its list of names are two places in one file. A macro could join them, but nobody would like to read it.
- "Enabled" is only how the button looks. The key runs the action nevertheless, because some of them say why nothing happens (a JPEG).
- The scope is only for the keys. A key outside its scope goes to the focused element.
- The tool, the pointer and the time a frame waits for its picture stay in `Application`; the pointer is step 4.

A new button that can be pressed or not needs: a line in the table (`logic/actions.h`), a line where the feature registers it, the button in `main.rml` and
its texts. Before, it also needed two enumerations, two lists of names, up to three `switch`, a field, its binding and its comparison.

Not worth it: plugins that register themselves, an event bus, a split of `main.rml` or of the texts, a layer for other platforms now.

## Rules for new features

1. A feature adds its own files. In `application.cpp`, `ui.cpp` and `command_list.cpp` it adds only lines that register it.
2. Buttons and keys go into the table of actions. The feature adds what they do in its `addActions()`.
3. The behaviour of a tool is a class in `logic/`. `app/` only connects RmlUi and SDL.
4. Pointer handling goes through `PhotoTool` (from step 4), not through another condition in `Application`.
5. Ranges, labels and defaults come from the parameter list.
6. New commands go into the `*_commands.cpp` of their area. Names never change.
7. A part asks for a frame or a time. It never draws or polls by itself.
8. Pictures stay on the graphics card. No feature reads pixels back for showing them.
9. The first version has what is needed every day. Few tests, for what could damage photos, edits or pictures.
