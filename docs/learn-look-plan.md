# Plan: learn the look of the own camera

**V** = verified in code (file:line, paths relative to `D:\Projects\PixelLight`). **A** = assumption, not checked.

## 1. What the Python tool does, and what the program needs

**Per photo — `prepare`, V `tools/profile_fit/profile_fit.py:525-565`**
1. Decode the mosaic and average each 2x2 cell into half-size camera RGB, with no demosaic and no lens correction (`:152-166`). Divide by the as-shot neutral. Mark cells where any channel is >= 0.97 as clipped (`:528`).
2. Take the largest embedded JPEG (`:254-271`), read its colour space (sRGB or AdobeRGB, `:279-305`), make it linear and box-reduce to at most 1600 px wide.
3. Texture map: local standard deviation of JPEG luminance at full size (`:538-541`).
4. Coarse alignment: 4 rotations x 21 scales (0.95 to 1.05), shift by FFT correlation on a 320 px image (`:329-357`). The raw is forced into the JPEG's shape, so another aspect ratio fails here.
5. Fine alignment: sub-pixel shifts of 96 px blocks by FFT, then an 8-parameter fit (affine + radial r², r⁴) with Cauchy reweighting, 3 rounds (`:360-435`). This absorbs the lens correction in the camera JPEG.
6. Warp, halve, cache.

**Samples — `load_samples`, V `:582-608`**
- Centre 80 %, not clipped, JPEG value between 6 and 249, raw > 0, and only the roughly 4000 smoothest pixels or texture <= 0.02.
- 32 px checkerboard splits fit pixels from test pixels; random draw with seed 0.

**Per camera — V `tools/profile_fit/multi_fit.py`**
7. Group same scenes: 64x48 normalised luminance, correlation > 0.45 (`:288-304`).
8. Fit a shared matrix (6 free values, rows sum to 1), a monotone curve (32 knots, softplus steps, `profile_fit.py:439-448`) and one exposure gain per photo. Solver: scipy `least_squares`, `soft_l1`, scale 0.02 (`:42-93`). At most 12,000 samples in total (`:162,342`).
9. Optional colour stage: 2x2 chroma matrix + 6 saturation knots, fitted jointly with everything else (`colour_stage.py:31-51`).
10. Optional HueSatMap: 24x9, 576 values, smoothness and identity penalties (`hsm.py:133-148`).
11. Leave one scene out: fit on the rest, fit only the gain on the held-out scene, score its test blocks in Delta E 76 (`:307-318`).
12. Drop extreme scenes: error > max(8, 3 x median), if 5 scenes remain (`:321-328`).
13. Choose the simplest variant within 0.05 dE of the best; with fewer than 4 scenes always matrix (`:166-171`).
14. Final curve at median gain, made monotone, ending at white (`:145-157`). Quality is good with >= 5 scenes and error <= 3.0 (`:160,257`).

**Needed in the program:** steps 1-8, 11-14, and step 9.

**Decision for you: the colour stage belongs in the first version.** TODO.md:41 says "HueSatMap and colour stage later", but the first user is the 77D. Leave-one-out errors from `build/reference_work/fit_auto.log` and `fit_neutral.log` (V):

| 77D set | matrix | + HueSatMap | + stage | full |
|---|---|---|---|---|
| Auto, 10 scenes | 4.12 | 3.49 | 3.27 | 2.96 |
| Neutral, 16 scenes | 2.52 | 2.20 | 2.38 | 2.16 |

Matrix-only would rate the 77D Auto as provisional. Of the 12 shipped looks, 8 are matrix, 3 are matrix_stage and 1 is full (V, `profiles/*.json`). The stage adds 10 values to the same solver; the HueSatMap can wait.

**Drop or simplify**
- All Adobe and DNG parts (`:98-250`), the PNG output, the disk cache, credits and licences, `SAME_CAMERA`.
- The byte scan for JPEGs: use `rawdecode::Info::previews` instead (V `submodules/rawdecode/include/rawdecode/rawdecode.h:41-47,74`).
- Keep the JPEG as 8-bit with a 256-entry table. Python's float copy costs 288 MB at 24 MP.
- Keep the fine alignment. A cheaper one (averages of 8 px patches, no block shifts) is unproven; test it only after parity is reached.

**Numerics in C++, no new library**
- Eigen is already a dependency (V `vcpkg.json:4`, `submodules/color/include/color/camera_look.h:8`).
- Levenberg-Marquardt with soft_l1 reweighting, about 150 lines: at most 6 + 39 + 31 + 10 = 86 unknowns and 36,000 residuals. Sum JᵀWJ while streaming, solve with Eigen LDLT. Analytic Jacobian for matrix, gains and curve (formulas at `profile_fit.py:451-463`, `multi_fit.py:65-84`); finite differences for the 10 stage values.
- One-dimensional bounded minimiser for the held-out gain (golden section, 30 lines).
- The 8-parameter robust geometry fit: Eigen QR in a reweighting loop.
- FFT for 320x213 and 96x96: A — Eigen's `unsupported/Eigen/FFT` (bundled kissfft, header only) or our own radix-2 with 128 px blocks, about 80 lines. I did not find the Eigen headers in this checkout, so check first.
- Ceres or similar is not justified.
- Later, for the HueSatMap: dense 576x576 normal equations, with the three per-sample derivatives by finite differences times the bilinear weights.

## 2. Choosing photos

**What the program knows today**
- Picture style is read for Canon CR2/CR3 (V `rawdecode/src/cr2.cpp:61-74,135`, `cr3.cpp:299`), Sony (text of tag 0xB020, `arw.cpp:206-212`), Nikon (Picture Control name, `nef.cpp:212-226`) and Olympus (`orf.cpp:125-136,209`). It ends in `model::Metadata::picture_style` (`submodules/model/include/model/metadata.h:22`, `rawio/src/native_photo.cpp:138`).
- Unknown values become empty: Canon user-defined styles, Olympus art modes.
- **Not read in C++:** adaptive tone options, JPEG colour space, creative filters. Python reads the tone options for Canon, Sony and Olympus (V `collect.py:122-149`); it has nothing for Nikon.

**To add in rawdecode** (`Info::tone_adjusted` as optional bool, `Info::preview_colour_space`, `Info::effect`)

| Brand | Tone options | Source |
|---|---|---|
| Canon | tag 0x4018: index 2 != 3 (Auto Lighting Optimizer) or index 3 != 0 (highlight tone priority) | V collect.py:140-142 |
| Sony | 0xB025 (DRO), 0x2004, 0x2005 non-zero | V collect.py:145; meaning of the last two (contrast, saturation) is A |
| Olympus | gradation 0x50F != (0, 0xFFFF, 1); 0x503 or 0x505 non-zero | V collect.py:134-135 |
| Nikon | Active D-Lighting, maker note 0x0022 | A |

Colour space: EXIF 0xA001, Nikon 0x001E (V `profile_fit.py:279-299`); Canon 0x00B4 and Olympus 0x0507 are A. Creative filter: Olympus 0x0529 (A), Canon and Sony unknown (A). The alignment check and the outlier rule still catch filters.

**Rules, in order**
1. Raw formats we decode natively only. DNG is refused, because its preview is not the camera's (TODO.md:46). The photo must come from the chosen camera model, after the alias list of the shipped looks.
2. One picture style. Python's order is kept (V `collect.py:303-319`): the most frequent style with tone options off if it has >= 5 photos, otherwise with tone options allowed if >= 3. The user can choose another style from the list found.
3. Unknown style: treated as one group named "Unknown". The look is saved without `picture_style`, so it is only offered and never chosen automatically (rule V in `profiles/README.md`, last bullet). Monochrome is refused.
4. Embedded JPEG: at least 1000 px wide (A; the 77D has 6000x4000, V `build/reference_work/info.txt`; Sony usually 1616x1080, A). Aspect ratio equal to the raw's active area within 1 %. Other crop modes are skipped with a reason.
5. Orientation: 4 rotations are tried (V). After alignment: correlation >= 0.9 and residual <= 0.75 px (V `multi_fit.py:387-402`). This rejects in-camera crops, digital zoom, HDR and edited previews.
6. Clipping and exposure: handled per pixel, with one gain per photo. A photo needs >= 1000 fit and >= 1000 test samples (V `:403`). ISO above 6400 is preferred last (A).
7. Variety: one photo per scene group (V 0.45 rule). Before any decoding, a cheap scan (metadata + thumbnail) picks at most 40 candidates, maximising spread over three things: light level EV100 from ISO, shutter and aperture (V `metadata.h:24-27`); as-shot white balance; and scene key distance.
8. "What is missing", computed from the samples (new heuristics, thresholds A):
   - no photo with EV100 >= 12: "a bright outdoor photo";
   - under 2 % of samples in a hue sector (blue sky, green plants, red/orange, skin-like);
   - under 2 % with luma > 0.8 or < 0.1;
   - all photos within 500 K of each other.
9. Limits: 3 usable scenes minimum, 5 for "good", 40 maximum.

## 3. Quality

**Measure.** Leave one scene out, as Python does: mean and 95th percentile of Delta E 76 on the test blocks of the held-out scene. With 6 or more scenes this is the honest number; with 3-5 it is noisy and the rating says so. On the same held-out samples also score the look the camera currently starts with, when it is a fitted look; this needs its `CameraLookData`. The approximate built-in profile cannot be scored in this model (A), so there only the picture pair is shown.

| Rating | Condition |
|---|---|
| Good | >= 5 scenes, mean <= 3.0, worst scene <= 8, all guards pass (first two V `multi_fit.py:160`, also `profiles/README.md`) |
| Provisional | 3-4 scenes, or mean between 3.0 and 6.0 (6.0 is A) |
| Refused | < 3 scenes, mean > 6.0, or a guard fails. Nothing is written. |

"Better than what you have" needs at least 0.3 dE lower error (A). Otherwise the text says the present look is as good, and the default action is not to use the new one.

**Guards, in `color` so imported files pass them too**
- Curve: y never decreasing, within 0..1, y(0) <= 0.05, y(1) >= 0.9, at most 4096 points. Today only x is checked (V `submodules/color/src/camera_look.cpp:30-42`).
- Matrix: rows sum to 1 +/- 0.01, diagonal 0.8..2.5, other values -1.0..0.5, determinant 0.5..6 (A; shipped values lie in 1.06..1.70 and -0.60..0.20 for the four files I read). Today only "singular" is checked (V `camera_look.cpp:86`).
- Stage: gains 0.1..3 (shipped range 0.19..2.11, V), determinant of the chroma matrix > 0.3.
- Neutral axis: a grey ramp through the whole model must stay below chroma 0.5 dE. It holds by construction; the test protects against code errors.
- Skin and memory colours: 24 fixed linear sRGB colours are mapped to camera values with the inverse base matrix and through the new look. Skin patches may shift at most 8° in hue, chroma ratio 0.7..1.5 against the base rendering (A). This is a sanity check, not accuracy.

## 4. Where the code lives

"CPU only" is forced: the renderer has only 8/16-bit display output and always applies a look or the default curve (V `submodules/model/include/model/image.h:37-42`, `submodules/render/src/render_setup.cpp:130-137`). The renderer is used only for the final picture; the candidate profile goes straight into `RenderRequest::profile` (V `submodules/model/include/model/render.h:42`) through `color::makeCameraLookProfile` (V `camera_look.h:41`), so nothing has to be installed to show it.

| Place | New | Lines (est.) |
|---|---|---|
| `submodules/lookfit` (new module; uses `model`, `color`, Eigen; like `analysis`) | `solver.cpp` 250, `alignment.cpp` 350, `samples.cpp` 200, `look_model.cpp` 250 (predict, Delta E, stage), `scene_choice.cpp` 250, `fitter.cpp` 300, tests 500 | 2100 |
| `submodules/model/include/model/look_fit.h` | `LookCandidate`, `SkippedPhoto {photo, reason}`, `LookReport`, interfaces `LookFitter` and `LookLibrary` | 120 |
| `submodules/color` | `checkLook(CameraLookData)` with the guards | 80 |
| `submodules/rawio` | `look_files.cpp`: `UserLookFiles : model::LookLibrary` (write, list, remove, import, export, choices, `store()`); stricter `readProfile` | 300 |
| `submodules/rawdecode` | tone options, colour space, effect for 4 brands | 150 |
| `submodules/core` | `look_commands.cpp`, `learn_look.cpp` (job), `JobKind::LearnLook`, `Services::look_fitter` and `looks` | 400 |
| `clients/common/src/program.cpp` | create both, pass the two folders | 20 |
| `clients/desktop` | `app/look_tasks.cpp`, `logic/look_report.cpp`, texts | 500 |

The module rule holds: `core`, `rawio` and `lookfit` never use each other; they meet through `model` (rule V `docs/architecture.md`, section 2).

**Interfaces (new)**
```cpp
class LookFitter {  // blocking, for a worker
    virtual Result<LookSurvey> survey(std::span<const PhotoId>, const Stop &, Progress) = 0;
    virtual Result<LookReport> fit(const LookRequest &, const Stop &, Progress) = 0;
};
```
`LookReport` holds: `optional<CameraLookData>` + cameras + style, rating, error mean / p95 / per scene, error of the present look, used photos, skipped photos with reason codes, missing list, and three test photos for the pictures.

**Commands** (names are permanent, so please approve them)
- `learn_look {folder, with_subfolders?, camera?, picture_style?}` — long-running, returns a job. One job item, the folder, as `ReadCollection` does (V `submodules/core/src/photo_import.cpp:559`), with `JobStep::report` and `stopFlag` (V `submodules/core/include/core/jobs.h:91-92`). The result in `job_status` is the report. If not refused, the look file is written as "not in use".
- `check_look_photos {folder, …}` — read-only, only the survey.
- `list_looks`, `use_look {id, use}`, `rename_look {id, label}`, `delete_look {id}` (destructive), `import_look {file}`, `export_look {id, folder}`.
- `set_profile` and `list_profiles` exist already (V `submodules/core/src/edit_commands.cpp:175-181`).
- The file is written at once because a CLI call may be one process; a draft in memory would be lost (A about the CLI).

**Storage**
- Folder: `%LOCALAPPDATA%\PixelLight\looks\`, beside `presets` and `edits` (V `submodules/core/src/presets.cpp:184-187`, `file_system.cpp:928-939`).
- Format: the same JSON as `profiles/`, so the existing reader loads it (V `submodules/rawio/src/profile_files.cpp:202-224`).
- Id: `name` = "<model> <style> #<8 random hex>", `version` from 1. The random part stops two people's looks from colliding.
- Label: "My look: <style>", changeable.
- Never overwritten: a new fit is a new file (create-exclusive, as V `multi_fit.py:219-225`). The same name with other content is already rejected (V `profile_files.cpp:238-245`); the program folder is read first, so a user file can never shadow a shipped look.
- "In use" is a separate `looks/choices.json` (camera + style -> id), so look files never change. The combined store puts a chosen look first for its camera and lists unchosen ones without `picture_style`. Then `chooseDefault` picks the chosen look for unedited photos and never an unchosen one (V `submodules/core/src/photo_profiles.cpp:72-93`: first style match in list order wins).
- After a change: `Workspace::setProfileStore` with a new store (V `submodules/core/src/workspace.cpp:190-203`; today no client calls it).

**Edited photos**
- Made again: the old file stays, and edited photos keep their `ProfileId`; entry 0 of the history is frozen at the first commit (V `docs/architecture.md`, "Profiles").
- Deleted: the file goes to the recycle bin. Photos that used it open with the default look and a visible warning, and the saved name is kept (V architecture "Versions of the image maths"; `EventType::ProfileMissing`, `submodules/core/include/core/workspace.h:84`). Restoring the file repairs them.

**Sharing and strangers' files**
- `export_look` copies the JSON. It holds only numbers, model names, style, quality, scene count and `fitted_from: [{source: "photos of the owner of this look", scenes: n}]`. No file names, paths, dates or serial numbers (as the `--origin` mode, V `multi_fit.py:259,272`).
- Already checked on reading: JSON parse, finite numbers, value counts, HueSatMap size <= 1024, singular matrix, rising knots, positive saturation (V `profile_files.cpp:20,95-144`, `camera_look.cpp:30-60,86`).
- To add:
  - file size limit of 1 MB (`readText` is unbounded, V `:63-78`);
  - the guards of section 3, plus HueSatMap ranges (hue ±60°, scales 0.2..5);
  - text lengths (label 100, model names 64, at most 32 cameras);
  - an imported look is always labelled "From a file: …" and is never in use without `use_look`;
  - a test with deeply nested JSON.

## 5. Window flow

Entry: last item of the profile menu in the editor (V `clients/desktop/src/logic/controls.cpp:80-95`), "Learn the look of this camera…", and the same in the main menu.

1. **Choose.** Title "Learn the look of your camera".
   - "PixelLight compares your raw photos with the pictures your camera made of them. Then your photos start with the colours of your camera."
   - "Nothing leaves this computer."
   - Field "Folder" with "Choose…" (system dialog, V `clients/desktop/src/app/folder_dialog.h`), switch "With subfolders".
   - After the quick scan: list "Camera" and list "Picture style", each with its photo count.
   - Buttons "Start", "Cancel".
2. **Running.** Progress bar with "Stop" (as `JobProgress`, V `clients/desktop/src/app/job_progress.h`). One line that changes: "Looking at 312 photos", "Comparing photo 7 of 18", "Calculating the look", "Testing it on photos it has not seen". Below: "18 photos chosen, 9 different scenes".
3. **Result.** Picture pair of a test photo: left "Your camera", right "New look", with "Next photo" (3 photos).
   - Rating: "Good match" / "Usable, but more photos would help" / "Not good enough".
   - "Tested on 9 scenes it had not seen. Difference: 2.3 (below 3 is good)."
   - If there is a present look: "The look you use now: 2.1. The new one is not better."
   - "What would help:" e.g. "A bright outdoor photo", "A photo with blue sky".
   - Row "Photos left out (14)" opens a list with tiles and the reason on each (V tiles in `clients/desktop/src/logic/dialog_content.h:96-105`).
   - Buttons: "Use for new photos", "Keep, but do not use", "Delete". The default is "Use…" only when the look is good and better than the present one.
   - Refused: "This did not work." with the reasons and "Choose other photos".
4. **After.** Notice: "New photos from the EOS 77D in the style Neutral start with this look. Photos you have edited stay as they are."

Looks are managed in a list dialog like the presets (V `clients/desktop/src/app/preset_tasks.h`): rename, use / do not use, save a copy, add from a file, delete. Delete text: "Photos that use this look will show the standard look and a warning."

**Open point for the window agent (A):** dialogs show only thumbnail tiles today. The pair needs either a two-picture element in the dialog, or the editor's `Comparison` with the camera JPEG as the "before" side (`JpegPictures` already makes GPU pictures from JPEGs, V `clients/desktop/src/app/jpeg_pictures.h`). Rule 8 of `docs/code-structure-plan.md` (no reading back of pixels) must hold. Fallback for the first version: large tiles.

## 6. Speed, memory, energy (24 MP)

All figures are estimates except those marked V.

- **Scan** (metadata + thumbnail): about 5-10 ms per file. 2000 files take 10-20 s; 40 files under 1 s.
- **Per chosen photo:** decode 0.4 s (V, measured for the 77D in `build/reference_work/info.txt`), JPEG decode at half scale 0.1 s, binning and reduction 0.1 s, alignment 0.2-0.4 s. About 1 s per photo per thread.
- **Fit:** one iteration is about 30 ms (36,000 x 86²/2 operations), 20-40 iterations, so 1-2 s. With the stage about 5 s. Leave-one-out multiplies this by (scenes + 1).

| Photos / scenes | Preparation (3 threads) | Fit + test (3 threads) | Total |
|---|---|---|---|
| 6 / 5 | 2 s | 10 s | about 15 s |
| 20 / 12 | 7 s | 25 s | about 35 s |
| 40 / 30 | 14 s | 55 s | about 70 s |

Reference: Python needed 6 min 10 s for 18 files / 16 scenes with all four variants (V `build/reference_work/fit_neutral.log`).

- **Threads:** the `background` workers, 1-3 threads at low priority (V `clients/common/src/program.cpp:73`), so the window stays free.
- **Memory:** per photo in work, mosaic 51 MB + JPEG 72 MB (36 MB at half scale) + working images 30 MB, about 130-160 MB. Times 3 threads: under 0.5 GB. Kept per photo: 0.3 MB of samples. No disk cache. Graphics memory only for the 3 result pictures.
- **Energy:** 2-4 CPU-minutes for 40 photos, about 0.5-1 Wh. No work at rest. It runs on battery too, because the user started it (analysis otherwise pauses on battery).

## 7. Work packages

Each is for one agent. P1, P2, P7 and P8 can start in parallel.

| # | Content | Tests that prove it |
|---|---|---|
| P1 | `lookfit` skeleton + `solver`: robust Levenberg-Marquardt, 1-D minimiser | Recovers a known matrix + curve + gains from synthetic samples with 10 % outliers; agrees with scipy on one stored case to 1e-4 |
| P2 | `look_model`: predict (matrix, curve, stage, later HueSatMap), Delta E, `display_curve`; `color::checkLook` | The 12 shipped looks pass `checkLook`; a decreasing curve and a wild matrix fail; grey ramp stays grey |
| P3 | `alignment` + `samples` (FFT, coarse, fine, warp, mask, checkerboard) | Synthetic pair with known rotation, scale 1.02, shift and radial distortion: residual < 0.3 px; a pair from two different photos is rejected |
| P4 | `fitter`: multi-photo fit, scene groups, leave-one-out, extreme scenes, variant choice, rating | 6 synthetic scenes give "good"; 2 scenes are refused; an extreme scene is left out and named |
| P5 | **Parity with Python.** A dev tool in `tools/look_checks` runs the C++ fitter on a file list and writes JSON; a script runs `multi_fit.py --variant` on the same list and compares | On the 77D Neutral and Auto sets and one Sony and one Olympus set from `build/db`: leave-one-out mean within 0.15 dE per variant; mean dE between both looks on 5000 fixed camera colours < 0.5; the same photos skipped |
| P6 | Colour stage in the fit (after P1, P2, P4) | Parity as P5 for `matrix_stage`; the 77D Auto error drops from about 4.1 to about 3.3 |
| P7 | rawdecode: tone options, colour space, effect; into `Metadata` | One real file per brand with the option on and off; a damaged tag counts as unknown |
| P8 | rawio `UserLookFiles`: write, never overwrite, choices, combined store, import, export, stricter reader | Written file reads back equal; second save gets a new file; an oversized, nested or out-of-range file is rejected with a message; a user file cannot shadow a program look |
| P9 | `scene_choice`: survey, style groups, variety, missing list, reasons | Fake `PhotoSource`: mixed styles choose the largest plain group; 3 photos of one scene count once; no bright photo gives the "outdoor" hint |
| P10 | core: job, commands, services, `setProfileStore` after changes | Same script directly and through MCP gives the same result (the existing parity test); cancel leaves no file; an edited photo keeps its look after `use_look`; a deleted look gives `ProfileMissing` |
| P11 | Window: `look_tasks`, dialogs, texts (en, hu), list of looks | Every control names its command (existing test); screenshots of the 4 steps; refused case shows reasons |
| P12 | Result picture pair (after the decision in section 5) | Both sides show the same photo upright; no pixel read-back |
| P13 | Later: HueSatMap fit | Parity as P5 for `matrix_hsm` and `full` |

P5 runs on the development computer only, because the photos are not in git.

## 8. Risks and questions for you

**Risks**
- **Adaptive styles.** Canon "Auto" and Auto Lighting Optimizer change from photo to photo. The fit averages them: your Auto set gives 4.1 with the matrix and 3.0 with everything. Users will see "provisional" for such styles. The text must say that the camera itself varies.
- **Vignetting correction in the camera JPEG.** It is not modelled; only the centre 80 % is used. Wide lenses may add error (A, not measured).
- **Small previews.** If a brand embeds less than about 1000 px, there are too few smooth samples. This is unknown for cameras we have not seen.
- **Approximate base matrix.** For Canon the white balance calibration under the look is approximate (TODO.md:76). The learned look is right at the white balance of the photos and less sure far from it. All photos in one light makes this worse, hence the hint in rule 8.
- **Parity.** scipy's trust-region steps differ from ours, so equal numbers are not expected, only equal quality. Hence the tolerances in P5.
- **Tag meanings.** The Nikon, Canon and Olympus tags marked A are from memory. P7 must check them on real files.
- **Wording.** The user may think this is a calibration. Texts always say "look of your camera", never "calibration" (TODO.md:47).

**Questions only you can answer**
1. Colour stage in the first version (my advice: yes), HueSatMap later?
2. Are 3.0 for "good" and about 6.0 for "refuse" right, and may a provisional look be used for new photos at all, or only offered?
3. With no look from us: after a good fit, is "Use for new photos" the preselected button, or must the user always choose it?
4. With a look from us: may the user's look become the default when it tests better by 0.3, or only ever by the user's own choice?
5. The command names in section 4: once released they stay.
6. Delete: to the recycle bin, or for good as presets are?
7. Shared files: is "From a file" on the label enough, or should the first use of an imported look ask once more?
8. Should the program offer to send a good look to you for shipping? My advice: not in this version — "everything stays on the computer" is the promise.
9. May the feature run for a camera whose colours are only approximate (unknown body with a notice)? The look would hide the weak base.
10. The upper limit of 40 photos and about one minute: acceptable, or stop earlier, for example at 20 scenes?

### Critical Files for Implementation
- `D:\Projects\PixelLight\tools\profile_fit\multi_fit.py`
- `D:\Projects\PixelLight\tools\profile_fit\profile_fit.py`
- `D:\Projects\PixelLight\submodules\rawio\src\profile_files.cpp`
- `D:\Projects\PixelLight\submodules\core\src\photo_profiles.cpp`
- `D:\Projects\PixelLight\submodules\color\src\camera_look.cpp`

## 9. Decisions of 2026-12-24, until the owner says otherwise

1. The colour stage is part of the first version, the HueSatMap comes later.
2. "Good" up to 3.0, refused above 6.0. A provisional look is only used when the user chooses it.
3. The user always confirms. "Use for new photos" is the preselected button only for a good look that is better than the present one.
4. A look of ours is never replaced without the user's choice.
5. The command names are as in section 4. They can change until they are in a release.
6. Deleting moves the file to the recycle bin.
7. The label "From a file" is enough for a shared look.
8. The program never offers to send a look to anybody.
9. It also runs for a camera with approximate colours.
10. At most 40 photos.

## 10. Calculation part, done on 2026-12-24

P1 to P6 are done in `submodules/lookfit`, `model/look_fit.h`, `color/look_check.h` and `color/srgb.h`. Values marked A in this plan
and changed here were measured.

**Different from the plan**
- `LookFitter` has only `fit()`. `survey()`, the missing list and the rules for DNG, tone options and black and white styles belong to P9.
- The caller gives the threads to the constructor of `lookfit::CameraLookFitter` as a function that runs a loop. It blocks, so with a pool
  of workers the calling worker must do a part of the loop itself.
- The normal equations are summed for the values of the curve at its knots, where each pixel has few derivatives, and turned into those of the
  curve steps afterwards. All derivatives are exact, also those of the colour stage.
- A very weak pull (`CURVE_PULL`) holds the curve steps at the first curve. scipy can stop in a wrong place, because a step of nearly nothing has no
  derivative. In the Neutral set the matrix look was such a case.
- FFT: Eigen's own, with kissfft inside.
- The skin check of section 3 would have refused shipped looks: the tone curve alone changes hue and chroma by more. `checkLook` compares at the
  same lightness: skin may turn by 30 degrees, other colours by 60, chroma ratio 0.5 to 3. The matrix may have values down to -1.6 (the 700D has -1.32).
  The base is the matrix of the look itself, because an imported file has no other. A HueSatMap is only checked for its ranges.
- `present_error` stays empty when the present look has a HueSatMap (today only the OM-1).
- The raw picture is reduced by exact areas instead of whole pixels as in Python.
- A stopped photo or fit ends after the step it is in, by estimate within 1 s.

**Comparison with Python** (`tools/look_checks/compare_look_fit.py`): errors on unseen scenes, and the difference between the two looks on 5000 colours
of the photos. "Chance" is the difference between two Python looks from other random samples. "Repaired" is the Python tool with exact areas and
a rising first curve (`--repaired`).

| Set | Variant | Program | Python | Between the looks (chance) | Python repaired | Between the looks (chance) |
|---|---|---|---|---|---|---|
| 77D Neutral, 16 scenes | matrix | 2.41 | 2.52 | 0.48 (0.25) | 2.38 | 0.18 (0.12) |
| | stage | 2.42 | 2.51 | **0.52** (0.47) | 2.39 | 0.13 (0.12) |
| 77D Auto, 10 scenes | matrix | 4.04 | 4.13 | 0.35 (0.16) | 3.99 | 0.16 (0.37) |
| | stage | 3.11 | **3.27** | 0.38 (0.21) | 3.08 | 0.15 (0.16) |
| Sony Standard, 3 scenes | matrix | 1.95 | **2.17** | 0.24 (0.06) | 2.01 | 0.09 (0.10) |
| | stage | 2.19 | **3.96** | 0.10 (0.05) | 2.26 | 0.07 (0.08) |
| Olympus Natural, 4 scenes | matrix | 3.52 | 3.54 | 0.14 (0.07) | 3.51 | 0.11 (0.07) |
| | stage | 4.30 | 4.38 | 0.17 (0.07) | 4.29 | 0.09 (0.08) |

- Bold values are outside the limits of P5, which stay as they are. The program has the lower error in each of these cases, and against the repaired tool
  everything is inside. The same photos are skipped in all sets.
- The photos of the Sony and Olympus looks are not on the disk any more. The two small sets are free samples of two and four different bodies, so they test the
  calculation and say nothing about these cameras.
- `multi_fit.py` starts also the test fits at the maker matrix of the first Olympus photo. The comparison uses the first photo of each fit, like the program.
- For 5000 random colours, most of them stronger than in photos, two Python looks differ by 0.5 to 1.7. A limit of 0.5 makes no sense there.

**Speed and memory:** 40 photos of the 77D with 21 scenes need 33 s with 3 threads, 27 s of them for reading and comparing. About 1.5 s and 110 MB per photo
in work.

**Open for the other packages**
- Window (P11): texts for `LookGap` and the new values of `SkipReason`, and a hint when `may_have_tone_options` is set.
- P13: `ColourStage`, `ToneCurve` and `LookProblem` do not know a HueSatMap.

## 11. Settings of the camera and choice of photos (P7 and P9), done on 2026-12-24

**Tags.** Each meaning was read in the public tag list of ExifTool and compared with real files. Without a known value a setting is empty, never "off".

| Maker | Tone options | Colour space | Creative filter |
|---|---|---|---|
| Canon | 0x4018, places 2 (3 is off) and 3 (0 is off). Confirmed: highlight tone priority switches the optimizer off in the camera, and all six files with it and without HDR PQ say so. Without place 3 (550D, 60D, 1200D ...) never "off". Older ones and PowerShots: unknown | 0x00B4: 1 sRGB, 2 Adobe RGB. Confirmed: in 86 files of many cameras it always agrees with the EXIF. HDR PQ has 65535: unknown | Unknown: 0x4024 says "off" in all files, none with a filter was at hand |
| Nikon | 0x0022, 0 is off. Seen: 0, 3, 65535 (auto). D40, D200: unknown | 0x001E: 1, 2. Seen both | Unknown |
| Sony | 0xB025, 0x2004, 0x2005 not 0. Seen: DRO 0 and 3, saturation -3 | EXIF 1, or Adobe RGB when the interoperability index is R03. Seen both | 0x200E, only 0 seen |
| Olympus | 0x050F, 0x0503, 0x0505. The fourth value of the gradation says that the camera chose it, which counts as a tone option (Python ignores it) | 0x0507: 0, 1. Seen both, agrees with the EXIF | 0x0529, only 0 seen |
| Pentax | 0x0069 and 0x0079, first value 0 is off. Seen both | 0x0037: 0, 1. Seen both | Unknown |

For Nikon and Pentax nothing else in the file repeats the colour space. The colours of the previews fit the tag better than the opposite, but the scatter is large.

**Different from the plan**
- `survey()` gives a ready choice for every camera and style, so the user can take another style without a new search.
- "Tone options off" needs 5 different scenes, not 5 photos, and the suggested style needs a quarter as many such photos as the most used style has in total.
  The owner has 9 photos in Auto with the options off and 3205 in Neutral with "low": the old rule would have taken the 9.
- Missing things are found in the thumbnails, before the fit.
- A picture without colours is found in the thumbnail, so the name of the style does not matter. Sepia is only found by its name.
- `fit()` refuses the same photos as `survey()`: DNG, monochrome, creative filter, unknown colour space.
- The sizes and shapes of the previews are still checked in `fit()`.

**Measured** with the 77D, 3 threads, files in the cache of the system:

| Choice | Photos searched | Time of the search | Different scenes in 40 photos | Error on unseen scenes (Neutral) | Time of the fit |
|---|---|---|---|---|---|
| Section 10 | - | - | 21 | 1.52 | 29 s |
| One year | 560 | 0.2 s | 40 | 1.58 | 51 s |
| All photos | 4737 | 1.8 s | 40 | 1.86 | 71 s |

No scene is repeated any more (18 before). The errors belong to different sets of scenes; the larger set has more unusual light, its worst scene has 5.0. All three are "good".
The time grows because twice as many scenes are fitted and tested.

## 12. Storage and commands (P8 and P10), done on 2026-12-24

- `model/look_library.h` is the interface, `rawio::UserLookFiles` the implementation. `core/looks.h` has the functions for the window and the job,
  `look_commands.cpp` the commands.
- The name of a look of the user must end with " #" and 8 random hex digits. An imported file without them gets them, and a file copied by hand into the
  folder is left out. So it can never meet a look of the program, also not one of a later version.
- `choices.json` also holds changed labels, so the files of looks never change. A damaged one is kept under another name, one of a newer version is not touched.
- Using a look of the program takes back the choice of the user. A look without a known style cannot be used.
- Importing keeps only known fields, and forgets old choices for the same id. Looks of the program cannot be renamed, deleted or exported.
- `learn_look {folder | photos, subfolders?, camera?, picture_style?}` takes the group of the survey that fits, or the suggested one. The style "unknown"
  stands for photos that do not tell it. Without fitting photos the look is refused.
- `check_look_photos {folder | photos, subfolders?}` is a job too, because a slow drive with many photos takes long.
- `ProfileStore::sameCameras()` gives the names of one camera, only from looks of the program.
- `core::runParallel()` gives the threads to the fitter. The calling worker works too and never waits for a free one.
- One run over 727 photos of the 77D: the check needs 1.4 s. Learning needs 49 s, with 40 photos chosen, 38 scenes used, error 1.4 (the shipped look has 1.5).

## 13. Window (P11 and P12), done on 2026-12-24

- `app/look_tasks` has the steps, `app/look_list` the list of the own looks, `app/look_pictures` the picture pair, `logic/look_messages` all sentences.
  A part can add to the drop-down list of a setting with `Part::extendList()`.
- `JobItem::stage` tells the step and the counts of any long job (`JobStep::report()`).
- The pair is two `<photo/>` elements in the dialog, `DialogContent::pictures`. The camera picture comes from `JpegPictures`, the other one is a usual
  request to the renderer, so no pixels are read back.
- The first name of a look is in the language of the window, and so is the mark of a look from a file (the CLI and MCP use the English one). `rawio` adds a number to a name that is taken.
- Left out: thumbnails in the list of the photos left out, and the step in the answer of `job_status`.
