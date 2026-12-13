#include "text_to_library.h"

#import <Metal/Metal.h>

#include <chrono>

namespace palladion::graph::check {

TextToLibrary text_to_library(const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                              const std::function<void()>& while_open) {
  TextToLibrary out;
  @autoreleasepool {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
      out.error = "no Metal device";
      return out;
    }
    NSError* err = nil;
    // Precise lifetime: under ARC an ordinary local may be released after its last use, before while_open runs.
    __attribute__((objc_precise_lifetime)) id<MTL4Compiler> compiler = [device newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&err];
    if (!compiler) {
      out.error = std::string("no MTL4Compiler: ") + (err ? err.localizedDescription.UTF8String : "unknown");
      return out;
    }
    MTLCompileOptions* co = [MTLCompileOptions new];
    co.mathMode = MTLMathModeSafe;  // as the layer's MtlBackend::library
    co.preserveInvariance = YES;
    __attribute__((objc_precise_lifetime)) NSMutableArray<id<MTLLibrary>>* made = [NSMutableArray array];
    const auto t0 = std::chrono::steady_clock::now();
    for (const auto& m : modules) {
      if (m->msl.empty()) {
        out.error = "module '" + m->id + "' has no Metal Shading Language";
        break;
      }
      MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
      ld.source = [[NSString alloc] initWithBytes:m->msl.data() length:m->msl.size() encoding:NSUTF8StringEncoding];
      ld.options = co;
      ld.name = [NSString stringWithUTF8String:m->id.c_str()];
      err = nil;
      id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
      if (!lib) {
        out.error = "module '" + m->id + "' does not compile: " + (err ? err.localizedDescription.UTF8String : "unknown");
        break;
      }
      [made addObject:lib];
      ++out.libraries;
    }
    out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (while_open) while_open();
  }
  return out;
}

}  // namespace palladion::graph::check
