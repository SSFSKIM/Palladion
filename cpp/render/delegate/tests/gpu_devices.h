// The devices the delegate's GPU tests run on: every backend this build has (narrowed by
// PLD_DELEGATE_GPU_BACKENDS), each under its validation layer, with any backend error a test
// failure. A host's own backend is required under PALLADION_REQUIRE_GPU=1.
#pragma once
#include <gtest/gtest.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "palladion/rhi/rhi.h"

namespace palladion::render::delegate::test {

inline bool require_gpu() {
  const char* v = std::getenv("PALLADION_REQUIRE_GPU");
  return v && std::string(v) == "1";
}

inline std::vector<rhi::Backend> backends() {
  const char* only = std::getenv("PLD_DELEGATE_GPU_BACKENDS");
  std::vector<rhi::Backend> out;
  for (rhi::Backend b : rhi::builtBackends())
    if (!only || std::string(only).find(rhi::backendName(b)) != std::string::npos) out.push_back(b);
  return out;
}

inline bool required(rhi::Backend b) {
#ifdef __APPLE__
  return b == rhi::Backend::Metal && require_gpu();
#else
  return b == rhi::Backend::Vulkan && require_gpu();
#endif
}

inline std::unique_ptr<rhi::Device> device(rhi::Backend b, rhi::SyncMode sync = rhi::SyncMode::Derived) {
  rhi::DeviceOptions o;
  o.validation = true;
  o.sync = sync;
  o.onError = [](const char* m) { ADD_FAILURE() << "backend error: " << m; };
  return rhi::createDevice(b, o);
}

}  // namespace palladion::render::delegate::test
