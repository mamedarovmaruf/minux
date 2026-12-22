# Bibata Modern Ice and Modern Classic — left_ptr

Copyright (C) 2018 Abdulkaiz Khatri (ful1e5)

This directory contains the static, normal (non-mirrored) arrow from
[Bibata Cursor at ddb09273cde49faeb6a32282660ff4293f52d6e0](https://github.com/ful1e5/Bibata_Cursor/tree/ddb09273cde49faeb6a32282660ff4293f52d6e0).
The upstream [LICENSE](LICENSE) is included verbatim, including the author's
GPL version 3 or later notice and warranty disclaimer. Minux retains its own
[root license](../../LICENSE).

- [left_ptr.svg](left_ptr.svg) is the unmodified target of upstream
  `svg/modern/left_ptr.svg` (`svg/groups/modern/left_ptr.svg`).
- The converter applies the `Bibata-Modern-Ice` substitutions from
  `render.json` in memory. The fill is white and the outline is black.
  For `Bibata-Modern-Classic`, the same file specifies the inverse palette
  (black fill, white outline). The desktop inverts only the grayscale byte
  of the shared Ice raster, keeping the original coverage and hotspot.
- The hotspot in `configs/normal/x.build.toml`, section `[cursors.left_ptr]`,
  is (55, 17) on the original 256 × 256 canvas. Scaling to 32 × 32 and
  rounding to the nearest pixel gives (7, 2). The canvas is not cropped.

Minux conversion (2026-12-20): rasterize with Inkscape and pack grayscale
and opacity into [bibata.h](../../bibata.h). The kernel uses the checked-in
header. To regenerate from the repository root with Python 3, Inkscape 1.4
and Pillow 13.0.0:

```sh
python3 assets/bibata/convert.py
git diff --exit-code -- bibata.h
```
