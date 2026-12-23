# Plan: import from the camera

Written on 2026-12-23 after a review. Nothing here is built yet. It comes after the group rename (C12).

## What the owner decided

- The camera (Canon EOS 77D) is connected by USB cable. A card in a reader works too.
- PixelLight remembers what was imported and shows what was not.
- When there is a raw and a JPEG, the user chooses what to copy.
- The folder format can be set. The default is the one of the present collection, `2020/2020_08_01`.

## What is known already

- One entry per file, not per photo, so a JPEG can be imported later than its raw.
- A file is known when the size is equal, and the name is equal or the capture time is within 2 seconds. The second case finds renamed files.
  With an equal name but times more than a day apart it is another photo, because the numbers of the camera start again after 9999.
- The camera and a hash of the finished copy are stored too. The serial number is not part of the key, because the one the USB connection
  gives is not the one in the EXIF data.
- A file with the same name and size in the target folder counts as imported. This also covers a crash before the entry was written.
- Entries stay when the photo is renamed, moved or deleted. Importing again is possible.
- First use: the present collection can be read once. Whole days can be marked as imported, because deleted photos cannot be known.

## Copying

- Nothing on the camera is ever changed or deleted. The device is opened for reading only. Nothing is overwritten on the disk.
- First the free space is checked for the whole job.
- For each file: write to a temporary name and hash the data on the way, flush, read back from the disk and compare the hash, compare the size
  with the list of the device, open it as a photo, set the file time, rename. The raw of a pair comes last. Then the entry is stored.
- From a card in a reader the copy is compared with the original itself.
- The hash cannot show a wrong transfer over the cable, only a wrong copy on the disk.
- When the cable is pulled out or the camera switches off, the finished files stay and the next import goes on.
- Videos and other files must at least be counted in the dialog, because the owner will format the card. Copying videos comes in I5.

## Folders

- Fixed parts for year, month and day, checked with the rules for file names. The date is the capture time in the EXIF data of the raw, and the
  JPEG follows its raw.
- When exactly one folder starts with the name and a space, `_` or `-` follows, such as `2020_08_01 Balaton`, that one is used.
- JPEGs go beside the raw or into a subfolder. The owner has 18 folders named `jpg`, but the pairing knows only `JPEG`, so it must learn this first.

## Window

- First version: a dialog with one line per day, a check box, the number of new files and the target folder. After the import the gallery opens
  the new photos, and sorting them out happens there.
- Thumbnails from the device come later, because they depend on what the camera can do.
- No window opens by itself when a camera is plugged in. The gallery shows a button with the number of new photos.
- When no camera is found, a hint says that Wi-Fi in the camera must be off.

## Structure

- `core`: the interface `ImportSource`, the job, the folder format, the interface `ImportedStore`. The Windows part is one file, like the recycle bin.
- `catalog`: `ImportedStore` with SQLite, in the data folder and not in the cache, because it cannot be made again.
- Calls to the device can hang. They run on a thread of their own that can be given up, so cancelling and closing the program always work.

## Packages

| # | Package |
|---|---|
| I0 | Small read-only tool that tries the real camera: names, dates and ids after connecting again, speed, stopping a read, pulling out the cable, the same card in a reader |
| I1 | Entries for imported files, rule for known ones, folder format, reading the present collection |
| I2 | Source for a card or folder, copying, import job, command line |
| I3 | Dialog with the days. From here a card in a reader works |
| I4 | Source for the camera on the cable |
| I5 | Videos, MCP commands |
| Later | Thumbnails from the camera, renaming during the import, phones, Linux and macOS |

I0 comes first, because its results can change the key and I4.
