# Plan: the gallery for sorting out photos

Written on 2026-12-26, after the first beta was tried on a laptop, and corrected after a review. G1 to G3 and G6 are built, see "Packages". The gallery of today is described in
[implementation-notes.md](implementation-notes.md), from "Work package C1" on.

## Goal

After a shoot the user opens the folder, goes through the photos quickly, keeps the best ones and edits those. Today the gallery is good at
finding and marking photos. It is weak at the step between: looking at one photo in full size without the editor, and choosing among similar ones.

PixelLight stays a program that works with folders. There is no library that photos must be brought into.

## Decided by the owner on 2026-12-26

- The gallery is for hobby photographers first. So the headings for days (G3) come before groups and comparing (G4, G5).
- On a closed group, marks and the recycle bin act only on the photo on top. Pasting settings, presets and exporting act on all photos of the
  group, because that is what users expect.
- Stars in XMP files are only read. PixelLight does not write into these files now.
- The switch for subfolders does not act on the root of a drive. The button does, when the user asks.

## What the beta showed

- One click on a drive starts to read everything inside it, because "Include subfolders" is on by default. On the development laptop, drive `E:`
  has 54,615 folders and 882 files with the ending of a photo. A plain count took 22 s. The program did not finish such a list while it was shown.
- The last folder is read again with all subfolders at each start.
- The arrow in the folder panel reads no photos. But to know whether a folder needs an arrow, `contentOf()` goes through its entries until it
  finds a folder, so a folder with many files and no subfolder is read to its end.

## What is known about users

The evidence is thin, so the order of the packages is a judgement and not a result.

- No independent study from the last years was found about how photographers use a gallery. Older ones (2002 to 2006) are about small home
  collections and are not used here.
- Lightroom sets what people expect: [58 % of 657 photographers](https://shotkit.com/photo-editing-software-survey/) edit in it (2025). The
  survey did not ask about sorting out.
- Lightroom Classic got automatic stacks and assisted culling in 2025. It helps with
  [bursts](https://www.michaelahlen.com/lightroom-classic-15-updates-for-wildlife-photographers/). In the
  [forum of Adobe](https://community.adobe.com/questions-675/p-assisted-culling-feedback-thread-lrc-1627467/index6.html) people complain about
  stacks that are too large, about stacks across folders, and about speed.
- Tags are known and [rarely used](https://arxiv.org/pdf/1702.01745) (2017, not about professionals).

Three to five photographers who sort a real shoot with G2 will tell more than this. It was planned before G4 and G5.
The owner postponed it (28 December 2026), so G4 is built before it. For groups the trial decides only whether they are on by default, and whether finer times
and serial numbers are needed.

## Rules

- A folder never looks empty when there is something inside it.
- Nothing reads a whole drive without being asked, and everything that takes long can be stopped.
- The program can suggest. It never marks or rejects a photo by itself. What it hides, such as the photos of a closed group, has a visible number.
- An action never changes a photo when the user cannot see that it is meant.
- Rules that stay: a photo keeps its index until another list is opened, elements only for visible cells, the files are the truth and the
  catalogue can be deleted.

## G1: folders without reading everything

**Setting.** Subfolders are off by default. The stored value of today says nothing about what the user wants, because it is always written. So
there is a new key in `settings.json`, and the old one is removed, because unknown keys are kept. The release notes mention it. Who wants the
old behaviour turns the switch on once.

**Tiles.** Subfolders of the shown folder are tiles above the photos. A double-click opens one, Backspace opens the folder around it. Tiles are
not photos: they are no part of `Gallery::photos()`, of the selection, or of any action on photos.

- The names come from `system::folderNames()`, which leaves out hidden folders.
- Up to four small pictures on a tile come from the catalogue and the thumbnail cache. Nothing is read from the disk for a tile, so a folder
  that was never opened has a plain icon. `PhotoCatalogue::find()` returns every photo inside a folder, so this needs a new question with a limit.
- A filter does not hide the tiles, because it stays when another folder is opened. A year folder would look empty again. A text search and
  "All photos" hide them, and so does showing all photos inside.
- A subfolder for JPEGs (`core::isJpegSubfolder()`) has no tile when all its JPEGs belong to raw files of the shown folder. "Export" has one.
- The text for an empty folder is only shown when there are no tiles either.
- `placesOf()` drops changes of folders when subfolders are off. The tiles need them.

**Keyboard.** The cursor of today is the index of a photo, so a folder with only tiles would have none. The view gets a cursor that can be on a
tile. Arrow keys go from the last row of tiles to the first row of photos and back, Enter opens what has the cursor. While it is on a
tile there is no current photo, so no action has one.

**"Show all photos inside".** A switch in the filter bar, where it stays visible, so that there is a way back. It holds for this folder until another
one is opened, and does not change the setting. `Application::showFolder()` compares the state of the gallery with the setting today, so it
has to know about this choice.

**Reading.** With subfolders, for both this switch and the one in the folder panel:

- Hidden and system folders are left out, such as `$RECYCLE.BIN` and `System Volume Information`. A hidden folder that the user opens itself is
  shown. `std::filesystem` does not tell which folders are hidden, so the code in `folders_windows.cpp` is used.
- `keepFolders()` forgets each known folder that is not in the list of existing ones, and with it the sharpness scores. So the folders that were
  left out belong into this list. Otherwise the window and `find_photos`, which does read hidden folders, would delete each other's entries.
- A line shows the number of folders read and photos found, with a button to stop. What was found stays, and the line says that the list is not
  complete.
- After a stop, `Gallery` knows that its list is not complete. Until it is read again it takes changes only from folders it has read.
  Today the watch covers the whole tree, and when it loses track everything is read again, so the reading would go on by itself.
- "Tidy JPEGs" goes through the subfolders on its own. It only gets the folders that the gallery has read, and is off after a stop.
- The switch in the folder panel does not act on the root of a drive or of a shared folder, as `driveOf()` defines it. There it is shown as not
  active, with the reason. "Show all photos inside" works there.
- `contentOf()` gives up after a number of entries and answers `HasFolders`. A wrong arrow goes away when it is clicked.
- Learning a look has its own switch and its own reading. It leaves out hidden folders too, and stays on by default, because the user starts it.

**"All photos"** are the folders that were opened once. Until now a click on the folder of the collection was enough for all of them. Now only
visited folders are known, so the tip says how to add the others: open the folder of the collection and show all photos inside.

**Where a photo is from.** With photos of subfolders, and with "All photos", the cell shows the folder in addition to the time.

**Import.** `importedPhotos()` opens only the last day when subfolders are off and several days were imported. With the new default the other
days would seem to be missing. So after an import of several days the gallery opens the folder around them as with "Show all photos inside".
When that is the folder of the whole collection, it stays at the last day as today, and a notice names the other days. With a
format without a year folder that is always so.

Done when: a click on `E:` shows tiles in less than 0.5 s and reads no subfolder, a stop takes effect in less than 0.5 s on a local drive and nothing
is read afterwards, a year folder of the standard layout shows the tiles of its days with and without a filter, and all of it works with the
keyboard alone. `explorer_checks.cpp` and `file_checks.cpp` expect subfolders by default and have to change.

## G2: large view

Space opens the current photo over the whole window, Space or Escape goes back to the grid, with that photo selected. Enter or E opens
the editor from there. In the grid, Enter and a double-click still open the editor. From the editor, G goes to the grid, not back into this view.

| Key | Does |
|---|---|
| Left, Right, Home, End | Another photo of the shown ones. Up and Down do the same as Left and Right |
| 0 to 5, P, X, U | The mark, as everywhere |
| Z or a click | 100 % at this place and back. The place stays when going to the next photo |
| Wheel | Zooms at the pointer, as in the editor |
| I | Time, camera and exposure, with the same setting as the panel in the gallery |
| F | The filmstrip |

- **Everything has something visible.** A strip at the bottom shows the name, the place such as "12 of 340", and the stars and flag, which can be
  clicked. It has buttons to go back, for the editor and for "next photo after a mark". The way in is also a button on the cell under the
  pointer and a line in the context menu. A tablet version will need the same controls.
- **The bar must be noticed.** The owner did not see the first one. The place among the photos is the largest text, then the name, and the folder beside it.
  The data of the photo is a second line in the bar, so it hides nothing of the photo and is readable whatever the photo looks like.
- **Filmstrip**, asked for by the owner on 2026-12-28 after the first version: the photos around the current one, which stays in the middle, above the
  bar. A click goes there. F or a button hides it, which is remembered, and the photo gets the room.
- **Which picture.** For a photo without edits the preview stored in the file. It has the look of the camera and can differ from the editor.
  That is accepted, because it is there at once. For a photo with edits a rendered picture, and until it is there its own thumbnail, enlarged,
  with a sign that it is not final. The preview of the camera is never shown for it, because crop and look would jump. Such a photo has the same
  badge as in the grid. A photo without a stored preview is rendered too.
- **Thumbnails.** The grid only keeps those near its visible rows, so the view asks for the ones of its photo and the neighbours itself.
- **Rendering** starts when the key is no longer held, because it cannot be stopped once it runs.
- **100 %.** Some cameras store only a small preview. Then the renderer makes the picture, and the small one is not enlarged as if it were sharp.
- **Colours.** The preview can be in Adobe RGB. `PhotoInfo::preview_colours` says so, but nothing in the window uses it, also not for
  thumbnails. Both are converted, otherwise a photo would change its colours when it is opened.
- **Reading ahead**, only after the current photo is shown. With a power cable: the next two photos in the direction of travel and the one behind.
  On battery or while the computer saves energy: only the next stored preview, never a render, because that photo is almost surely wanted and the
  work is only done earlier. At 100 % only the next one. Never when memory is short.
- **Next photo after a mark** is off by default, because the same keys would otherwise behave differently in the grid, here and in the editor.
  A switch in the strip turns it on, only in this view, and it is remembered. The filmstrip shows the photo that was left with its mark.
- **Only the shown one.** In this view every action goes to the photo on the screen, also when several are selected in the grid: marks, Delete,
  renaming, copying and pasting settings, export. `Shared::chosenPhotos()` decides that for all, not each action. A selection of several
  stays until another photo is shown, which ends it, as an arrow key does in the grid.
- **The order stands still.** Today a photo that no longer fits the filter leaves the list 0.25 s after the mark, and when sorted by rating it
  moves. While the view is open, the order stays. It is made again when the view closes, and the cursor goes to the photo that was shown last,
  or to its neighbour when the filter hides it.
- **Keyboard.** The view takes the keyboard from the folder panel, otherwise the arrow keys would move in the tree. Escape closes the view before
  it changes the selection. Space has no name in `key_table.cpp`, and `keyFor()` refuses it, so it is added there.
- **Scope of keys.** The view is a third scope in `actions.h`, beside gallery and editor. Shift with arrows, Ctrl+A and the keys for folders do
  nothing in it. G closes it, and Ctrl+Z goes to the photo that it changes. On a tile, Space does nothing.

`JpegPictures` reads, turns and uploads a picture and drops old requests, so it is the base. Its source can also read the previews of raw files, but
it takes the size of the sensor as the size of the picture, which is wrong for a preview.

Before building: a tool measures, for the test photos of each camera, the size of the largest stored preview and the time to read and decode it.
Done, see "Large view of the gallery" in implementation-notes.md: Canon has the full size, Olympus 3200 x 2400, Sony only 1616 x 1080.
The aim depends on that.

Aim, for photos without edits and with a stored preview, from an SSD: the next photo in 50 ms when it was read ahead, 200 ms otherwise.
The aim for 100 % and its limit of memory come from the measuring tool too.

**First version, for the owner:** Space, Escape, going to other photos, the strip with marks, stored previews with one read ahead, the order that
stands still, and Enter. A photo with edits or without a preview shows its enlarged thumbnail with the sign, without rendering. Delete, renaming,
pasting and export are blocked in it. The version for the trial adds 100 %, rendering, the switch and the other actions, because judging the
focus is half of sorting.

## G3: headings for days

Only when sorted by time. A heading has the weekday, the date and the number of photos. When all of them come from one subfolder, its name is
there too, so the name of an event is visible, but not when it is only a date. A click on the heading selects the day.

- The sections come from G1b: a list of blocks, each with its own `Grid`, as `DialogTiles` has them already. `Grid` itself does not change.
- A day is a date of the camera's clock. A party after midnight is split. Finding events by gaps in time is not part of this. A photo without a
  capture time belongs to the day of its file, as in the sorting.
- The order changes once when all capture times are known. Until then there are no headings, otherwise they would jump. Photos that arrive
  later, during an import, do not take the headings away.

Done when: scrolling and the longest frame stay within the numbers of "Work package C7", and clicking a heading selects exactly its photos.

## G4: groups for bursts

State: done. The files, and what was decided while building, are in `implementation-notes.md`.

Photos of one camera and one folder that follow each other closely are one group, shown as one cell with a number. The key B opens and closes it.

- **Off by default.** A switch above the photos turns groups on, and the choice is remembered. A portrait session with a photo every second would become
  one group, so the trial decides whether they are on by default.
- **Rule.** Each photo is at most 1 s after the one before, and there are at least three. The time can be set to 1, 2 or 5 s. No picture is
  compared. That is fast and can be explained. Exposure brackets become groups too.
- **Limit of the data.** Only whole seconds are read and stored, so 1 s can mean almost 2 s. Two cameras of the same model are mixed, because
  there is no serial number. Adding both means new fields in `rawdecode`, new columns and reading the header of every photo again.
  That is only done when the trial shows that it is needed.
- **Not by a new version of the catalogue.** `CacheFile` deletes the file when the version changes. That would lose the sharpness scores and
  the list of known folders, on which "All photos" depends. New columns need a real change of the table.
- **A list between the photos and the grid.** `Gallery::shown()` stays the list of all photos that fit. A second one, with a closed group as one
  entry, serves the grid, the selection with Shift and Ctrl+A, the count, and the neighbours in the large view and in the editor. So the arrow keys go
  over a closed group as over one photo. The catalogue and the commands do not know groups.
- **Which photo is on top.** The picked one, then the one with the most stars, then the sharpest if it was measured, then the first. It is
  chosen when the folder is opened and when a group is closed, not after each mark. Otherwise a mark would put another photo under the cursor.
- **Actions.** On a closed group, marks, the recycle bin and renaming act on the photo on top only. Pasting settings, presets, resetting and
  exporting act on all its photos. Copying settings takes them from the photo on top. So there are two lists of chosen photos, and each action
  says which one it uses. The bar for the selection shows both numbers, such as "3 photos, 15 with closed groups", and the message after an
  action, the export dialog and undo name the number of photos that were really changed. To mark or delete all, open the group and click on
  its number, which selects them.
- **Taking apart.** "Do not group these" holds until the folder is closed. To remember it, it would have to be stored with the photos. That comes
  only if people miss it.
- Groups are formed after the filter, and only when sorted by time.
- **Sharpest photo.** It gets a small mark after the user has started the measuring. Today that stops when the sorting is not by sharpness, so it has to
  work with every sorting. The rule that nobody measures without being asked stays. A sharp background can win over a face that is not sharp, so
  the help text says that it is a hint.

Done when: with a folder of real bursts every action changes exactly the photos named above, and undo brings all of it back.

## G5: comparing two photos

The key C in the grid, for the selected photos, or for the photos of an open group. With one photo or more than four a notice says what is
possible. They are side by side. Zoom and position are the same for all, as a share of the picture. The arrow keys choose one, and a mark goes to
that one. Delete takes it out of the comparison and never deletes a file here, which needs an exception as for spots.

- It uses the pictures of G2. All pixels take about 5.3 MB of graphics memory for each megapixel: four photos with 24 megapixels 0.5 GB, with 45
  almost 1 GB. They are loaded only when zooming in and freed at the end. With little graphics memory the pictures are smaller.
- `Comparison`, and the action `compare`, are for one photo before and after its edits. This gets a class and a name of its own.
- Moving the pictures so that a subject is at the same place is not part of this.

**First version (2026-12-28): two photos.** How it differs from the plan above:

- C also works in the large view, and it leads back there. A closed group is opened.
- More photos than places are possible. Left and Right choose the active one, Up and Down put another photo in its place while the other one stays.
  So the best photo of a burst can stay on one side while the rest passes on the other.
- Delete takes the active photo out, and the next one comes. The last one stays, so that a further Delete cannot reach the gallery and its recycle bin.
- All actions that change files, settings or other photos are off with a notice, also undo, because it could change a photo that is not visible.
- Afterwards only the active photo is selected.
- The small map of the editor is there too, over the active photo.

Done when: four photos zoom and move together without a frame over 33 ms on both chips of the development laptop, and the memory is free afterwards.

## G6: stars in XMP files

Lightroom, Bridge and others keep stars in `IMG_1.xmp`, darktable in `IMG_1.CR2.xmp`. PixelLight moves and renames these files but reads nothing in them.

- **Reading.** `xmp:Rating` from 1 to 5 is used when the photo has no small file of PixelLight, and -1 becomes "rejected". When there is one, its
  mark counts, also when it says "no stars". So stars that were taken away do not come back. Colour labels are left out, because programs name them
  differently.
- **Writing** is not planned now, because the files belong to other programs.
- A file `IMG_1.xmp` can belong to the raw file and to the JPEG beside it. It counts for the raw file.
- The names in a folder are known anyway, so only photos with such a file cost time. It is measured with a collection from Lightroom.
- Changes by another program are only seen when the watcher also looks at `.xmp` files.
- The XMP toolkit is already part of the program for the DNG SDK. How it behaves with damaged files is checked first.

Done when: the stars of a folder from Lightroom and one from darktable are right, and a damaged file changes nothing else.

## Later

- Writing stars into XMP files. If it comes, it is off by default and changes only the rating in files that exist already.
- A filmstrip in the editor too (the large view has one), albums, tags, one mark for a whole group at once, finding similar pictures by their content.

Not planned: faces, a map, search by words with an AI model, and rejecting photos automatically.

## Packages

| # | Package | Depends on | State |
|---|---|---|---|
| G1a | Setting off by default, reading that can be stopped, hidden folders, `contentOf()`, import of several days | | Done |
| G1b | Sections in the grid, a cursor for tiles, a name for Backspace | | Done |
| G1c | Tiles, "Show all photos inside", folder on the photo | G1a, G1b | Done |
| G2a | Tool that measures the stored previews of the test photos | | Done |
| G2b | A name for Space, one photo for all actions, an order that stands still | | Done |
| G2c | Large view, first version, with the bar and the filmstrip that the owner asked for | G2a, G2b | Done |
| G2d | Version for the trial: 100 %, rendering, the switch for the next photo after a mark, the other actions | G2c | Done |
| Trial | Three to five photographers sort a real shoot | G2d | |
| G3 | Headings for days | G1b | Done |
| G4 | Groups for bursts | G3 | Done |
| G5 | Comparing photos | G2d, Trial | Done with two photos. The owner decided on 2026-12-28 that three and four are not needed. Not tested on the laptop chips |
| G6 | Reading stars from XMP files | | Done, not yet tried with real files of Lightroom and darktable that have stars |

G1 comes first, because it repairs something that disturbed in the beta. Its three packages are released together: without the tiles, a year folder
would look empty. G2 is the largest gain for sorting out. G6 is small and can be done at any time.

Each package has its part of `--check-gallery`, texts in all languages, its keys in `logic/actions.h` and a part in the manual. The numbers in
"Work package C7" for scrolling and for the longest frame must not get worse.
