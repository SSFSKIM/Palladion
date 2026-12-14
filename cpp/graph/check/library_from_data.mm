#include "library_from_data.h"

#import <Metal/Metal.h>

#include <chrono>

namespace palladion::graph::check {

DataToLibrary data_to_library(const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                              const std::vector<std::vector<std::uint8_t>>& metallibs) {
  DataToLibrary out;
  if (modules.size() != metallibs.size()) {
    out.error = std::to_string(modules.size()) + " modules but " + std::to_string(metallibs.size()) + " metallibs";
    return out;
  }
  @autoreleasepool {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
      out.error = "no Metal device";
      return out;
    }
    NSMutableArray<id<MTLLibrary>>* made = [NSMutableArray array];
    const auto t0 = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < modules.size(); ++i) {
      const std::vector<std::uint8_t>& b = metallibs[i];
      dispatch_data_t data = dispatch_data_create(b.data(), b.size(), nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
      NSError* err = nil;
      id<MTLLibrary> lib = [device newLibraryWithData:data error:&err];
      if (!lib) {
        out.error = "module '" + modules[i]->id + "': its metallib does not load: " +
                    (err ? err.localizedDescription.UTF8String : "unknown");
        break;
      }
      [made addObject:lib];
    }
    out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    for (std::size_t i = 0; out.error.empty() && i < made.count; ++i) {
      NSArray<NSString*>* names = made[i].functionNames;
      for (const gpu::ShaderEntry& e : modules[i]->entries)
        if (![names containsObject:[NSString stringWithUTF8String:e.name.c_str()]]) {
          out.error = "module '" + modules[i]->id + "': its metallib has no function '" + e.name + "'";
          break;
        }
      if (out.error.empty()) ++out.libraries;
    }
  }
  return out;
}

}  // namespace palladion::graph::check
