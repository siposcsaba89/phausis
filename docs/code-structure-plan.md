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
| 4 | `logic/photo_tool`: one interface for crop, picker and spots | Done |
| 5 | `app/part.h` with shared services, so `Application` goes through a list of parts | Done, see below |
| 6 | Done. `command_list.cpp` only puts the lists together. The commands are in `photo_`, `edit_`, `job_` and `file_commands.cpp`, the shared helpers in `command_support.h` | |
| 7 | Done. The entry of a plain number or switch in `param_list.cpp` names its field, and reading, writing, copying, saving and loading use it. White balance, curve, noise reduction, crop, turn, spots and the old meaning of shadows have their own code | |

Done differently in steps 1 to 4:

- A field of `WindowContent` that only a button used is gone. Those that other elements use too (`folders_shown`, `info_shown`, `with_subfolders`,
  `in_gallery`, `shows_before`, `tool`, `can_change`, `can_mark`) stay beside the state of the button.
- The struct and its list of names are two places in one file. A macro could join them, but nobody would like to read it.
- "Enabled" is only how the button looks. The key runs the action nevertheless, because some of them say why nothing happens (a JPEG).
- The scope is only for the keys. A key outside its scope goes to the focused element.
- The open tool and the time a frame waits for its picture stay in `Application`.
- Moving the photo is no tool: `PhotoTool` itself leaves everything to the photo, and `Application` moves it. The compare line has an element of its own and
  exists only while no tool is open, so it stays beside the tools.
- What only the crop tool has (its own undo, the whole photo without zoom, its panel) stays as conditions in `Application`. An interface with one user helps
  nobody.

A new button that can be pressed or not needs: a line in the table (`logic/actions.h`), a line where the feature registers it, the button in `main.rml` and
its texts. Before, it also needed two enumerations, two lists of names, up to three `switch`, a field, its binding and its comparison.

A new tool of the editor needs: a class in `logic/` that derives from `PhotoTool`, a value in `Tool` and its name in `ui.cpp`, two lines in `startCore()`, its
actions, and when it draws something its element and two lines in `PictureFlow::requestPicture()`. Pressing, moving, releasing, clicks, the wheel, the cursor, Escape and timers need no more lines.

A new feature of the window needs: a class of its own in `app/` that derives from `Part` (`app/part.h`), and one line in `Application::startParts()`. The part
gets `Shared` (workspace, settings, texts, dialogs, editor, gallery ...) and registers its actions, describes its fields of the window, opens the lists of its
buttons, hears the events of the system and says when it wants to be updated. `Application` goes through the list of parts and doesn't know the features.
Before, it also needed a member, its construction with callbacks, its destruction in the right order and lines in up to six functions.

The settings file is read and changed only through `common::SettingsStore`. A change goes into the file as it is then, so the window and the MCP server keep
each other's changes. `subscribe()` is for parts that must hear of a change.

A setting for the first page of the settings window needs no line there: the part returns a field from `Part::settings()`. An action that the user can give
another key has an `area` in `ACTIONS` and its name as `action_name.*` in the texts. Texts and menus never contain a key: `{hint.undo}` and `{key.undo}` in a
text, and `Shared::keyOf()` in a menu, give the present one.

Done differently in step 5: the picture flow, the pointer tools and the explorer are no parts. They were there before the list, others need them, and the order
of their ends matters. Opening photos, zoom, the tools and the menu stay in `Application`, too.

Not worth it: plugins that register themselves, an event bus, a split of `main.rml` or of the texts, a layer for other platforms now.

## Rules for new features

1. A feature adds its own files. In `application.cpp` it adds one line in `startParts()`, in `ui.cpp` and `command_list.cpp` only lines
   that register it.
2. Buttons and keys go into the table of actions. The feature adds what they do in its `addActions()`.
3. The behaviour of a tool is a class in `logic/`. `app/` only connects RmlUi and SDL.
4. Pointer handling goes through `PhotoTool`, not through another condition in `Application`.
5. Ranges, labels and defaults come from the parameter list.
6. New commands go into the `*_commands.cpp` of their area. Names never change.
7. A part asks for a frame or a time. It never draws or polls by itself.
8. Pictures stay on the graphics card. No feature reads pixels back for showing them.
9. The first version has what is needed every day. Few tests, for what could damage photos, edits or pictures.
