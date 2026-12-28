// What of an author's file one of its types needs. An author keeps a film's shaders in one file, some hundred lines, and the compiler checks
// all of them, for each type and each kernel: most of what an edit waited for. So the kernels are made from the type and what it names, while
// the whole file is checked beside that (compile.cpp, Job::run), and whatever is wrong anywhere is told as it was.
#pragma once
#include <string>
#include <string_view>

namespace palladion::shaderc {

/// `text`, `code` with its comments and strings blanked, without the structs and the functions that nothing leads to from `type`, on as many
/// lines: every name that stands in what stays leads to all that is called so. Empty where too little would go to be worth it, and where the
/// text has a macro, which may stand for any name.
std::string trimmed(const std::string& text, const std::string& code, std::string_view type);

}  // namespace palladion::shaderc
