# Camera look profiles

Each JSON file reproduces the look of one camera's own JPEGs. The profiles were fitted with
`tools/profile_fit` from raw photos and the previews the cameras stored in them.

- `licence` is the licence of the profile file. Profiles fitted from at least one CC BY-SA photo are
  CC BY-SA 4.0 to the extent any rights subsist in them. Profiles fitted only from CC0 photos are CC0 1.0.
- `fitted_from` credits every photo: author, source and licence. Only colour parameters were derived from
  the photos. No endorsement by the photographers or camera makers is implied.
- `quality` is `good` for at least 5 scenes with a mean error of at most 3.0 (Delta E 76) on photos left out
  of the fit, otherwise `provisional`.
- `picture_style` is the camera setting the profile reproduces.

These licences cover the files in this folder, not the PixelLight source code.
