# Notice: the numbers of Palladion's AgX view

`agx.ocio` and `make_agx_contrast.py` take numbers, and only numbers, from Filament's
`filament/src/ToneMapper.cpp` (https://github.com/google/filament), Copyright (C) 2021 The Android
Open Source Project, licensed under the Apache License, Version 2.0 (`LICENSE-Apache-2.0.txt`
beside this file):

- the inset matrix `AgXInsetMatrix` and the matrix `AgXOutsetMatrixInv`, whose inverse is the
  outset (written in `agx.ocio` as Filament applies them, since Filament's constructor lists
  columns);
- the log2 range `AgxMinEv` = −12.47393 and `AgxMaxEv` = 4.026069;
- the coefficients of the polynomial fit `agxDefaultContrastApprox`, which
  `make_agx_contrast.py` evaluates into the table `agx_contrast.spi1d` and, to the power of 1.2,
  into `agx_film_contrast.spi1d`.

What changed: the numbers are arranged as OpenColorIO transforms (matrices, ranges, a log, a 1D
table, an exponent), the polynomial is sampled into a 4096-entry table, and the conversions
between linear Rec.709 and linear Rec.2020 around Filament's steps are derived here from the
primaries' chromaticities. No code is copied. Nothing comes from `sobotka/AgX`, `EaryChow/AgX`,
`EaryChow/AgX_LUT_Gen` or Blender.
