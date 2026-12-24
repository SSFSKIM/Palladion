// The bytes of a shader's source (resources.fbs ShaderSource) as the SDK writes them (python/palladion/core/shaders.py
// source_bytes). Its hash gives the shader its seed and its name in every key, so another layout of the same text would be
// another shader.
#pragma once
#include <cstdint>
#include <ranges>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::ir {

/// `files`: pairs of a path and a text.
template <std::ranges::forward_range Files>
std::vector<std::uint8_t> shader_source_bytes(const Files& files) {
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  std::vector<flatbuffers::Offset<schema::ShaderFile>> made;
  for (const auto& [path, text] : files) {
    const auto p = b.CreateString(path), t = b.CreateString(text);
    schema::ShaderFileBuilder f(b);
    f.add_path(p);
    f.add_text(t);
    made.push_back(f.Finish());
  }
  const auto all = b.CreateVector(made);
  schema::ShaderSourceBuilder s(b);
  s.add_files(all);
  b.Finish(s.Finish());
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

}  // namespace palladion::ir
