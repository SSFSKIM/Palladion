#include "palladion/render/expr/kernel_bindings.h"

#include "palladion/render/expr/abi.h"

namespace palladion::render::expr {

std::span<const rhi::ShaderBindingUse> kernel_bindings() {
  using rhi::BindingType;
  static const rhi::ShaderBindingUse uses[abi::kBindingCount] = {
      {abi::kGroup, abi::kBindingJob, BindingType::StorageBufferReadOnly, false},
      {abi::kGroup, abi::kBindingLeaves, BindingType::StorageBufferReadOnly, false},
      {abi::kGroup, abi::kBindingAux, BindingType::StorageBufferReadOnly, false},
      {abi::kGroup, abi::kBindingUv, BindingType::StorageBufferReadOnly, false},
      {abi::kGroup, abi::kBindingOut, BindingType::StorageBuffer, false},
  };
  return uses;
}

}  // namespace palladion::render::expr
