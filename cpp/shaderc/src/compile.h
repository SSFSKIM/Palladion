#pragma once
#include <memory>
#include <set>
#include <string>

#include <slang.h>
#include <slang-com-ptr.h>

#include "palladion/shaderc/wire/shaderc_generated.h"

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
  std::set<std::string> closed_;  // the engine's own modules, which no shader imports
  Slang::ComPtr<slang::IGlobalSession> global_;
  Slang::ComPtr<slang::ISession> session_;
};

}  // namespace palladion::shaderc
