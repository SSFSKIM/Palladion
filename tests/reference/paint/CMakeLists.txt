# tests/reference/paint/ — the exact renderer's 2D part (C9, `exact-2d`): a picture as the definition
# page has it (picture.h), drawn by exact area (overlay.h) and, to judge that, point by point
# (point_picture.h). It includes nothing of the engine's renderer.
pld_library(pld_reference_paint SOURCES src/outline.cpp src/mix.cpp src/overlay.cpp)
pld_library(pld_reference_paint_points SOURCES src/point_picture.cpp PUBLIC_DEPS pld_reference_paint)

pld_test(pld_reference_paint_test
  SOURCES tests/random_picture.cpp tests/agree_test.cpp
  DEPS pld_reference_paint_points LABELS reference)
