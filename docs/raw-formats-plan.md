# Plan: more raw formats with our own readers

Written 2026-12-24 for the agents that build it. Rule of the owner: own readers in `rawdecode`, LibRaw only as a checking tool on the
development computer, never shipped, no code adapted from it for new formats. "Model" below means a camera model with at least one CC0 file
in the index of raw.pixls.us (1874 CC0 files).

Done: P0 (see "More raw formats" in `docs/implementation-notes.md`). The decisions of the owner are in section 9.

## 0. Summary and order

| Rank | What | Models it opens | Work |
|---|---|---|---|
| 1 | RW2 with RawFormat 4, and RWL (same file) | 91 + 10 Leica | 1 package + colours |
| 2 | RAF X-Trans, uncompressed and lossless compressed | 37 | 7 packages (pipeline) + 2 (compression) |
| 3 | RAF Bayer (X-A, X-T100/200, XF10, X100, GFX) | 20 | comes with the RAF reader |
| 4 | RW2 RawFormat 8 (S5 II, S9, G9 II, GH6/7, S1 II, S1R II) | 9, the bodies sold today | 2 packages, source code is the only description |
| 5 | PEF | 29 of 30 | 1 package |
| 6 | Cheap gaps: 5 new Canon/Nikon bodies, ORI, old ORF | 5 + 8 + about 15 | 2 packages |
| 7 | RW2 RawFormat 5 and 6 (GH5S, S1, S1R, S1H, S5, GH5 II) | 6 | 1 package |
| 8 | RAF lossy compressed | files of 17 models, no new model | 1 package |
| 9 | NEF High Efficiency (HE and HE*), after the Android window, see section 11 | files of 6, bodies sold today | 2 packages |
| - | Not planned: old FinePix (SuperCCD, EXR; 22 models), most small groups | | |

## 1. RW2, RAF and PEF

### 1.1 RW2 (Panasonic; RWL of Leica is the same)

- **Container:** TIFF, little endian, magic `IIU\0` instead of 42. Everything is in the first directory, with Panasonic's own tag numbers.
- **Compression, by the tag RawFormat (0x002D).** Counted by reading the first 2 KB of one file per model and mode (121 files):

| RawFormat | Cameras | Models | What it is | Public description |
|---|---|---|---|---|
| 4 | all from 2008 to about 2019, and today's small ones (G100, TZ, FZ) | 91 | 12 bits, blocks of 14 pixels in 16 bytes, differences with a shift per group; the stream is read in sections of 0x4000 bytes that start at byte 0x1FF8 | dcraw 9.28, `panasonic_load_raw` (free for all uses, see 1.4) |
| 5 | GH5S (14 bits), G9 in high-resolution mode (12 bits) | 1 | 12 or 14 bits, fixed packing in 16-byte blocks, the same turned sections of 0x4000 as format 4 | our note `docs/formats/rw2-5-6.md` |
| 6 | S1, S1R, S1H, S5 (14 bits), GH5 II (12 bits) | 5 | blocks of 11 (14 bits) or 14 (12 bits) pixels in 16 bytes, differences, no sections | our note `docs/formats/rw2-5-6.md` |
| 7 | none in the index | 0 | - | leave out |
| 8 | GH6, GH7, G9 II (16 bits), S5 II, S5 IIX, S1 II, S1 IIE, S1R II (14 bits, one file of the S1R II 12), S9 (12 bits) | 9 | lossless, Huffman-coded differences in stripes, tables in tags 0x39 and above | our note `docs/formats/rw2-8.md` |

- **Patent:** US 8,275,207 may cover decoding formats 4 and 6 until about January 2030. The CMake option `PIXELLIGHT_PANASONIC_DIFFERENCE_CODING`
  leaves their code out of the build, see `docs/release.md`.
- **Black:** 0x1C, 0x1D, 0x1E (red, green, blue), plus 15 in format 4 only. **White:** all bits set (15 less in format 6), or the listed one of the camera.
  LinearityLimit (0x0E to 0x10) is not used: the GM1S says 2111, but its photo reaches 3335.
- **White balance:** 0x24, 0x25, 0x26 (older: 0x11, 0x12). Presets with their light source: WBInfo 0x13 or WBInfo2 0x27.
- **Size and crop:** 0x02, 0x03 sensor; 0x04 to 0x07 borders. 0x2F to 0x32 is the crop for the aspect ratio of the camera, not used: the JPEG in the file shows the whole area, too. **Pattern:** 0x09 (1 to 4).
- **Orientation:** 0x0112. **Preview:** 0x2E (a whole JPEG with EXIF, usually 1920 pixels). Time, ISO, lens: the EXIF inside that JPEG.
- **Lens corrections:** 0x0119 (distortion, 16 words with a checksum), **done 2026-12-24**, see "Distortion" in the RW2 section of `implementation-notes.md`.
- **No colour matrix in the file** (checked in the tag list). See section 5.
- Descriptions: ExifTool tag list https://exiftool.org/TagNames/PanasonicRaw.html ; dcraw https://dechifro.org/dcraw/dcraw.c .

### 1.2 RAF (Fujifilm)

- **Container:** big endian header `FUJIFILMCCD-RAW `, camera name at byte 28. At byte 84: offset and length of the JPEG, of the "meta
  container" (count, then records of tag, length, data) and of the sensor data. In bodies since about 2012 the sensor data starts with a small
  TIFF whose directory 0xF000 holds: 0xF001/2 size, 0xF003 bits, 0xF007/8 offset and length (relative to the block), 0xF00A black
  (36 values for X-Trans, 4 for Bayer), 0xF00E white balance, 0xF00B/F/10 distortion, fringes, dark corners.
- **Meta container:** 0x100 sensor size, 0x110 crop origin (top first), 0x111 crop size, 0x130 layout bits (one says "turned by 45 degrees"),
  0x131 the 6 x 6 X-Trans table (stored backwards), 0x2FF0 white balance (green, red, green, blue), 0x2100 to 0x2410 presets,
  0x9650 RawExposureBias (must be used: DR200/DR400 photos are 1 to 2 stops dark without it; it counts from -0.72, not from 0), 0xC000 old place of sizes and levels.
- **White level:** not stored. Start with all bits set, `highestValue()` corrects it. **Orientation and capture data:** EXIF of the JPEG.
- **Preview:** the JPEG of the header (full size or 1920). **Matrix:** none in the file.
- **Pixel data and what it opens** (79 models; sensor kind from my knowledge of the bodies, compression from label and bits per pixel):

| Kind | Cameras | Models | Description |
|---|---|---|---|
| Uncompressed: 16-bit words; 14 or 12 bits packed (X-A, X-T100, X-E1, X20...) | every body can write it | 57 (37 X-Trans, 20 Bayer) | dcraw (`unpacked_load_raw`, `packed_load_raw`), libopenraw |
| Lossless compressed | since X-Pro2 (2016) and all GFX | files of 31 (23 X-Trans, 8 GFX) | only LGPL/CDDL code (LibRaw `fuji_compressed.cpp`, RawSpeed `FujiDecompressor`) |
| Lossy compressed | since GFX 100 / X-T4 (2019-20) | files of 17 (12 X-Trans, 5 GFX) | the same two sources, a later addition to the same coder |
| SuperCCD and EXR (S2/S3/S5 Pro, F and HS EXR, X10, XF1, X-S1, old S series) | 2002 to 2013 | 22 | dcraw. Turned mosaics and double pixels: not planned |

  Compressed files start with a 16-byte header (signature 0x4953, a byte that tells lossless from lossy, X-Trans or Bayer, bits, sizes, number
  of stripes). Stripes are independent, so they can be decoded on several threads.
- Descriptions: https://libopenraw.freedesktop.org/formats/raf/ ; https://exiftool.org/TagNames/FujiFilm.html (sections RAF, IFD).

### 1.3 PEF (Pentax)

- **Container:** plain TIFF, big endian. IFD0 is the sensor data; maker note "AOC\0" or "PENTAX \0" in the EXIF.
- **Compression** (tag 0x0103, counted from the EXIF dumps of all 40 files): 65535 Huffman-coded differences to the pixel two to the left, two
  rows share the predictors, the table is fixed or (K10D, K20D, K-r and newer) in maker note 0x0220: 23 models. 32773: 12 bits packed
  (*ist DL/DS, K100D, K110D, GX-1L): 6. 1: plain words (*ist D): 1. All in dcraw (`pentax_load_raw`, `packed_load_raw`).
  The K-3 III Monochrome has no colour filter: refuse it. Pixel-shift files hold four frames: read the first.
- **Maker note:** 0x0200 black (4), 0x0201 white balance as shot (named WhitePoint), 0x020D to 0x0214 presets, 0x0038 and 0x0039 crop origin
  and size, 0x0203/0x0204 matrices of unknown meaning (do not use), 0x007D only says which lens corrections the camera had on.
- **White level:** not stored: all bits, corrected by `highestValue()`. **Orientation:** 0x0112. **Preview:** JPEGs in IFD1 and IFD2.
- Description: https://exiftool.org/TagNames/Pentax.html ; dcraw.

### 1.4 Licences of the knowledge, and how to work

- **dcraw 9.28** (checked in its header): "No license is required to download and use dcraw.c ... The functions that process Foveon images have
  been RESTRICTED ... All other code remains free for all uses." It covers RW2 format 4, PEF, uncompressed RAF, the X-Trans demosaic of
  Markesteijn, old ARW, SRW, small raw of Canon and Nikon, and a matrix table up to 2018. We still write our own code, but agents may read it.
- **ExifTool tag lists** and **libopenraw** pages are documentation: tag numbers and layouts are facts.
- **Only in LGPL/CDDL/GPL source** (now also in our notes in `docs/formats`)**:** RW2 formats 5, 6, 8, Fuji compressed, and in general everything after 2018.
- Facts against expression: how a file is laid out, what a bit means, the order of steps a decoder must do and the tables the format fixes are
  facts and ideas, which copyright does not protect. The code that expresses them (structure, names, comments, the way it is split into
  functions) is protected. This is the usual view, not legal advice; patents are a separate question (section 9).
- **Way of working, two agents per such format:** (1) a describing agent reads the source and writes `docs/formats/<name>.md` in plain words:
  byte layouts, numbered steps, constants, with the sources named and no code or identifiers taken over. (2) The building agent gets only
  this note, the samples and the comparison script, and is told not to open LibRaw or RawSpeed. The result is proved bit by bit against
  LibRaw as a black box. For formats that dcraw covers one agent is enough.

## 2. Gaps in ARW, ORF, NEF and CR3

Counted from the EXIF dumps of raw.pixls.us (first 48 KB of each, 639 files). "Expected to open" was not run: section 9.

| Format | Refused today | Models | Cheap? |
|---|---|---|---|
| ARW (98) | Medium and small lossless (YCbCr, 3 samples per pixel) | files of 7 (7 IV, 7R V, 7CR, 1 II, 9 III, RX1R III...) | No mosaic: see section 10. TIFF 6 describes the colours, no foreign source is needed |
| | New compression of the ILCE-7M5 (tag value 32766) | 1 | Unknown format. Its "lossless" files may already open: test |
| | DSLR-A100 (first ARW), and SRF/SR2 | 1 + 2 | dcraw has it; old, leave out |
| ORF (64) | Uncompressed: 12 bits packed (C5060, C7070, SP5xx; SH-2, XZ-2, XZ-10), packed with padding (E-300, E-330, E-500), words (E-1, E-10, E-400), and the old maker note "OLYMP\0" without the 0x2040 block (levels in 0x1011, 0x1012, 0x1017, 0x1018) | about 15 | One package, dcraw and ExifTool describe it. Old cameras |
| | High-resolution shots (E-M5 II, PEN-F) | files of 2 | comes with the packed reader |
| | ORI (the single frame beside a high-res shot) | 8, all known bodies | One line: the extension |
| NEF (82) | No matrix: Z5 II, Z50 II (also ZR) | 2 | One line each, when a number exists (section 5) |
| | No matrix, old: D100, D1H, Coolpix A, E8400, E8800 | 5 | **Done 2026-12-24**, see "Old Nikon cameras" in `implementation-notes.md` |
| | D1X (pixels twice as tall as wide), E5700 (cyan, magenta, yellow and green filters), two film scanners | 4 | No: each needs its own way through the renderer, for one old camera |
| | High Efficiency (TicoRAW of intoPIX) | files of 6 (Z 8, Z 9, Z f, Z6 III, Z5 II, Z50 II) | Planned after the Android window, see section 11 |
| | Small raw (D4S, D810) | files of 2 | No mosaic: see section 10. dcraw `nikon_yuv_load_raw`; rare, last |
| CR3 (29) | No matrix: R6 Mark III, R50 V, PowerShot V1 | 3 | One line each, when a number exists |

## 3. Small groups

| Group | Models | Verdict |
|---|---|---|
| RWL (Leica D-Lux, V-Lux, C) | 10 | Yes, free with RW2 format 4 |
| ORI | 8 | Yes, extension only |
| DNG of phones and drones | about 100 | Already read by the DNG SDK when Bayer. Only run 10 of them through the app; quad-Bayer and float stay refused |
| NRW (Coolpix) | 8 | Later: 5 are plain 12 bits, but need matrices and lens data; few users |
| SRW (Samsung NX) | 19 | Later: three compressions, all in dcraw; no new bodies since 2015 |
| 3FR, FFF (Hasselblad) | 8 + 9 | No: few users, files of 100 to 200 MB, flat-field data needed for a good picture |
| IIQ (Phase One) | 16 | No, same reasons, and sensor calibration in the file |
| CRW (Canon before 2005) | 30 | No: another container and coder, 20-year-old cameras |
| old Panasonic RAW, X3F, GPR, MRW, Kodak, others | 1 to 18 each | No. X3F is the part of dcraw that is not free; GPR is a wavelet codec |

## 4. X-Trans in the pipeline

### 4.1 Places that assume a 2 x 2 pattern

| File | Function | What it assumes |
|---|---|---|
| `rawdecode/include/rawdecode/rawdecode.h` | `Info::cfa` | 4 entries. Also `rawdecode_c.h` and `tools/profile_fit/raw_decode.py` |
| `rawdecode/src/rawdecode.cpp` | `checkGeometry()` | exactly one red, two green, one blue |
| `rawio/src/native_photo.cpp` | `patternAt()`, `nativeInfo()` | one of four Bayer names; mean of 4 black values |
| `rawio/src/dng_photo.cpp` | `bayerPattern()` | refuses a DNG with a 6 x 6 pattern |
| `color/include/color/sensor.h` | `MosaicInfo::Pattern` | four Bayer values |
| `render/src/checks.cpp` | `checkSensor()` | pattern must be one of the four |
| `render/src/noise_model.cpp` | `noisePatches()` | colour of a site from the parity of x and y |
| `render/src/fringe_measurement.cpp` | `redSite()`, the block loop | green on a checkerboard, red at one parity |
| `render/src/source_search.cpp` | `Area` (dust) | blocks of 2 x 2 samples as one colour of four values |
| `render/src/napalm_gpu.cpp` | `load()`, `demosaic()`, `improveDetail()`, noise set-up | pass the Bayer name on; tiles start at even positions |
| `CVLight/src/rgb_linearize.cpp` | `RGBLinearize::demosaic()` | calls the one Bayer kernel |
| `CVLight/src/kernels/demosaic_dfpd.cl` | all of it (`isRed()` ... `loadDataFromImage()`) | Bayer; the halo is even to keep the parity |
| `CVLight/src/kernels/highlights.cl` | `channelAt()`, `highlight_colours`, `highlight_repair` | 2 x 2 cells; same colour at distance 2 |
| `CVLight/src/kernels/detail.cl` | `detail_repair` | hot-pixel limit from the same colour at distance 2 |
| `CVLight/src/detail.cpp`, `highlights.cpp` | `calculateTile()`, `repair()`, `demosaic()` | tile origin does not change the pattern |
| `CVLight/src/kernels/linearize.cl` | `linearize_reorder` | 2 x 2; seems unused, leave it |
| `analysis/src/sensor_cells.cpp` | `coloursOf()`, `build()` | cells of 2 x 2; automatic white balance and sharpness build on them |

Not affected (checked): `highest_value.cpp`, the linearise kernel, everything after the demosaic: lens correction, dust repair itself,
smaller images (they are halved from the demosaiced photo), thumbnails (JPEG of the file), tone and colour steps.

### 4.2 Design

- **Description of the mosaic.** `rawdecode::Info` gets `cfa_size` (2 or 6) and `cfa` grows to 36 entries, row-major; the first four keep their
  meaning. `color::MosaicInfo` gets `PATTERN_XTRANS` and a 6 x 6 table for the active area. One new header `color/mosaic.h` with
  `colourAt(mosaic, x, y)` for all CPU code. Kernels get the table as three `uint` (36 sites, 2 bits each). The Bayer path keeps its `int`
  and its code, so the 199 reference images stay bit-identical.
- **A cell** of X-Trans is an aligned 3 x 3 block: each holds 5 green, 2 red and 2 blue samples. This replaces the 2 x 2 cell in
  `sensor_cells.cpp` (automatic white balance, sharpness), in the dust search and in `highlight_colours`.
- **Demosaic, written by us:** one kernel `demosaic_xtrans.cl` with the interface, tile scheme and local memory of the Bayer one
  (group 16 x 16 = 256, halo 6 to 8, under 16,000 bytes: mosaic, green and two weights as `ushort`).
  1. Green at a red or blue site: one estimate along the row and one along the column, from the nearest greens on that line (there is always
     one next to the site and one at most two away), corrected by the slope of the own colour where a sample of it lies on the line.
     Both are mixed by the sums of green differences along each direction around the site: the soft decision of our `dfpd2`.
  2. Red minus green and blue minus green at their sites, spread to all sites as a weighted mean over 5 x 5, where the weight falls with the
     distance and with the difference of green (so colour does not cross edges).
  Expected cost: 2 to 3 times the Bayer kernel, 15 to 20 ms for 26 MP on a GTX 1080, some tenths of a second on integrated graphics; no
  image beside the output. **Assumed, not measured.**
- **Why not Markesteijn at once:** it is the reference (dcraw, free licence, no patent known to me), but it builds 4 or 8 whole candidate
  pictures and compares them in a second colour space. That does not fit into 16 KB of local memory, and as whole images it is 0.8 GB for
  26 MP. It can only run in tiles, like the detail work. Keep it as the second stage if step X2 shows our kernel is not good enough.
- **Gate (package X2):** a Python prototype of the design, compared on 6 crops with LibRaw's 3-pass Markesteijn (rawpy, the default quality):
  fine grey texture, a coloured edge, foliage, ISO 6400. The owner or the lead looks at 200 %. No maze patterns and no colour dots on grey
  texture: build the kernel. Otherwise: Markesteijn with 4 directions in tiles, one more package.
- **Noise reduction and sharpening:** unchanged. They work after the demosaic, and `measureNoise()` learns what this demosaic does to noise
  from `noisePatches()`, which only needs `colourAt()`. The tile origin shifts the table (`calculateTile()`). The hot-pixel limit of
  `detail_repair` is switched off for X-Trans in the first version. Check one photo at ISO 3200 and 12800 for "worms".
- **Highlight repair:** needed in the first version, otherwise edges of clipped areas turn pink. `channelAt()` gets the table;
  `highlight_colours` sums 3 x 3 cells; `highlight_repair` looks for the other colours in 5 x 5 by the table. Bayer code path untouched.
- **Fringes measured on the raw:** left out for X-Trans: the function reports "cannot be measured" and Lensfun is used, as today for photos
  without edges. Fuji's own numbers in the file (0xF00F) are a later package.
- **Dust:** the search takes 3 x 3 cells instead of 2 x 2 blocks; the repair works on the demosaiced photo and stays.
- **Previews at reduced size:** nothing to do. **Automatic white balance:** 3 x 3 cells. The sharpness score works on a grid of 3 instead of
  2 pixels, so scores of X-Trans and Bayer cameras are not comparable; fine within one camera.
- **Memory:** same as Bayer (raw 2 bytes, linear 2, photo 8 bytes per pixel). 40 MP bodies need what 45 MP Bayer needs today.
- **Left out of the first version without a bad picture:** Markesteijn quality stage, measured fringes, lens data of the file, black per
  site (mean of the 36), hot-pixel limit, X-Trans DNG, SuperCCD/EXR. **Not left out:** RawExposureBias, highlight repair, crop exactly on
  the table.

## 5. Colours

| Source | For | Notes |
|---|---|---|
| In the file | ARW, ORF, CR2, DNG | as today |
| Camera's own DNG | Pentax (about 20 of the 30 PEF models have a CC0 DNG of the same body in the index), Leica, Ricoh | ColorMatrix2 written by the maker itself. A script reads them into table lines |
| `camera_matrices.cpp` (LibRaw 0.22.3, CDDL, numbers from Adobe) | Panasonic, Fujifilm, Pentax, new Canon and Nikon | No matrix in RW2, RAF, PEF. The file is under CDDL already and its source is offered. Adding lines is data, not a reader. **Decided:** used |
| dcraw table | bodies up to 2018 | same numbers, "free for all uses", no CDDL duty |
| Own fit (`tools/profile_fit`) | any body with about 5 varied photos | Too few CC0 photos per body (1 to 4). Good for the owner's and users' own cameras later |

Unknown body: today CR3 and NEF refuse it, CR2 takes the 77D matrix. Proposal for all formats: open it with the median matrix of the same
maker and sensor kind from the table, profile name "Built-in (approximate)", one notice in the window. A photo with slightly wrong
colours is worth more than a refusal, and new bodies appear every month. **Decided:** yes (A13 had decided the opposite).
White balance presets (RW2, RAF, PEF have them) give the two temperatures of the profile as today.

## 6. Safety

Every new reader, in addition to what `Reader` and `Ifd` check already:

1. Sizes: width and height through `checkGeometry()` before any buffer; the compressed size must be able to hold the picture (a lowest
   number of bits per pixel for each coder) before decoding starts.
2. Every offset and length with 64-bit sums against the file size: strips, stripes, tables, previews, the blocks inside the RAF header.
3. Counts from the file (stripes, lines, directory entries, table entries) have a fixed upper limit; chains of directories have a limit.
4. Writes go to `mosaic[y * width + x]` only through a position that was checked, or the loop bounds come from width and height alone.
5. Bit readers return zeros after the end and set a flag; the reader reports `Corrupt` at the end of a row or stripe. No loop depends only
   on data from the file.
6. Huffman tables: lengths 1 to 16, not over-full, at most 17 symbols for differences; shifts below 32; differences clamped before they are
   stored. Signed overflow must be harmless (`-fwrapv` as for `crx.cpp`, or unsigned arithmetic).
7. The 6 x 6 table: only 0, 1, 2 and 8/20/8 of each. Levels: black below white.
8. Threads for stripes: each stripe writes only its own columns; errors are collected, not thrown across threads.

Fuzz, in the style that exists: (a) `rawio/tests/test_damaged_files.cpp` gets one tiny synthetic file per new format (the container is real,
the pixel stream may be random bytes) for the cut and the changed-bytes test; (b) on the development computer, once per reader:
`tools/raw_check/damage.py` makes 300 cut or changed copies of each of 3 real samples and runs `rawdecode_info` built with AddressSanitizer,
with a limit of 10 s per file. No crash, no report, no timeout.

## 7. Checking against LibRaw

LibRaw comes with the Python package rawpy (0.28.0 has LibRaw 0.22.2), a wheel of about 10 MB: `python -m pip install rawpy`. It is only on
the development computer, not in git, and not linked into anything.

One script, `tools/raw_check/compare_libraw.py FOLDER [--csv FILE]`: for each raw file it opens ours through `rawdecode_c.dll` (as
`tools/profile_fit/raw_decode.py` does) and LibRaw through rawpy, and prints one line: size, crop, colour table at the crop origin,
orientation, black, white, white balance, number of different samples and the largest difference inside the common area, decode time of
both. Exit code 1 when a sample or a basic value differs, with a list at the end. Lossy formats decode to exact values too, so they must be
identical. Samples live outside of git, for example in `build/raw_check/samples`, fetched by `tools/raw_check/fetch_samples.py` from the
index (CC0 only, checksum of the index verified, generic user agent). All samples named below are about 1.6 GB.

## 8. Packages

Rules for every package: read `CLAUDE.md` and `docs/code-structure-plan.md`; own files, few touched ones; few tests (the synthetic file for
the damage test, nothing else new); run only the tests of the changed part; samples bit-identical to LibRaw is the main acceptance.
A reader package touches: its own `.cpp`, two lines in `formats.cpp`, one in `CMakeLists.txt`, the extension in `core/src/edit_files.cpp`,
`tests/test_damaged_files.cpp`, and the notes.

**P0. Preparation (first, alone).** Files: new `rawdecode/src/formats.cpp` (one table of formats, `rawdecode.cpp` only walks it);
`rawdecode.h` (`cfa_size`, 36 entries, `baseline_exposure`, `approximate_colours`); `checkGeometry()` accepts 6 x 6; new `bits.h` (bit
reader with an end flag, both bit orders) and `unpack.h` (12 and 14 bits packed, words, both byte orders); `rawdecode_c` gets one function
for the table; `native_photo.cpp` turns `cfa_size` 6 into "X-Trans is not supported yet" and uses `baseline_exposure`; new
`tools/raw_check/compare_libraw.py`, `fetch_samples.py`, `damage.py`. Existing readers are not rewritten.
Accept: all tests as before; the script reports "identical" for a few CR2, CR3, NEF and ARW files (owner's photos or fetched CC0 samples).

After P0 three lines of work can run in parallel (three working folders): A, B and X.

| # | Package | Files beside the standard ones | Samples (MB) | Accept |
|---|---|---|---|---|
| A1 | RW2 format 4 and RWL, metadata, preview, presets (**done 2026-12-24**) | `rw2.cpp`, `rw2_blocks.h`, `rw2_differences.*` | GF1 14, G3 19, LX100 15, FZ1000 22, GX9 23, FZ28 12, D-Lux 5 (RWL) 12 | identical; picture beside the JPEG of the file has the same framing and turn; other formats say "RawFormat 5 is not supported" |
| A2 | Colours for the new makers (after the owner's answer) | `camera_matrices.cpp` or a new table file, `matrix.cpp` fallback | the same | every A1, A3, B1 sample has a matrix; an invented model name opens as approximate |
| A3 | PEF, three packings | `pef.cpp` | K-r 13, K-5 18, K10D 9, *ist DS 10, *ist D 13, K-1 45, KP 31 | identical; Monochrome and pixel shift behave as in 1.3 |
| A4 | Note for RW2 format 8 (describing agent) (**done 2026-12-24**) | `docs/formats/rw2-8.md` | - | the lead can follow every step without the source |
| A5 | RW2 format 8 from the note (**done 2026-12-24**) | `rw2_stripes.*` | S5 II 36 (14 bits), S9 26, GH6 43, G9 II 40 | identical, 24 MP in under 0.4 s |
| A6 | RW2 formats 5 and 6 (**done 2026-12-24**) | `rw2_packed.*`, `rw2_differences.*`, `docs/formats/rw2-5-6.md` | GH5S 18 (14 bits), G9 (12 bits), S5 34, GH5 II 23 | identical |
| A7 | Cheap gaps | `orf.cpp` (packings, old maker note), extension `.ori`, matrix lines for 5 bodies | E-1 10, E-300 13, C5060 7, XZ-2 18, one ORI | identical; the five bodies open |
| B1 | RAF container, metadata, uncompressed (Bayer and X-Trans), RawExposureBias | `raf.cpp` | X-A5 41, X100 19, GFX 50S 111 (or skip: X-T100 41), X-T1 32, X-E1 25, X-T3 53 | identical incl. the 6 x 6 table and crop; Bayer files open in the app; SuperCCD/EXR are refused with a clear message |
| B2 | Note for Fuji compressed, lossless and lossy (**done 2026-12-24**, four files proved) | `docs/formats/raf-compressed.md` | - | as A4 |
| B3 | Fuji lossless from the note, stripes on threads (**done 2026-12-24**) | `raf_*.cpp`, `raf_*.h` | X-T2 22, X-T3 26, X-T5 41, GFX 50S 48 | identical, 26 MP in under 0.4 s |
| B4 | Fuji lossy (**done 2026-12-24**, with B3) | the same | X-T30 III 20, X-H2S 20, X100VI 28, GFX100S 61 | identical |
| X1 | Mosaic description through the layers | `color/sensor.h`, new `color/mosaic.h`, `native_photo.cpp`, `checks.cpp`, `noise_model.cpp`, `fringe_measurement.cpp` (refuse), `analysis/sensor_cells.cpp`, `source_search.cpp` | synthetic | Bayer reference images bit-identical; unit test of `colourAt()` and of 3 x 3 cells |
| X2 | Demosaic prototype in Python and the gate of 4.2 | `tools/xtrans/prototype.py` (new) | X-T1 32, X-T3 53, X-H2S 56, one ISO 6400 | crops beside LibRaw 3-pass, a written verdict |
| X3 | Kernel and its use, tiles with shifted table | new `demosaic_xtrans.cl`, `rgb_linearize.cpp`, `detail.cpp`, `napalm_gpu.cpp` | same | kernel against prototype within 8 of 65535; Bayer bit-identical; time measured once |
| X4 | Highlights for X-Trans | `highlights.cl`, `highlights.cpp` | one photo with a blown sky | no pink edge; Bayer bit-identical |
| X5 | X-Trans switched on, look check, notes, image version | `native_photo.cpp` (remove the refusal), `docs/implementation-notes.md` | 6 RAF of B1/B3 | pictures beside the JPEGs: colours, turn, edges; noise check at high ISO; `damage.py` on 3 RAF |

Done on 2026-12-24: P0, A2, A3 and A7 (see "PEF, older ORF and approximate colours" in `implementation-notes.md`), and B1, X1 and X2 (see "RAF without compression" and
the two sections about X-Trans there). The gate X2 is passed: the prototype is good enough for the kernel.
X3, X4 and X5 are done, too, see "X-Trans: kernel, highlights and first photos". A1, A4, A5 and A6 are done, see "Panasonic RW2 and Leica RWL".

Order and dependencies: P0; then A1 with A2, A3; A4 then A5; A6; A7 anywhere. B1, B2 then B3, B4. X1, X2 at once (X2 needs only rawpy to read
samples until B1 is there), X3 after both, X4 after X1, X5 after B1, X3, X4. Line B and line X meet in X5. By use the lead should start A1,
B1 and X1/X2 together, then A4/A5 and B2/B3 before A3, A6, A7, B4.

## 9. Verified and assumed

Verified: the code places of section 4.1 and the refusals of section 2 (read in the source); RW2 RawFormat per model (headers of 121
files); PEF, ARW, ORF, NEF kinds (EXIF dumps); matrices missing (names of the index against `camera_matrices.cpp`); tag numbers (ExifTool
pages, read today); the licence text of dcraw 9.28 and that its X-Trans demosaic is outside the restricted part; rawpy with LibRaw 0.22.2
is installed.

Assumed: which Fuji bodies are X-Trans, and lossy against lossless (labels and file size; the raw header was not read because the server
ignores range requests); that the files "expected to open" in ARW, ORF, NEF do (only 8 ARW, 3 ORF, 30 NEF were ever run); white levels of RAF and PEF; cost and quality of the proposed X-Trans demosaic; that LibRaw 0.22.2 reads every sample named
here (RW2 format 8 and Fuji lossy should be in it); that no patent covers the Fuji coder, the other formats of Panasonic or Markesteijn's method
(formats 4 and 6 of Panasonic may be covered, see 1.1 for the patent and the switch). The last point belongs on the list of questions for a lawyer in `TODO.md`, with Sony's and Canon's.

Decided by the owner on 2026-12-24: our own readers, LibRaw only for checking. Colours of new cameras come from the table of LibRaw in
`camera_matrices.cpp`. A camera without colour values that can be read opens with approximate colours and a notice, but when the black level,
the white level or the white balance would be wrong it is refused.

Still open: whether describing agents may read LGPL source to write the format notes; who looks at the crops of the gate of X2; whether old
FinePix and the small groups stay out.

## 10. Files without a mosaic: Canon sRAW/mRAW, Sony medium and small, small NEF

Looked at on 2026-12-24 and not built, because it is more than a small change: the readers are easy, but the program expects one sample per
pixel and a mosaic everywhere. These files hold a brightness for each pixel and two colour values for every 2 or 4 pixels.

### What is in the files

| | Canon sRAW, mRAW | Sony lossless M, S | Small NEF |
|---|---|---|---|
| Models in the index | 16 (40D to 5D IV, 1D X II) | files of 7 | files of 2 (D4S, D810) |
| Coding | lossless JPEG of 15 bits in slices (0xC640); colour halved across (sRAW) or in both directions (mRAW, whose JPEG header has width and height swapped) | lossless JPEG of 16 bits in tiles of 512, colour halved across | 12 bits, 6 bytes for 2 pixels |
| To red, green, blue | dcraw `canon_sraw_load_raw`, with multipliers from the maker note 0x4001 | YCbCr of TIFF 6 with the tags 0x0211 to 0x0214, centre 16384 | YCbCr and the sRGB curve, dcraw `nikon_yuv_load_raw` |
| Result | linear colours of the camera, white balance not applied | the same, with a black level | white balance applied already |
| Checked against LibRaw | EOS 6D sRAW, 400 rows, pixels with their own colour value: identical | ILCE-7M4, pixels with their own colour value: within 2 of 16 bits | formula not confirmed, differences were large |

Pixels between two colour values differ from LibRaw as soon as we fill them in another way, so the check compares only the others.
The mRAW formula, the older formula of the 40D and the levels of Sony (black 512 in the file, 1024 in LibRaw) are not checked.

### What changes in the program

- **Description:** a third kind beside Bayer and X-Trans, "full colour", in `color/sensor.h` and `rawdecode::Info`, with three samples per
  pixel. `Format::decode`, `rawdecode_c`, `native_photo.cpp`, `sampleBytes` and `checkSensor` count samples with it.
- **Lossless JPEG:** components with halved colour, in `rawdecode` only.
- **Loading:** `NapalmGpu::load` skips linearizing and demosaicing. Black level and white balance multipliers are applied and the RGBA image
  is filled directly. `loadDemosaiced` does nearly this, but today only the tests use it.
- **Leaves out at first:** rebuilt highlights, noise reduction and sharpening, measured fringes, the noise model. All of them read the mosaic.
  A photo without it already counts as finished in `hasHighlights` and `hasDetail`, but the panel has to say why the settings do nothing.
- **Has to refuse or get its own way:** `highest_value.cpp`, `fringe_measurement.cpp`, `noise_model.cpp`, the search for the source of a spot,
  `analysis/sensor_cells.cpp` (automatic white balance and sharpness) and `lookfit`.

### Packages

| # | Content | Accepted when |
|---|---|---|
| F1 | The kind "full colour" through `rawdecode`, `rawio`, checks and loading; the readers of Canon | 6D sRAW and mRAW and 40D: identical with LibRaw where a pixel has its own colour value, pictures beside the JPEG; Bayer and X-Trans exports byte-identical |
| F2 | Automatic white balance and spots | as good as in the full size of the same camera |
| F3 | Sony M and S | as F1, on the ILCE-7M4 and one more model |
| F4 | Noise reduction, sharpening and highlights on full colour | crops at high ISO looked at |
| F5 | Small NEF, only when somebody asks | formula confirmed first |

Decision for the owner: whether F1 may ship without noise reduction and sharpening. Without F4 these photos look softer and noisier than others.

## 11. NEF with High Efficiency compression (HE and HE*)

Planned by the owner on 2026-12-28, after package B1 of the [Android plan](android-plan.md). Looked at on that day, nothing is built.

- **The format:** TicoRAW of intoPIX, close to JPEG XS: a 5/3 wavelet in tiles, then a step back to the Bayer mosaic and a curve. HE and HE* need different handling of the block
  parameters. The result is a normal Bayer mosaic of 14 bits, so nothing after the reader changes.
- **Sources now exist.** LibRaw reads the files of the Z 8, Z 9, Z f and Z6 III since its snapshot of 2026-11 (`src/decoders/nikonhe.cpp`, LGPL 2.1 or CDDL). There are also a
  closed change for LibRaw (#826, not taken over) with a discussion of the details, and one for dnglab (#835).
- **Way of working:** two agents as in 1.4. One writes `docs/formats/nef-high-efficiency.md` in plain words, another builds from
  that note alone, and the result is compared bit by bit with LibRaw and with Adobe's DNG converter. The version of LibRaw used until now is too old for it.
- **Memory and time:** LibRaw needs about 400 MB for 45 MP. Work tile by tile and in parallel.
- **A CMake option leaves it out**, like the one for Panasonic, until the patents are clear.
- **Patents, open:** intoPIX says that its technology is patented. No patent was found that clearly covers reading. Named by others, not read by us: application
  WO2023025487A1. Before a public release this needs a lawyer, see `TODO.md`.
- **Nikon's own kit** for developers is free of charge on application, with a library and a description of the file format, but its terms are shown only there and were not read. It would be a closed part for some systems only, so not for Android
  or Linux as far as known.
- Test files here: `6616_Z_8.NEF`. Needed: HE and HE* of each body, also cropped (DX).
