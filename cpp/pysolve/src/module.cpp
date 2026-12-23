// The build's timing solve inside the SDK's process: the answer of `pld-ir solve` (cpp/ir/tools/pld_ir.cpp), without
// starting a program for each question. It answers a good scene alone. Whatever is wrong with a wire or its timing gives
// None, and the caller asks `pld-ir solve`, which says what.
#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <cstdint>
#include <cstring>
#include <exception>
#include <optional>
#include <span>

#include "palladion/eval/timing.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/verifier.h"

namespace ir = palladion::ir;
namespace ev = palladion::eval;

namespace {

/// The scene in a container that is whole, of this build's versions and of timing alone (`Scene.timing_wire`); null for
/// any other.
const palladion::schema::ScenePackage* scene_in(std::span<const std::uint8_t> file) {
  const auto at = [&](std::size_t offset) {
    std::uint64_t v;
    std::memcpy(&v, file.data() + offset, sizeof v);
    return v;
  };
  if (file.size() < ir::kHeaderSize || std::memcmp(file.data(), ir::kContainerMagic, 4) != 0) return nullptr;
  if (std::uint32_t(at(4)) != ir::kContainerVersion || std::uint32_t(at(8)) != 0 || at(40) != file.size()) return nullptr;
  const std::uint64_t offset = at(16), size = at(24);
  if (offset % 8 != 0 || offset > file.size() || size > file.size() - offset) return nullptr;
  const auto scene = file.subspan(offset, size);
  if (std::uintptr_t(scene.data()) % 8 != 0) return nullptr;
  flatbuffers::Verifier verifier(scene.data(), scene.size(), ir::verifier_options());
  if (!palladion::schema::VerifyScenePackageBuffer(verifier)) return nullptr;
  const auto* package = palladion::schema::GetScenePackage(scene.data());
  if (package->schema_version() != ir::kSchemaVersion) return nullptr;
  // What may be wrong with nodes is the build's to say (PackageBuild::from_wire): a compile asks with none but the root.
  const auto* nodes = package->composition() ? package->composition()->nodes() : nullptr;
  return !nodes || nodes->size() <= 1 ? package : nullptr;
}

/// (((start, end), ...), frames) in frames; None for a wire or a timing that is refused.
PyObject* solve(PyObject*, PyObject* wire) {
  if (!PyBytes_Check(wire)) return PyErr_Format(PyExc_TypeError, "a wire is bytes, not %s", Py_TYPE(wire)->tp_name);
  std::optional<ev::SolvedTiming> solved;
  try {
    ir::Diagnostics diagnostics;
    const auto* scene = scene_in({reinterpret_cast<const std::uint8_t*>(PyBytes_AS_STRING(wire)), std::size_t(PyBytes_GET_SIZE(wire))});
    if (scene) solved = ev::solve_timing(*scene, diagnostics);
    if (!solved || diagnostics.has_errors()) Py_RETURN_NONE;
  } catch (const std::exception&) {
    Py_RETURN_NONE;
  }
  PyObject* rows = PyTuple_New(Py_ssize_t(solved->intervals.size()));
  for (std::size_t i = 0; rows && i < solved->intervals.size(); ++i) {
    PyObject* row = Py_BuildValue("(LL)", (long long)solved->intervals[i].start(), (long long)solved->intervals[i].end());
    if (!row) Py_CLEAR(rows);
    else PyTuple_SET_ITEM(rows, Py_ssize_t(i), row);
  }
  return rows ? Py_BuildValue("(NL)", rows, (long long)solved->duration) : nullptr;
}

PyMethodDef functions[] = {{"solve", solve, METH_O, "The solved intervals and the scene's length, in frames; None for a wire or a timing that is refused."},
                           {nullptr, nullptr, 0, nullptr}};
PyModuleDef module = {PyModuleDef_HEAD_INIT, "_palladion_solve", "The timing solve (cpp/pysolve).", 0, functions, nullptr, nullptr, nullptr, nullptr};

}  // namespace

PyMODINIT_FUNC PyInit__palladion_solve() { return PyModuleDef_Init(&module); }
