# The layout for fingers (C1)

Accepted by the owner on 2026-12-28 with the five answers below. The editor, the gallery, the large view and the setting are built (steps C3 and C4), see the end. The drawings are in `build/touch_design` (not in the repository): `touch.html` can be
tapped through, `pictures` has every screen sideways (`fekvo`) and upright (`allo`). Colours, icons, names and texts are those of the program.

All sizes are in dp. The tablet has 1164 x 777 sideways and 777 x 1164 upright. Today the system bars take 81 of the height.

## The main ideas

1. **One way in, one way back.** Gallery, a tap opens the large view, "Szerkesztés" opens the editor. Back goes one step up, also with the back
   gesture of Android. The switch Galéria / Szerkesztés is not needed.
2. **The photo gets the room.** The tools are a row of eight names. A tap slides one group in, a second tap slides it out. A tap on the photo hides
   everything.
3. **The hands stay where they are.** What is used all the time is at the lower left and right edge, under the thumbs.
4. **Nothing is only a gesture.** Every swipe, double tap and long press also has a button.
5. **Nothing is lost by accident.** Every mark and every edit can be undone with one tap.

## Sizes

| What | Size |
|---|---|
| Smallest target | 48 x 48 |
| Flags in the large view | 64 x 64 |
| Stars in the large view | 64 x 56 sideways, 58 wide upright |
| A slider, to be dragged anywhere on its row | 62 high |
| Corners of the crop frame | 60 around the corner |
| A point of the curve | can be taken from 40 away |
| The line of the curve | can be taken from 30 away |
| Top bar, bottom bar of the editor | 56, 60 |
| Names of the tools | 96 wide at the right, or 76 high at the bottom |
| Tools slid in | 304 wide at the right, or 324 high at the bottom |
| Text | 15, captions 12 to 13 |

The two grey text colours are lighter than on the desktop (`#b4b4bc`, `#93939c`), because a tablet is also used in bright rooms.

## Editor

- A landscape photo with tools open is 764 x 509 sideways and 777 x 518 upright. Upright it is about 467 x 311 today, so it gets almost three times
  the area. Without tools it is 991 x 661 sideways.
- Upright the sliders stand in two columns, so that a group fits without scrolling.
- While a slider moves, its value stands above the finger and everything but the photo, this slider and the histogram fades to half, as a trial
  (`--faded` in `ui/touch/editor.rcss`, 1 switches it off). The knob moves with the finger from where it is and does not jump to it. Up or down
  scrolls, as now.
- A tap on the curve adds a point, and a finger that goes down on the line or near it adds one and moves it. A drag that begins elsewhere in the box only
  scrolls. A double tap on a point removes it.
- A double tap on a slider resets it. A tap on its value opens − and + for small steps, and "Alaphelyzet".
- An orange dot at a name says that something was changed there.
- White balance picker and spots show a magnifier above the finger, because the finger covers the place.
- A swipe over the photo goes to the next one, but not while it is zoomed. The arrows at the bottom always work.
- "Profil" is in the group "Szín". The histogram opens its choices with a tap.
- While cropping the other tools are locked until "Kész" or "Mégse".

**Variants, only sideways.** A: the tools stand beside the photo. B: they lie over it; the photo is larger but its right quarter is covered, except
while a slider moves. **A is recommended**, because the whole photo is always visible and does not change its size. Upright there is one way.

## Gallery

- Five photos in a row sideways, three upright. Small days stand next to each other in one row, so days with one photo no longer leave it empty.
- Folders slide in from the left. "Ez a mappa", "Minden fotó" and "Almappák fotói is" are there too.
- The filter is one row, which goes away when scrolling down and comes back when scrolling up.
- Choosing starts with a long press or with "Kijelölés". Then taps add photos, the circle of a day adds the day, and a long press on another photo
  adds all between. What can be done with them is at the bottom.
- Import is a page of its own. Export stays a dialog and can hand the result to another program.

## Large view

- Sideways the flags are at the left edge and the stars at the right, in columns of 72; the photo has 1020 x 680 and nothing covers it. Upright
  they are in one row below the photo.
- A swipe sideways only changes the photo. It never marks.
- After a mark the next photo comes. For 3.5 seconds a small picture of the marked one with "Visszavonás" stays, and the undo button is always there.
  The same star or flag again takes the mark away. The jump can be switched off with one button.

**Variants.** A: marks only with the buttons; up and down does nothing. B: also pull the photo up for "Kiválasztott" and down for "Elutasított". It
counts only after 110, a label shows it before the finger is lifted, and it is undone in the same way. **A is recommended**, with B as a
setting that is off at first.

## Bursts and two photos

A closed burst is one tile with a number, a tap opens it in a frame with its own buttons. Two photos stand side by side, upright one above the other
(735 x 490 each). Both zoom together and each has its own marks and arrows, so there is no "active" photo.

## Where each action is

| Action | Place |
|---|---|
| `open_folder`, `new_folder` | Folders |
| `open_photo` | Gallery ⋮ (not drawn) |
| `import` | Gallery, top bar |
| `export` | Editor top bar, chosen photos, large view ⋮ |
| `show_gallery`, `show_editor` | Back; "Szerkesztés" in the large view |
| `undo`, `redo` | Editor bottom left; large view and two photos: undo only |
| `show_history`, `reset_all` | Editor, top bar |
| `cancel` | Back, ✕, "Mégse", or a tap beside a menu |
| `dismiss_notice`, `stop_reading`, `read_again`, `stop_measuring` | In the notice itself (not drawn) |
| `open_manual`, `settings` | ⋮ in gallery and editor |
| `problem_report`, `screen_colours`, `tidy_jpegs` | Gallery ⋮ |
| `copy_settings`, `paste_settings` | ⋮ in editor, large view and for chosen photos; "Beillesztés" for chosen photos |
| `choose_settings` | Chosen photos ⋮ |
| `rename`, `recycle` | ⋮ of chosen photos and of the large view |
| `rate_1` to `rate_5`, `pick`, `reject` | Large view, chosen photos, two photos; editor: the marks at the bottom |
| `toggle_pick`, `toggle_reject` | The same flags; they are always switches here |
| `rate_0`, `unflag` | A tap on the mark that is set |
| `search`, `clear_search` | Gallery, top bar |
| `toggle_folders` | Gallery, top left |
| `toggle_subfolders`, `show_folder`, `show_all`, `show_inside`, `open_parent` | Folders |
| `toggle_info` | ⋮ in large view and editor, and for one chosen photo |
| `group_photos`, `reverse_order` | Gallery, view menu |
| `measure_sharpness` | Open burst: "Legélesebb megkeresése"; view menu when sorting by sharpness (not drawn) |
| `toggle_group`, `ungroup` | Tap on the burst, "Bezárás", "Szétbontás"; large view ⋮ opens it |
| `filter_picked`, `filter_unflagged`, `filter_rejected`, `clear_filter` | Filter row |
| `large_view`, `open_selected` | Tap on a photo |
| `large_previous`, `large_next` | Swipe, or a tap in the filmstrip, which scrolls without changing the large photo. The slider above it changes its height, for each direction of the screen. Upright it lies higher, with the marks under it, always in the same place, and the photo is in the middle of the area above |
| `large_zoom`, `beside_zoom`, `toggle_zoom`, `zoom_full`, `zoom_fit` | A button with the real zoom ("100%" outside the editor), which leads back to the whole photo while it is zoomed. Double tap, two fingers |
| `toggle_filmstrip` | Large view ⋮ |
| `next_after_mark` | Large view, button →\| |
| `side_by_side` | Chosen photos, open burst, large view ⋮ |
| `beside_previous`, `beside_next` | Arrows under each photo |
| `select_all`, `clear_selection` | "Mind" and ✕ while choosing |
| `previous`, `next` | Editor: arrows at the bottom, or swipe |
| `toggle_map` | Editor ⋮ |
| `mark_clipping`, `count_visible` | Histogram; upright after a tap on it |
| `show_before`, `compare` | Editor, bottom bar |
| `pick_white_balance`, `auto_white_balance` | "Fehéregyensúly" |
| `crop`, `toggle_crop`, `spots`, `toggle_spots`, `gradients`, `toggle_gradients` | Names of the tools |
| `adjust` | Any other tool name, or closing the tool |
| `turn_left`, `turn_right`, `swap_crop_sides`, `reset_crop`, `cancel_crop`, `finish_crop` | "Vágás" |
| `toggle_circles`, `remove_spot` | "Foltok" |
| `draw_linear_gradient`, `draw_radial_gradient`, `gradient_outside`, `remove_gradient`, `toggle_circles` | "Átmenetek" |

Left out:

| Action | Why |
|---|---|
| `minimise`, `maximise`, `close`, `full_screen` | Android does this |
| `go_left`, `go_right`, `go_up`, `go_down`, `go_page_up`, `go_page_down`, `go_first`, `go_last` | Scrolling replaces them |
| `select_left`, `select_right`, `select_up`, `select_down`, `select_page_up`, `select_page_down`, `select_first`, `select_last` | A long press on the last photo replaces them |
| `large_first`, `large_last` | Quicker in the gallery |
| `beside_left`, `beside_right`, `take_out` | No active photo, and always two |
| `menu` | There is no right click; the ⋮ buttons have its entries |
| `collapse_folders` | Few folders on a tablet; each closes with a tap |

With a keyboard connected, the keys can keep working. That costs nothing in this layout.

## On a phone

Not drawn. It would be the upright layout with one column of sliders, a lower tool sheet, the names of the tools to be scrolled sideways, two photos
in a row, and more of the top bar in ⋮. The large view stays as it is upright, with smaller gaps between the stars.

## Decided by the owner

1. Tablet sideways: the tools stand beside the photo (A).
2. Sorting: the buttons mark. Pulling the photo up and down (B) is a setting that is off at first.
3. The next photo comes by itself after a mark, with undo. On the PC this stays off at first.
4. A tap in the gallery opens the large view, and the editor is one tap further.
5. The bars of Android are hidden in the large view and the editor. A swipe from the edge brings them back.

## To be tried on the tablet

- The back gesture of Android starts at the left and right edge, where the flags and stars are. Taps are not affected, but a swipe that starts at the
  very edge may go back instead of to the next photo.
- Whether the thumbs reach the fifth star and the undo button without a new grip.
- `recycle` needs a bin for Android, which does not exist yet.
- Texts with "Kattints" need a second form with "Koppints".

## What is built (C3, 2026-12-28)

The editor in both directions, the sliders, curve, crop, white balance picker, spots and before/after, the setting "Elrendezés" (Automatikus, Számítógéphez,
Ujjakhoz), and Android's bars hidden in the editor, the large view and with two photos side by side.

Not built: the magnifier and the tap on the photo that hides everything.

Different from the drawing:

- A small step of − and + is the step of the arrow keys, for example 0.1 EV instead of 0.05.
- Two fingers zoom the photo also while spots are open. The size of a spot changes with "Kisebb" and "Nagyobb".
- The curve fills its box to the edge, as on the computer.
- "Csere", "Balra" and "Jobbra" are one row in both directions.
- ⋮ has no entry for the data of the photo. The small steps open where the value is, also over the names.
- The parts of the editor cannot be moved here, but the settings still have "Eredeti sorrend" with its text about the right mouse button.

## What is built (C4, 2026-12-29)

- **Gallery:** the bar, the filter row that goes away while scrolling down, small days beside each other, the folders from the left, the view menu,
  choosing with its bar, and a frame around an open burst. The mouse and the touch document use the same `Gallery`, `GalleryView` and `FolderView`. Sizes and
  the dense order are attributes of `#gallery` and `#tree` in `ui/touch`. What a tap means here is in `app/touch_gallery.cpp`.
- **Large view:** flags left and stars right, or one row upright, the swipe, the next photo after a mark, and the message with undo for 3.5 s. Going on after
  a mark is a setting of its own for fingers (`touch_next_after_mark`) and on at first. A double tap zooms, one tap does nothing.
- **Two photos:** one above the other upright, each with its own arrows, stars and flags.
- **Back** goes up in this order: dialog or menu, data of the photo, large view or two photos, small window, choosing, folders, search. In the editor: text
  field, a change that a finger still makes, small window, before/after, crop (kept, as with "Kész") or another tool, the chosen point of the curve, the open
  tools, then back to where the photo was opened. Only in the gallery it leaves the program.
- **A double tap on a mark** counts once: a tap within 0.3 s after the next photo has come is ignored.

Not built: marking by pulling the photo up and down, and import as a page of its own.

Different from the drawing:

- The language is only in the settings, not in ⋮ of the gallery. The ⋮ menus also have "Visszavonás" and "Ismét", because messages speak of them.
- "Almappákkal együtt", which counts for every folder, is only in the layout for the computer. "Almappák fotói is" is for the shown folder.
- Moving to the recycle bin is grey on Android, because the system has none that the program could use.
- JPEGs have the small sign "JPG" on their picture.
