#pragma once
#include <memory>
#include <string>

#include <slang.h>
#include <slang-com-ptr.h>

#include "palladion/shaderc/wire/shaderc_generated.h"
#include "shells.h"

namespace palladion::shaderc {

/// The compiler with the engine's modules loaded: what takes 0.3 s once. A request is answered in a child of the process
/// that holds it (main.cpp), so nothing one shader leaves reaches the next.
class Compiler {
 public:
  Compiler();
  ~Compiler();
  std::unique_ptr<wire::CompiledT> compile(const wire::CompileT& request);
  const char* version() const { return global_->getBuildTagString(); }

 private:
  class Files;
  std::unique_ptr<Files> files_;
  std::unique_ptr<Shells> shells_;
  Slang::ComPtr<slang::IGlobalSession> global_;
  Slang::ComPtr<slang::ISession> session_;
};

/// What this process, made for one request, writes its answer to: those that it makes in turn let go of it.
void answer_goes_to(int fd);

}  // namespace palladion::shaderc
