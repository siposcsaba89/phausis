# Camera look profiles

Each JSON file reproduces the look of one camera's own JPEGs. The profiles were fitted with
`tools/profile_fit` from raw photos and the previews the cameras stored in them.

- `name` and `version` identify the profile in the edits of a photo. A released version never changes: a better fit is a
  new file with the next version, and the old file stays. A file without them, or with a pair that another file with
  different content already has, is not loaded.
- `label` is what the user sees. `default` marks the profile a photo of these cameras starts with; of several versions,
  the newest one is used. `cameras` lists the model names as the photo files spell them.
- `licence` is the licence of the profile file. Profiles fitted from at least one CC BY-SA photo are
  CC BY-SA 4.0 to the extent any rights subsist in them. Profiles fitted only from CC0 photos are CC0 1.0.
- A profile fitted only from photos of the PixelLight author belongs to that author, all rights reserved like the program.
  Its `fitted_from` states only this origin and the number of scenes.
- `fitted_from` credits every other photo: author, source and licence. Only colour parameters were derived from
  the photos. No endorsement by the photographers or camera makers is implied.
- `quality` is `good` for at least 5 scenes with a mean error of at most 3.0 (Delta E 76) on photos left out
  of the fit, otherwise `provisional`.
- `picture_style` is the camera setting the profile reproduces. An unedited photo taken with this setting starts with the
  profile, even when `default` is false. Without the field a profile is only offered, and its label names the setting.

These licences cover the files in this folder, not the PixelLight source code.
