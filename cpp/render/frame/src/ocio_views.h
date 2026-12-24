// The frame pipeline's OpenColorIO views as the build generated them (pld-ocio-views, C1 FD10): each
// view's record and the one float table their GPU code reads. Defined by the generated
// ocio_views.gen.cpp; internal to the frame library.
#pragma once
#include <cstddef>
#include <cstdint>

namespace palladion::render::frame::detail {

struct OcioViewRecord {
  const char* name;       // the preset's settings.view_transform
  std::uint32_t shader_id;
  bool ocio;              // false: written by hand (a .slang file)
  const char* source;     // OpenColorIO version, config, display, view, input colour space
  const char* hash;       // BLAKE3 of the config as written, the generated code and its tables
};

struct OcioViews {
  const OcioViewRecord* views;
  std::size_t count;
  const float* table;     // composite_common.slang's viewTables
  std::size_t table_floats;
  const char* config_hash;  // over every view's hash, in order: the colour configuration hash
};

extern const OcioViews kOcio;

}  // namespace palladion::render::frame::detail
