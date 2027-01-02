# Plan: import from the camera

Written on 2026-12-23 after a review. I1 to I6 are built. How it works and what differs from this plan is in
[implementation-notes.md](implementation-notes.md), in the two sections about the import. Missing: the rest of I0, and a try of I4 and I6 with the real camera, because
they were only tested with a simulated one.

## What the owner decided

- The camera (Canon EOS 77D) is connected by USB cable. A card in a reader works too.
- Phausis remembers what was imported and shows what was not.
- When there is a raw and a JPEG, the user chooses what to copy.
- The folder format can be set. The default is the one of the present collection, `2020/2020_08_01`.

## What is known already

- One entry per file, not per photo, so a JPEG can be imported later than its raw.
- A file is known when the size is equal, and the name is equal or the capture time is within 2 seconds. The second case finds renamed files.
  Built: the second case only counts for entries that come from reading the collection, because only there files are renamed.
  With an equal name the times must be equal too, or whole hours up to a day apart, because a card in a reader shows its times shifted in
  another time zone or in winter. Before, any two times within a day were enough. Uncompressed raws all have the same size, so that hid the
  photos of a second camera with the same numbers. For videos a day is still enough: their time can be the start or the end.
  The content is not compared: the stored hash is the one of the whole file, so every doubtful file would have to be read to its end. A known
  photo that is offered again does no harm, because the import finds the same file in the folder.
- The camera and a hash of the finished copy are stored too. The serial number is not part of the key, because the one the USB connection
  gives is not the one in the EXIF data.
- A file with the same name, size and time in the target folder counts as imported. Other programs change the times of files (of 300 raws of
  the collection 220 have no file time that fits), so then the time in the photo on the disk counts. Nothing is read from the source for this.
  It also covers a crash before the entry was written.
- In a picked folder on Android a copy cannot keep the time of the file, so there the time must not decide whether a photo was imported. File names
  stay as they are everywhere. See "Decided by the owner" in `android-plan.md`.
- Entries stay when the photo is renamed, moved or deleted. Importing again is possible.
  In the dialog a switch offers files again that are remembered but not in the folder of their day. They come without a tick, because the
  user can have deleted many of them on purpose, or moved them.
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
- JPEGs go beside the raw or into a subfolder. The owner has 20 folders named `jpg`. The pairing knows `JPEG` and `jpg` now; a new one is named `JPEG`.

## Window

- First version: a dialog with one line per day, a check box, the number of new files and the target folder. After the import the gallery opens
  the new photos, and sorting them out happens there.
- Thumbnails from the device come later, because they depend on what the camera can do.
- No window opens by itself when a camera is plugged in. The gallery shows a button with the number of new photos.
  Built: the button only names the camera, because counting would open it without being asked.
- When no camera is found, a hint says that Wi-Fi in the camera must be off.

## What the camera does

First run of I0 on 2026-12-23 with the 77D on the cable and 561 pairs (21.7 GB):

- The list of 1,122 files took 9.7 s, one file after another. The bulk interface does not work. A second pass over 200 files took 0.18 ms each
  instead of 8.6 ms, on the same connection. The dialog must fill while the list is read.
  A later run of the tool, with a new connection, took 0.24 s for the whole list, so only the first list is slow.
- Name and size are there for every file. The size was right for the 3 raws that were read.
- The creation time was 0 to 1 s after the EXIF time, the modification time 1 to 2 s after it and always even. So the creation time is the
  one for the key. This is from 3 raws only.
  Over the whole list the two differ by -1 to +3 s, so the modification time could miss the limit of 2 s.
- Reading: 34 to 37 MB/s, so 21.7 GB take about 10 minutes. The same raw read twice gave the same data.
- Seeking does not work. The EXIF data needs only the first 43 KB, but giving up a started read takes 0.4 s.
- Only one file can be read at a time, otherwise ERROR_BUSY.
- Cancelling from another thread ends a read after 0.5 s, and the connection works afterwards.
- Thumbnails are 160 x 120 and take 8 to 14 ms each, for raws too. So they can come earlier than planned.

Second run on the same day, with the owner at the camera:

- After connecting again, and after switching off and on, all 1,122 files had the same persistent ids and dates. Each first list after a
  connection takes 9.7 s again. The persistent id could let a later import skip known files, but it is not part of the key, because a card
  in a reader has none.
- Pulling out the cable during a read: the read ended with 0x8007001F after 1 s. Releasing and closing took no time and nothing hung. After
  connecting again, a new connection worked at once.
- After switching off, a call on the old connection returns 0x802A0002 at once. A new connection is needed.
- With Explorer open, and in the step for EOS Utility, listing worked and a raw was read at the same speed.

Not tried yet: a camera that switches itself off, and the same card in a reader.

## The camera over Wi-Fi

Asked for by the owner on 2027-01-02. For Windows, Linux and Android. The owner has imported with it from the 77D on
Windows, before the code was divided into these parts:

- `sockets`: connections, the same on every system. `socket_calls` has what differs.
- `device_search`: finds devices of any kind with SSDP.
- `ptp_ip_camera`: a `CameraDevice` that speaks PTP/IP, of any maker, only with operations that read.
- `network_camera`: what is special about Canon. `withNetworkCameras()` adds these cameras to the places of any system.

Tried with the 77D on that day, through the hotspot of a phone, with a script outside the program:

- The camera joins a network with its function "Remote control (EOS Utility)". Its own access point would take the internet from the computer.
  A public network keeps the devices apart, so nothing works there.
- It answers a search (SSDP) for `urn:schemas-canon-com:service:ICPO-WFTEOSSystemService:1` after 0.4 to 0.9 s when 1 s is allowed, and
  says goodbye when it is switched off.
- Through the hotspot, only 4 of 10 searches to the group were answered, after 1.2 to 5.3 s. All 10 sent directly to its address were answered
  within 1.1 s. So the program asks the group and every device the computer knows, once a second for 10 s: at the start, when the window gets
  the focus, when the import opens, and with the button "Search again". Otherwise it only listens, to save energy.
- It speaks PTP/IP on port 15740. The first connection came 2.3 s after the question, while the camera waited for pairing. A later one
  with the same id of the computer was answered at once, but connecting took 7 s.
- The standard operations work without the ones of Canon: the list of 1,205 objects in 50 ms, then 34 ms for the description of each, so
  41 s for all. A thumbnail in 54 ms. Reading a part of a file works, which it does not on the cable.
- A raw of 37.7 MB took 18.6 s and 19.0 s, 1.9 MB/s, with the same data both times. The cable gives 34 to 37 MB/s.
- The size in a description has 32 bits, so a file of 4 GB or more has a wrong size and is not imported.

- First import with the program on the same day: 8 files in 145 s. The try before it failed at once, because giving up a thumbnail dropped the
  connection and the camera did not take a new one immediately. So a small rest is now read to its end, and connecting again is tried for 10 s.
- What the camera said about its files is remembered until the program ends. After each new connection up to 8 of them are asked again, because
  the card can be another one: the camera makes the handles from the numbers of the files.

Not measured yet: how fast the remembered list comes back with the real camera. Not tried yet: a network at home, a camera that was paired with another id, whether one operation of
Canon gives the whole list faster, and Linux and Android with the real camera. The tests of the parts pass on Linux. For Android only our own
code was compiled.

On Android:

- The app needs the permission `INTERNET`. Without `CHANGE_WIFI_MULTICAST_STATE` it does not hear a camera that announces itself or says
  goodbye, only the answers to its own questions. This saves energy.
- Android does not tell which devices are near, so only the group is asked until a camera is known.
- An app for Android 17 (API 37) probably has to ask the user before it may use the local network. To check before the target is raised.

Other makers, from what others have found out (2027-01-02), nothing tried:

| Maker | Way | State |
|---|---|---|
| Panasonic | UPnP list and HTTP, also raw files of some models | Possible with reading only |
| Olympus, OM System | HTTP at a fixed address in the own network of the camera | Possible. Raw files are not confirmed, and perhaps the mode of the camera has to be changed |
| Sony | PTP/IP, announces itself | The camera accepts only an id that was set over the cable or by the program of Sony |
| Fujifilm | Own form of PTP/IP | Needs settings written to the camera, and some models give no raw files |
| Nikon | PTP/IP | How to find it and to pair with it is not known |

## Structure

- `core`: the interface `ImportSource`, the job, the folder format, the interface `ImportedStore`. The Windows part is one file, like the recycle bin.
- `catalog`: `ImportedStore` with SQLite, in the data folder and not in the cache, because it cannot be made again.
- Calls to the device can hang. They run on a thread of their own that can be given up, so cancelling and closing the program always work.
  A source that sends no file and no block for 30 s is given up like one that was disconnected, because over MCP and the command line nobody
  watches it. Only the time in which the source owes an answer counts, not writing or checking a copy. Reading a card again to compare it
  with the copy has no limit, because nobody knows which of the two drives is slow.

## Packages

| # | Package |
|---|---|
| I0 | Small read-only tool that tries the real camera: names, dates and ids after connecting again, speed, stopping a read, pulling out the cable, the same card in a reader |
| I1 (done) | Entries for imported files, rule for known ones, folder format, reading the present collection |
| I2 (done) | Source for a card or folder, copying, import job, command line |
| I3 (done) | Dialog with the days. From here a card in a reader works |
| I4 (done, tried with the real camera on Linux) | Source for the camera on the cable |
| I5 (done) | Videos. The MCP commands came with I2 |
| I6 (done, tried with the real camera on Linux) | Thumbnails in the import window, from the camera and from cards: a day opens to show its photos, single photos can be unticked. Loaded only for visible photos, never during the copying, because the camera sends one thing at a time |
| Later | Renaming during the import, phones, reading a camera on Linux that the desktop does not show as a folder, macOS |

I0 comes first, because its results can change the key and I4.
