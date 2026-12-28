// The compiled writer's Python face: `_palladion_wire`, which python/palladion/ir/builder.py loads from the build.
//
//   Builder(size)          the methods of flatbuffers.Builder the SDK writes a scene with (builder.h has the bytes), and
//                          the parts of a scene there are most of, whole: ExprGraph(records, operands) and
//                          ExprRef(indices) from what the compiled nodes hand over, ConstantProperty(id, values, type)
//   install(schema_fb)     replaces the module's one-call field functions by compiled ones; each keeps the function it
//                          replaces and calls it when it is given any other builder (flatbuffers' own)
//   schema_module          SHA-256 of the schema_fb.py the field table was read from
//   unit_normals(normals, positions, triangles)
//                          core/meshes.py's work on an author's normals, `normals` changed in place (normals.h): (the
//                          first vertex without one or -1, how far the triangles agree with them, and at most could)
//   smooth_normals(positions, triangles, angle)
//                          core/meshes.py's normals for a mesh to be shaded smooth (smooth.h): (positions, triangles,
//                          normals, source) as bytearrays, or None where no triangle has an area
//   outline_needed(points, keep, error, math.hypot), outline_ears(points, tol), outline_crossing(from, to, tol)
//                          three_d/outlines.py's steps over single points (outlines.h): the first changes `keep` in place,
//                          the second gives the triangles as a bytearray of int64
//   body_depth(corners), depths(body, places)
//   noise(places, kind, seed, octaves, share), tube_at(way, places, way out too), skin(points, normals, triangles), skin_at(skin, places, straight),
//   ground_rivers, ground_rain, ground_slides, ground_drains (palladion/eval/ground.h)
//                          three_d/depth.py's depth in a body of triangles (eval/depth.h): what the first makes, asked for
//                          places, gives a bytearray of numbers
//
// Refusals are the Python Builder's: its exception classes, and its TypeError for a number out of a field's range.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
// Python.h comes first, as its documentation asks.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "palladion/pywire/builder.h"
#include "palladion/pywire/expr_record.h"
#include "palladion/eval/depth.h"
#include "palladion/eval/forms.h"
#include "palladion/eval/ground.h"
#include "palladion/pywire/normals.h"
#include "palladion/pywire/outlines.h"
#include "palladion/pywire/smooth.h"

namespace {

using palladion::pywire::Builder;
using palladion::pywire::BuilderError;

enum class Op { Bool, Uint8, Uint16, Uint32, Uint64, Int8, Int16, Int32, Int64, Float32, Float64,
                OffsetSlot, StructSlot, StartObject, EndObject, StartVector };
union Number {
  std::int64_t i;
  double d;
};
struct Row {
  const char* name;
  Op op;
  std::uint32_t slot;  // or the table's field count, or the vector's element size
  std::uint32_t alignment;
  Number fallback;     // the field's default
};
#include "fields.inc"

using Constants = std::map<std::pair<std::uint16_t, std::vector<std::uint64_t>>, Builder::Offset>;
struct PyBuilder {
  PyObject_HEAD
  Builder* b;
  Constants* constants;  // the properties of numbers written, by id and exact bits
};
struct Field {
  PyObject_HEAD
  vectorcallfunc call;
  const Row* row;
  PyObject* python;  // the generated function it stands for
};
extern PyTypeObject BuilderType, FieldType;

std::array<PyObject*, 6> errors{};  // flatbuffers.builder's classes, by BuilderError::Kind
PyObject* ndarray = nullptr;

/// Runs `f`, turning what it throws into the Python exception; `f` may also return null with one set.
template <class F>
PyObject* guarded(F&& f) noexcept {
  try {
    return f();
  } catch (const BuilderError& e) {
    PyErr_SetString(errors[std::size_t(e.kind)], e.what());
  } catch (const palladion::pywire::FieldRange& e) {
    PyErr_SetString(PyExc_TypeError, e.what());
  } catch (const std::bad_alloc&) {
    PyErr_NoMemory();
  } catch (const std::exception& e) {
    PyErr_SetString(PyExc_RuntimeError, e.what());
  }
  return nullptr;
}

PyObject* none() { return Py_NewRef(Py_None); }
PyObject* number(std::size_t v) { return PyLong_FromSize_t(v); }

/// A Python error is set: unwinds to `guarded`'s caller without touching it.
struct Raised {};
template <class F>
PyObject* checked(F&& f) noexcept {
  return guarded([&]() -> PyObject* {
    try {
      return f();
    } catch (const Raised&) {
      return nullptr;
    }
  });
}

std::size_t size_of(PyObject* o) {
  const std::size_t v = PyLong_AsSize_t(o);
  if (v == std::size_t(-1) && PyErr_Occurred()) throw Raised{};
  return v;
}

Builder::Offset offset_of(PyObject* o) {
  const std::size_t v = size_of(o);
  if (v > std::numeric_limits<Builder::Offset>::max()) {
    PyErr_Format(PyExc_TypeError, "bad number %zu for type uint32", v);
    throw Raised{};
  }
  return Builder::Offset(v);
}

[[noreturn]] void bad_number(PyObject* o, const char* type) {
  PyErr_Clear();
  PyErr_Format(PyExc_TypeError, "bad number %S for type %s", o, type);
  throw Raised{};
}

template <class T>
constexpr const char* name_of() {
  if constexpr (std::is_same_v<T, bool>) return "bool";
  else if constexpr (std::is_same_v<T, std::uint8_t>) return "uint8";
  else if constexpr (std::is_same_v<T, std::uint16_t>) return "uint16";
  else if constexpr (std::is_same_v<T, std::uint32_t>) return "uint32";
  else if constexpr (std::is_same_v<T, std::uint64_t>) return "uint64";
  else if constexpr (std::is_same_v<T, std::int8_t>) return "int8";
  else if constexpr (std::is_same_v<T, std::int16_t>) return "int16";
  else if constexpr (std::is_same_v<T, std::int32_t>) return "int32";
  else return "int64";
}

double real(PyObject* o) {
  const double v = PyFloat_AsDouble(o);
  if (v == -1.0 && PyErr_Occurred()) throw Raised{};
  return v;
}

float narrow(double v) {
  const float f = float(v);
  if (std::isinf(f) && !std::isinf(v)) {
    PyErr_SetString(PyExc_OverflowError, "float too large to pack with f format");
    throw Raised{};
  }
  return f;
}

template <class T>
T integer(PyObject* o) {
  if constexpr (std::is_same_v<T, bool>) {
    if (o == Py_True) return true;
    if (o == Py_False) return false;
    if (!PyIndex_Check(o)) {  // numpy's bool, or a float from 0 to 1: its truth, as the Python writer's struct takes it
      const int in = PyObject_RichCompareBool(o, Py_False, Py_GE), most = in > 0 ? PyObject_RichCompareBool(o, Py_True, Py_LE) : in;
      if (most < 0) throw Raised{};
      if (!most) bad_number(o, "bool");
      const int truth = PyObject_IsTrue(o);
      if (truth < 0) throw Raised{};
      return truth != 0;
    }
  }
  PyObject* n = PyLong_CheckExact(o) ? Py_NewRef(o) : PyNumber_Index(o);
  if (!n) throw Raised{};
  if constexpr (std::is_same_v<T, std::uint64_t>) {
    const unsigned long long v = PyLong_AsUnsignedLongLong(n);
    Py_DECREF(n);
    if (v == static_cast<unsigned long long>(-1) && PyErr_Occurred()) bad_number(o, name_of<T>());
    return T(v);
  } else {
    const long long v = PyLong_AsLongLong(n);
    Py_DECREF(n);
    if (v == -1 && PyErr_Occurred()) bad_number(o, name_of<T>());
    if (v < static_cast<long long>(std::numeric_limits<T>::min()) || v > static_cast<long long>(std::numeric_limits<T>::max()))
      bad_number(o, name_of<T>());
    return T(v);
  }
}

/// Written unless it equals the default and defaults are not forced (Builder.PrependSlot).
template <class T>
void scalar_slot(Builder& b, const Row& r, PyObject* o) {
  if constexpr (std::is_floating_point_v<T>) {
    const double v = real(o);
    if (v == r.fallback.d && !b.forces_defaults()) return;
    if constexpr (std::is_same_v<T, float>) b.prepend(narrow(v));
    else b.prepend(v);
  } else {
    if (!b.forces_defaults()) {  // compared before it is converted: 0.0 is the default 0
      PyObject* fallback = PyLong_FromLongLong(r.fallback.i);
      if (!fallback) throw Raised{};
      const int same = PyObject_RichCompareBool(o, fallback, Py_EQ);
      Py_DECREF(fallback);
      if (same < 0) throw Raised{};
      if (same) return;
    }
    b.prepend(integer<T>(o));
  }
  b.slot(r.slot);
}

// ------------------------------------------------------------------ field functions

PyObject* field_call(PyObject* self, PyObject* const* args, std::size_t nargsf, PyObject* kwnames) {
  const Field& f = *reinterpret_cast<Field*>(self);
  const Row& r = *f.row;
  const Py_ssize_t n = PyVectorcall_NARGS(nargsf), wanted = r.op == Op::StartObject || r.op == Op::EndObject ? 1 : 2;
  // Another builder, keywords, a wrong count: the generated function's own business, its error message included.
  if (n != wanted || kwnames || !Py_IS_TYPE(args[0], &BuilderType)) return PyObject_Vectorcall(f.python, args, nargsf, kwnames);
  Builder& b = *reinterpret_cast<PyBuilder*>(args[0])->b;
  return checked([&]() -> PyObject* {
    switch (r.op) {
      case Op::Bool: scalar_slot<bool>(b, r, args[1]); break;
      case Op::Uint8: scalar_slot<std::uint8_t>(b, r, args[1]); break;
      case Op::Uint16: scalar_slot<std::uint16_t>(b, r, args[1]); break;
      case Op::Uint32: scalar_slot<std::uint32_t>(b, r, args[1]); break;
      case Op::Uint64: scalar_slot<std::uint64_t>(b, r, args[1]); break;
      case Op::Int8: scalar_slot<std::int8_t>(b, r, args[1]); break;
      case Op::Int16: scalar_slot<std::int16_t>(b, r, args[1]); break;
      case Op::Int32: scalar_slot<std::int32_t>(b, r, args[1]); break;
      case Op::Int64: scalar_slot<std::int64_t>(b, r, args[1]); break;
      case Op::Float32: scalar_slot<float>(b, r, args[1]); break;
      case Op::Float64: scalar_slot<double>(b, r, args[1]); break;
      case Op::OffsetSlot: {
        const Builder::Offset at = offset_of(args[1]);
        if (at != 0 || b.forces_defaults()) {
          b.prepend_offset(at);
          b.slot(r.slot);
        }
        break;
      }
      case Op::StructSlot:
        if (const Builder::Offset at = offset_of(args[1]); at != 0) b.struct_slot(r.slot, at);
        break;
      case Op::StartObject: b.start_object(r.slot); break;
      case Op::EndObject: return number(b.end_object());
      case Op::StartVector: return number(b.start_vector(r.slot, size_of(args[1]), r.alignment));
    }
    return none();
  });
}

void field_dealloc(PyObject* self) {
  Py_XDECREF(reinterpret_cast<Field*>(self)->python);
  Py_TYPE(self)->tp_free(self);
}

PyObject* field_repr(PyObject* self) {
  return PyUnicode_FromFormat("<compiled field function %s>", reinterpret_cast<Field*>(self)->row->name);
}

PyObject* field_getattr(PyObject* self, PyObject* name) {  // __name__, __doc__, ...: the generated function's
  if (PyObject* own = PyObject_GenericGetAttr(self, name)) return own;
  if (!PyErr_ExceptionMatches(PyExc_AttributeError)) return nullptr;
  PyErr_Clear();
  return PyObject_GetAttr(reinterpret_cast<Field*>(self)->python, name);
}

// ------------------------------------------------------------------ Builder's methods

Builder& self_of(PyObject* self) { return *reinterpret_cast<PyBuilder*>(self)->b; }

/// A method of N positional arguments.
template <Py_ssize_t N, auto F>
PyObject* method(PyObject* self, PyObject* const* args, Py_ssize_t n) {
  if (n != N) return PyErr_Format(PyExc_TypeError, "this method of the compiled Builder takes %zd arguments (%zd given)", N, n);
  return checked([&] { return F(self_of(self), args); });
}
template <auto F>
PyCFunction as_method() {
  return reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(F));
}

template <class T>
PyObject* prepend(Builder& b, PyObject* const* a) {
  if constexpr (std::is_same_v<T, float>) b.prepend(narrow(real(a[0])));
  else if constexpr (std::is_same_v<T, double>) b.prepend(real(a[0]));
  else b.prepend(integer<T>(a[0]));
  return none();
}

/// The bytes of a bytes or a bytearray, or no value.
bool bytes_of(PyObject* o, std::span<const std::uint8_t>& out) {
  if (PyBytes_Check(o)) out = {reinterpret_cast<const std::uint8_t*>(PyBytes_AS_STRING(o)), std::size_t(PyBytes_GET_SIZE(o))};
  else if (PyByteArray_Check(o)) out = {reinterpret_cast<const std::uint8_t*>(PyByteArray_AS_STRING(o)), std::size_t(PyByteArray_GET_SIZE(o))};
  else return false;
  return true;
}

PyObject* create_string(Builder& b, PyObject* const* a) {
  std::span<const std::uint8_t> s;
  if (PyUnicode_Check(a[0])) {
    Py_ssize_t n = 0;
    const char* p = PyUnicode_AsUTF8AndSize(a[0], &n);
    if (!p) return nullptr;
    s = {reinterpret_cast<const std::uint8_t*>(p), std::size_t(n)};
  } else if (!bytes_of(a[0], s)) {
    PyErr_SetString(PyExc_TypeError, "non-string passed to CreateString");
    return nullptr;
  }
  return number(b.string(s));
}

PyObject* create_byte_vector(Builder& b, PyObject* const* a) {
  std::span<const std::uint8_t> s;
  if (!bytes_of(a[0], s)) {
    PyErr_SetString(PyExc_TypeError, "non-byte vector passed to CreateByteVector");
    return nullptr;
  }
  return number(b.byte_vector(s));
}

/// A NumPy array of numbers, of at most one dimension.
PyObject* create_numpy_vector(Builder& b, PyObject* const* a) {
  struct View {
    Py_buffer v{};
    ~View() { PyBuffer_Release(&v); }
  } view;
  const int array = PyObject_IsInstance(a[0], ndarray);
  if (array < 0) return nullptr;
  if (!array) {
    PyErr_SetString(PyExc_TypeError, "non-numpy-ndarray passed to CreateNumpyVector");
    return nullptr;
  }
  if (PyObject_GetBuffer(a[0], &view.v, PyBUF_STRIDES | PyBUF_FORMAT) != 0) return nullptr;
  const Py_buffer& v = view.v;
  if (v.ndim > 1) {
    PyErr_SetString(PyExc_TypeError, "multidimensional-ndarray passed to CreateNumpyVector");
    return nullptr;
  }
  std::string_view format = v.format ? v.format : "B";
  const bool swapped = !format.empty() && (format[0] == '>' || format[0] == '!');
  if (!format.empty() && std::string_view("@=<>!").find(format[0]) != std::string_view::npos) format.remove_prefix(1);
  if (format.size() != 1 || std::string_view("?bBhHiIlLqQnNefd").find(format[0]) == std::string_view::npos) {
    PyErr_SetString(PyExc_TypeError, "numpy-ndarray holds elements of unsupported datatype");
    return nullptr;
  }
  std::vector<std::uint8_t> copy;
  std::span<const std::uint8_t> data(static_cast<const std::uint8_t*>(v.buf), std::size_t(v.len));
  const std::size_t element = std::size_t(v.itemsize);
  if (swapped || !PyBuffer_IsContiguous(&v, 'C')) {
    copy.resize(std::size_t(v.len));
    if (PyBuffer_ToContiguous(copy.data(), &v, v.len, 'C') != 0) return nullptr;
    if (swapped)
      for (std::size_t i = 0; i < copy.size(); i += element) std::reverse(copy.begin() + std::ptrdiff_t(i), copy.begin() + std::ptrdiff_t(i + element));
    data = copy;
  }
  return number(b.scalar_vector(data, element));
}

/// The field table's row of this name, found as the module is compiled: a schema that renames a field ends the build.
consteval const Row& row(std::string_view name) {
  for (const Row& r : kRows)
    if (name == r.name) return r;
  throw "no such field function";
}
template <class T>
void field(Builder& b, const Row& r, T v) {
  if (!b.forces_defaults() && (std::is_floating_point_v<T> ? double(v) == r.fallback.d : std::int64_t(v) == r.fallback.i)) return;
  b.prepend(v);
  b.slot(r.slot);
}

/// An ExprRef of the node numbers in `a[0]`.
PyObject* expr_ref(Builder& b, PyObject* const* a) {
  std::span<const std::uint8_t> numbers;
  if (!bytes_of(a[0], numbers)) return PyErr_Format(PyExc_TypeError, "ExprRef takes the bytes of uint32 numbers");
  const Builder::Offset outputs = b.scalar_vector(numbers, 4);
  b.start_object(row("ExprRefStart").slot);
  b.prepend_offset(outputs);
  b.slot(row("ExprRefAddOutputs").slot);
  return number(b.end_object());
}

/// A Property whose value is a Constant, written once for equal numbers; None where a value is not a float.
PyObject* constant_property(PyObject* self, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "ConstantProperty takes an id, its values and the union's type");
  if (!PyTuple_Check(a[1])) return none();
  return checked([&]() -> PyObject* {
    const Py_ssize_t count = PyTuple_GET_SIZE(a[1]);
    Constants::key_type key{integer<std::uint16_t>(a[0]), {}};
    key.second.reserve(std::size_t(count));
    for (Py_ssize_t i = 0; i < count; ++i) {
      PyObject* const v = PyTuple_GET_ITEM(a[1], i);
      if (!PyFloat_Check(v)) return none();
      key.second.push_back(std::bit_cast<std::uint64_t>(PyFloat_AS_DOUBLE(v)));
    }
    Constants& written = *reinterpret_cast<PyBuilder*>(self)->constants;
    if (const auto at = written.find(key); at != written.end()) return number(at->second);
    Builder& b = self_of(self);
    const auto values = b.scalar_vector({reinterpret_cast<const std::uint8_t*>(key.second.data()), key.second.size() * 8}, 8);
    b.start_object(row("ConstantStart").slot);
    b.prepend_offset(values);
    b.slot(row("ConstantAddValues").slot);
    const auto constant = b.end_object();
    static_assert(row("PropertyAddId").op == Op::Uint16 && row("PropertyAddValueType").op == Op::Uint8);
    b.start_object(row("PropertyStart").slot);
    field(b, row("PropertyAddId"), key.first);
    field(b, row("PropertyAddValueType"), integer<std::uint8_t>(a[2]));
    b.prepend_offset(constant);
    b.slot(row("PropertyAddValue").slot);
    return number(written.emplace(std::move(key), b.end_object()).first->second);
  });
}

/// PrependUOffsetTRelative of each of a list, the last first.
PyObject* prepend_offsets(Builder& b, PyObject* const* a) {
  if (!PyList_Check(a[0])) return PyErr_Format(PyExc_TypeError, "PrependUOffsetTRelatives takes a list");
  for (Py_ssize_t i = PyList_GET_SIZE(a[0]); i-- > 0;) b.prepend_offset(offset_of(PyList_GET_ITEM(a[0], i)));
  return none();
}

struct Bytes {
  Py_buffer v{};
  explicit Bytes(PyObject* o, int flags = PyBUF_SIMPLE) {
    if (PyObject_GetBuffer(o, &v, flags) != 0) throw Raised{};
  }
  ~Bytes() { PyBuffer_Release(&v); }
  Bytes(const Bytes&) = delete;
};

/// What palladion.expr.Graph.write writes node by node, from the nodes' records and the loops' operands.
PyObject* expr_graph(Builder& b, PyObject* const* a) {
  using palladion::pywire::ExprRecord;
  static constexpr const Row &kStart = row("ExprNodeStart"), &kOp = row("ExprNodeAddOp"), &kType = row("ExprNodeAddType"),
                             &kValue = row("ExprNodeAddValue"), &kIndex = row("ExprNodeAddIndex"), &kArgs = row("ExprNodeAddArgs"),
                             &kResource = row("ExprNodeAddResource"), &kGraph = row("ExprGraphStart"), &kNodes = row("ExprGraphAddNodes");
  static constexpr const Row* kOperands[] = {&row("ExprNodeAddA"), &row("ExprNodeAddB"), &row("ExprNodeAddC")};
  static_assert(kOp.op == Op::Uint16 && kType.op == Op::Uint8 && kValue.op == Op::Float64 && kIndex.op == Op::Uint32 &&
                kOperands[0]->op == Op::Uint32 && kOperands[1]->op == Op::Uint32 && kOperands[2]->op == Op::Uint32);
  const Bytes records(a[0]), operands(a[1]);
  const std::uint8_t* const loops = static_cast<const std::uint8_t*>(operands.v.buf);
  const std::size_t n = std::size_t(records.v.len) / sizeof(ExprRecord), size = std::size_t(operands.v.len);
  std::vector<Builder::Offset> at(n);
  std::size_t used = 0;
  for (std::size_t i = 0; i < n; ++i) {
    ExprRecord r;
    std::memcpy(&r, static_cast<const char*>(records.v.buf) + i * sizeof r, sizeof r);
    Builder::Offset list = 0;
    if (r.extra == ExprRecord::Operands) {
      const std::size_t bytes = std::size_t(r.resource) * 4;
      if (bytes > size - used) throw BuilderError(BuilderError::Kind::Offset, "an expression graph's loops have more operands than were given");
      list = b.scalar_vector({loops + used, bytes}, 4);
      used += bytes;
    }
    b.start_object(kStart.slot);
    field(b, kOp, std::uint16_t(r.op));
    field(b, kType, r.type);
    for (int k = 0; k < 3; ++k) field(b, *kOperands[k], r.operands[k]);
    field(b, kValue, r.value);
    field(b, kIndex, r.index);
    if (r.extra == ExprRecord::Operands) {
      b.prepend_offset(list);
      b.slot(kArgs.slot);
    } else if (r.extra == ExprRecord::Resource) {
      b.prep(4, 4);  // a ResourceRef
      b.prepend(r.resource);
      b.struct_slot(kResource.slot, b.offset());
    }
    at[i] = b.end_object();
  }
  b.start_vector(4, n, 4);
  for (std::size_t i = n; i-- > 0;) b.prepend_offset(at[i]);
  const Builder::Offset nodes = b.end_vector();
  b.start_object(kGraph.slot);
  b.prepend_offset(nodes);
  b.slot(kNodes.slot);
  return number(b.end_object());
}

PyObject* finish(PyObject* self, PyObject* args, PyObject* kw) {
  static const char* names[] = {"rootTable", "file_identifier", nullptr};
  PyObject *root = nullptr, *identifier = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "O|O", const_cast<char**>(names), &root, &identifier)) return nullptr;
  return checked([&]() -> PyObject* {
    std::span<const std::uint8_t> id;
    if (identifier != Py_None && (!bytes_of(identifier, id) || id.size() != 4)) {
      PyErr_SetString(PyExc_TypeError, "a file identifier is 4 bytes");
      return nullptr;
    }
    return number(self_of(self).finish(offset_of(root), id));
  });
}

PyObject* output(Builder& b, PyObject* const*) {
  const std::span<const std::uint8_t> s = b.output();
  // The Python Builder's is a bytearray. Of this `bytes(...)`, which every caller asks for, is no second copy.
  return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(s.data()), Py_ssize_t(s.size()));
}

#define PLD_METHOD(NAME, N, ...) \
  {NAME, as_method<method<N, +[](Builder & b, [[maybe_unused]] PyObject* const* a) -> PyObject* { __VA_ARGS__ }>>(), METH_FASTCALL, nullptr}
#define PLD_PREPEND(NAME, T) {"Prepend" NAME, as_method<method<1, prepend<T>>>(), METH_FASTCALL, nullptr}
PyMethodDef builder_methods[] = {
    PLD_METHOD("ForceDefaults", 1, const int on = PyObject_IsTrue(a[0]); if (on < 0) return nullptr; b.force_defaults(on); return none();),
    PLD_METHOD("Offset", 0, return number(b.offset());),
    PLD_METHOD("Prep", 2, b.prep(size_of(a[0]), size_of(a[1])); return none();),
    PLD_METHOD("Pad", 1, b.pad(size_of(a[0])); return none();),
    PLD_METHOD("StartObject", 1, b.start_object(size_of(a[0])); return none();),
    PLD_METHOD("EndObject", 0, return number(b.end_object());),
    PLD_METHOD("StartVector", 3, return number(b.start_vector(size_of(a[0]), size_of(a[1]), size_of(a[2])));),
    PLD_METHOD("EndVector", 0, return number(b.end_vector());),
    PLD_METHOD("PrependUOffsetTRelative", 1, b.prepend_offset(offset_of(a[0])); return none();),
    PLD_PREPEND("Bool", bool), PLD_PREPEND("Byte", std::uint8_t), PLD_PREPEND("Uint8", std::uint8_t),
    PLD_PREPEND("Uint16", std::uint16_t), PLD_PREPEND("Uint32", std::uint32_t), PLD_PREPEND("Uint64", std::uint64_t),
    PLD_PREPEND("Int8", std::int8_t), PLD_PREPEND("Int16", std::int16_t), PLD_PREPEND("Int32", std::int32_t),
    PLD_PREPEND("Int64", std::int64_t), PLD_PREPEND("Float32", float), PLD_PREPEND("Float64", double),
    {"CreateString", as_method<method<1, create_string>>(), METH_FASTCALL, nullptr},
    {"CreateByteVector", as_method<method<1, create_byte_vector>>(), METH_FASTCALL, nullptr},
    {"CreateNumpyVector", as_method<method<1, create_numpy_vector>>(), METH_FASTCALL, nullptr},
    {"PrependUOffsetTRelatives", as_method<method<1, prepend_offsets>>(), METH_FASTCALL, nullptr},
    {"ConstantProperty", as_method<constant_property>(), METH_FASTCALL, nullptr},
    {"ExprRef", as_method<method<1, expr_ref>>(), METH_FASTCALL, nullptr},
    {"ExprGraph", as_method<method<2, expr_graph>>(), METH_FASTCALL, nullptr},
    {"Finish", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(finish)), METH_VARARGS | METH_KEYWORDS, nullptr},
    {"Output", as_method<method<0, output>>(), METH_FASTCALL, nullptr},
    {nullptr, nullptr, 0, nullptr}};
#undef PLD_METHOD
#undef PLD_PREPEND

PyObject* builder_new(PyTypeObject* type, PyObject* args, PyObject* kw) {
  static const char* names[] = {"initialSize", nullptr};
  Py_ssize_t size = 1024;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "|n", const_cast<char**>(names), &size)) return nullptr;
  PyObject* self = type->tp_alloc(type, 0);
  if (!self) return nullptr;
  PyObject* ok = checked([&]() -> PyObject* {
    reinterpret_cast<PyBuilder*>(self)->constants = new Constants;
    reinterpret_cast<PyBuilder*>(self)->b = new Builder(size < 0 ? Builder::kMaxSize + 1 : std::size_t(size));
    return self;
  });
  if (!ok) Py_DECREF(self);
  return ok;
}

void builder_dealloc(PyObject* self) {
  delete reinterpret_cast<PyBuilder*>(self)->b;
  delete reinterpret_cast<PyBuilder*>(self)->constants;
  Py_TYPE(self)->tp_free(self);
}

PyTypeObject make_builder_type() {
  PyTypeObject t{};
  t.ob_base.ob_base.ob_refcnt = _Py_IMMORTAL_REFCNT;  // as PyVarObject_HEAD_INIT leaves it
  t.tp_name = "_palladion_wire.Builder";
  t.tp_basicsize = sizeof(PyBuilder);
  t.tp_flags = Py_TPFLAGS_DEFAULT;
  t.tp_new = builder_new;
  t.tp_dealloc = builder_dealloc;
  t.tp_methods = builder_methods;
  return t;
}
PyTypeObject make_field_type() {
  PyTypeObject t{};
  t.ob_base.ob_base.ob_refcnt = _Py_IMMORTAL_REFCNT;  // as PyVarObject_HEAD_INIT leaves it
  t.tp_name = "_palladion_wire.Field";
  t.tp_basicsize = sizeof(Field);
  t.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_VECTORCALL | Py_TPFLAGS_DISALLOW_INSTANTIATION;
  t.tp_vectorcall_offset = offsetof(Field, call);
  t.tp_call = PyVectorcall_Call;
  t.tp_dealloc = field_dealloc;
  t.tp_repr = field_repr;
  t.tp_getattro = field_getattr;
  return t;
}
PyTypeObject BuilderType = make_builder_type(), FieldType = make_field_type();

/// All or nothing: every function is looked up and wrapped before any is replaced.
PyObject* install(PyObject*, PyObject* module) {
  PyObject* names = PyModule_Check(module) ? PyModule_GetDict(module) : nullptr;
  if (!names) return PyErr_Format(PyExc_TypeError, "install() takes the schema module");
  PyObject* made = PyDict_New();
  if (!made) return nullptr;
  for (const Row& r : kRows) {
    PyObject* python = PyDict_GetItemString(names, r.name);
    if (!python) {
      Py_DECREF(made);
      return PyErr_Format(PyExc_AttributeError, "the schema module has no %s", r.name);
    }
    if (Py_IS_TYPE(python, &FieldType)) continue;  // installed already
    Field* f = PyObject_New(Field, &FieldType);
    if (!f) {
      Py_DECREF(made);
      return nullptr;
    }
    f->call = field_call;
    f->row = &r;
    f->python = Py_NewRef(python);
    const int failed = PyDict_SetItemString(made, r.name, reinterpret_cast<PyObject*>(f));
    Py_DECREF(f);
    if (failed) {
      Py_DECREF(made);
      return nullptr;
    }
  }
  const int failed = PyDict_Update(names, made);
  Py_DECREF(made);
  return failed ? nullptr : none();
}

/// The numbers of a contiguous array of `T`, by its size and kind; `flags` as PyObject_GetBuffer takes them.
template <class T>
struct Numbers : Bytes {
  Numbers(PyObject* o, char format, int flags = 0) : Bytes(o, PyBUF_ND | PyBUF_C_CONTIGUOUS | PyBUF_FORMAT | flags) {
    std::string_view kind = v.format ? v.format : "";
    if (!kind.empty() && std::string_view("@=<").find(kind[0]) != std::string_view::npos) kind.remove_prefix(1);  // the order here, stated
    if (v.itemsize != sizeof(T) || kind != std::string_view(&format, 1)) {
      PyErr_Format(PyExc_TypeError, "a mesh's numbers are arrays of float64, and its triangles of uint32");
      throw Raised{};  // the base releases the buffer
    }
  }
  std::span<T> all() const { return {static_cast<T*>(v.buf), std::size_t(v.len) / sizeof(T)}; }
};

PyObject* unit_normals(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "unit_normals takes the normals, the positions and the triangles");
  return checked([&]() -> PyObject* {
    const Numbers<double> normals(a[0], 'd', PyBUF_WRITABLE), positions(a[1], 'd');
    const Numbers<std::uint32_t> triangles(a[2], 'I');
    const auto found = palladion::pywire::unit_normals(normals.all(), positions.all(), triangles.all());
    const Py_ssize_t zero = found.zero == palladion::pywire::NormalsFound::kNone ? -1 : Py_ssize_t(found.zero);
    return Py_BuildValue("ndd", zero, found.agree, found.whole);
  });
}

PyObject* smooth_normals(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "smooth_normals takes the positions, the triangles and the angle");
  return checked([&]() -> PyObject* {
    const Numbers<double> positions(a[0], 'd');
    const Numbers<std::uint32_t> triangles(a[1], 'I');
    const double angle = PyFloat_AsDouble(a[2]);
    if (PyErr_Occurred()) return nullptr;
    const auto made = palladion::pywire::smooth_normals(positions.all(), triangles.all(), angle);
    if (!made) return none();
    const auto bytes = [](const auto& v) {
      return PyByteArray_FromStringAndSize(reinterpret_cast<const char*>(v.data()), Py_ssize_t(v.size() * sizeof v[0]));
    };
    return Py_BuildValue("NNNN", bytes(made->positions), bytes(made->triangles), bytes(made->normals), bytes(made->source));
  });
}

PyObject* outline_needed(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 4) return PyErr_Format(PyExc_TypeError, "outline_needed takes the points, the marks, the error and math.hypot");
  return checked([&]() -> PyObject* {
    const Numbers<double> points(a[0], 'd');
    const Numbers<std::uint8_t> keep(a[1], '?', PyBUF_WRITABLE);
    const double error = PyFloat_AsDouble(a[2]);
    if (PyErr_Occurred()) return nullptr;
    palladion::pywire::needed(points.all(), keep.all(), error, [hypot = a[3]](double x, double y) {
      PyObject* made = PyObject_CallFunction(hypot, "dd", x, y);
      const double got = made ? PyFloat_AsDouble(made) : 0;
      Py_XDECREF(made);
      if (PyErr_Occurred()) throw Raised{};
      return got;
    });
    return none();
  });
}

PyObject* outline_ears(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 2) return PyErr_Format(PyExc_TypeError, "outline_ears takes the points and what counts as straight");
  return checked([&]() -> PyObject* {
    const Numbers<double> points(a[0], 'd');
    const double tol = PyFloat_AsDouble(a[1]);
    if (PyErr_Occurred()) return nullptr;
    const auto found = palladion::pywire::ears(points.all(), tol);
    return PyByteArray_FromStringAndSize(reinterpret_cast<const char*>(found.data()), Py_ssize_t(found.size() * sizeof(std::int64_t)));
  });
}

PyObject* outline_crossing(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "outline_crossing takes where the sides begin, where they end and what counts as straight");
  return checked([&]() -> PyObject* {
    const Numbers<double> from(a[0], 'd'), to(a[1], 'd');
    const double tol = PyFloat_AsDouble(a[2]);
    if (PyErr_Occurred()) return nullptr;
    return PyBool_FromLong(palladion::pywire::crossing(from.all(), to.all(), tol));
  });
}

constexpr const char* kBody = "palladion.BodyDepth";

PyObject* body_depth(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 1) return PyErr_Format(PyExc_TypeError, "body_depth takes the triangles, nine numbers each");
  return checked([&]() -> PyObject* {
    const Numbers<double> corners(a[0], 'd');
    const auto all = corners.all();
    std::vector<palladion::eval::BodyDepth::Triangle> triangles(all.size() / 9);
    for (std::size_t k = 0; k < triangles.size() * 9; ++k) triangles[k / 9][k / 3 % 3][k % 3] = all[k];
    auto made = std::make_unique<palladion::eval::BodyDepth>(std::move(triangles));
    PyObject* capsule = PyCapsule_New(made.get(), kBody, [](PyObject* c) {
      delete static_cast<palladion::eval::BodyDepth*>(PyCapsule_GetPointer(c, kBody));
    });
    if (capsule) made.release();
    return capsule;
  });
}

PyObject* depths(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 2) return PyErr_Format(PyExc_TypeError, "depths takes what body_depth made, and the places");
  return checked([&]() -> PyObject* {
    const auto* body = static_cast<const palladion::eval::BodyDepth*>(PyCapsule_GetPointer(a[0], kBody));
    if (!body) return nullptr;
    const Numbers<double> places(a[1], 'd');
    const std::size_t count = places.all().size() / 3;
    PyObject* out = PyByteArray_FromStringAndSize(nullptr, Py_ssize_t(count * sizeof(double)));
    if (!out) return nullptr;
    const std::span<double> to(reinterpret_cast<double*>(PyByteArray_AS_STRING(out)), count);
    Py_BEGIN_ALLOW_THREADS body->at(places.all(), to);
    Py_END_ALLOW_THREADS return out;
  });
}

PyObject* room(std::size_t numbers) { return PyByteArray_FromStringAndSize(nullptr, Py_ssize_t(numbers * sizeof(double))); }
std::span<double> of_room(PyObject* o) { return {reinterpret_cast<double*>(PyByteArray_AS_STRING(o)), std::size_t(PyByteArray_GET_SIZE(o)) / sizeof(double)}; }

PyObject* noise(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 5) return PyErr_Format(PyExc_TypeError, "noise takes the places, the kind, the seed, how many octaves and each one's share");
  return checked([&]() -> PyObject* {
    const Numbers<double> places(a[0], 'd');
    const palladion::eval::NoiseOf of{palladion::eval::NoiseKind(PyLong_AsUnsignedLongMask(a[1])), std::uint32_t(PyLong_AsUnsignedLongMask(a[2])),
                                      std::uint32_t(PyLong_AsUnsignedLongMask(a[3])), PyFloat_AsDouble(a[4])};
    if (PyErr_Occurred()) return nullptr;
    PyObject* out = room(places.all().size() / 3);
    if (!out) return nullptr;
    Py_BEGIN_ALLOW_THREADS palladion::eval::noise(of, places.all(), of_room(out));
    Py_END_ALLOW_THREADS return out;
  });
}

PyObject* tube_at(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "tube_at takes the way's points and radii, the places, and whether the way out too");
  return checked([&]() -> PyObject* {
    const Numbers<double> way(a[0], 'd'), places(a[1], 'd');
    if (way.all().size() < 8 || way.all().size() % 4) return PyErr_Format(PyExc_ValueError, "tube_at: two points or more, each with its radius");
    PyObject *away = room(places.all().size() / 3), *out = room(PyObject_IsTrue(a[2]) == 1 ? places.all().size() : 0);
    if (!away || !out) {
      Py_XDECREF(away), Py_XDECREF(out);
      return nullptr;
    }
    Py_BEGIN_ALLOW_THREADS palladion::eval::tube(way.all(), places.all(), of_room(away), of_room(out));
    Py_END_ALLOW_THREADS return Py_BuildValue("NN", away, out);
  });
}

constexpr const char* kSkin = "palladion.Skin";

PyObject* skin(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "skin takes the points, their normals and the triangles");
  return checked([&]() -> PyObject* {
    const Numbers<double> points(a[0], 'd'), normals(a[1], 'd');
    const Numbers<std::uint32_t> triangles(a[2], 'I');
    if (points.all().size() != normals.all().size() || std::ranges::any_of(triangles.all(), [&](std::uint32_t k) { return 3 * std::size_t(k) + 2 >= points.all().size(); }))
      return PyErr_Format(PyExc_ValueError, "skin: a normal for each point, and triangles of points that there are");
    auto made = std::make_unique<palladion::eval::Skin>(points.all(), normals.all(), triangles.all());
    PyObject* capsule = PyCapsule_New(made.get(), kSkin, [](PyObject* c) { delete static_cast<palladion::eval::Skin*>(PyCapsule_GetPointer(c, kSkin)); });
    if (capsule) made.release();
    return capsule;
  });
}

PyObject* skin_at(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 3) return PyErr_Format(PyExc_TypeError, "skin_at takes what skin made, the places, and whether straight away from it");
  return checked([&]() -> PyObject* {
    const auto* of = static_cast<const palladion::eval::Skin*>(PyCapsule_GetPointer(a[0], kSkin));
    if (!of) return nullptr;
    const Numbers<double> places(a[1], 'd');
    const bool straight = PyObject_IsTrue(a[2]) == 1;
    PyObject *away = room(places.all().size() / 3), *out = room(places.all().size());
    if (!away || !out) {
      Py_XDECREF(away), Py_XDECREF(out);
      return nullptr;
    }
    Py_BEGIN_ALLOW_THREADS of->at(places.all(), straight, of_room(away), of_room(out));
    Py_END_ALLOW_THREADS return Py_BuildValue("NN", away, out);
  });
}

/// Numbers that are worked on: a copy of what came.
PyObject* copied(PyObject* from) {
  const Numbers<double> all(from, 'd');
  return PyByteArray_FromStringAndSize(reinterpret_cast<const char*>(all.all().data()), Py_ssize_t(all.all().size_bytes()));
}
bool of_lattice(PyObject* const* a, std::size_t numbers, palladion::eval::Lattice& on) {
  on = {std::size_t(PyLong_AsUnsignedLongLong(a[0])), std::size_t(PyLong_AsUnsignedLongLong(a[1])), PyFloat_AsDouble(a[2])};
  if (PyErr_Occurred()) return false;
  if (on.across < 4 || on.along < 4 || on.across * on.along != numbers || on.across * on.along > 0x7fffffffu)
    return PyErr_Format(PyExc_ValueError, "a height for each place of the ground, four or more of them each way"), false;
  return true;
}

PyObject* ground_rivers(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 12) return PyErr_Format(PyExc_TypeError, "ground_rivers takes across, along, cell, heights, rise, sunk, steps, time, steepest, bed, hard, seed");
  return checked([&]() -> PyObject* {
    const Numbers<double> rise(a[4], 'd'), sunk(a[5], 'd');
    PyObject *height = copied(a[3]), *area = nullptr;
    palladion::eval::Lattice on;
    const palladion::eval::Rising by{int(PyLong_AsLong(a[6])), PyFloat_AsDouble(a[7]), PyFloat_AsDouble(a[8]), PyFloat_AsDouble(a[9]), PyFloat_AsDouble(a[10]),
                                     std::uint32_t(PyLong_AsUnsignedLongMask(a[11]))};
    if (!height || !of_lattice(a, of_room(height).size(), on) || !(area = room(on.across * on.along)) || rise.all().size() != on.across * on.along ||
        sunk.all().size() != on.across * on.along) {
      Py_XDECREF(height), Py_XDECREF(area);
      return PyErr_Occurred() ? nullptr : PyErr_Format(PyExc_ValueError, "ground_rivers: a number for each place");
    }
    Py_BEGIN_ALLOW_THREADS palladion::eval::rivers(on, by, rise.all(), sunk.all(), of_room(height), of_room(area));
    Py_END_ALLOW_THREADS return Py_BuildValue("NN", height, area);
  });
}

PyObject* ground_rain(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 11) return PyErr_Format(PyExc_TypeError, "ground_rain takes across, along, cell, heights, soil, drops, hops, cuts, lays, holds, seed");
  return checked([&]() -> PyObject* {
    PyObject *height = copied(a[3]), *soil = copied(a[4]);
    palladion::eval::Lattice on;
    const palladion::eval::Rain by{std::size_t(PyLong_AsUnsignedLongLong(a[5])), int(PyLong_AsLong(a[6])), PyFloat_AsDouble(a[7]), PyFloat_AsDouble(a[8]),
                                   PyFloat_AsDouble(a[9]), std::uint32_t(PyLong_AsUnsignedLongMask(a[10]))};
    if (!height || !soil || !of_lattice(a, of_room(height).size(), on) || of_room(soil).size() != of_room(height).size()) {
      Py_XDECREF(height), Py_XDECREF(soil);
      return PyErr_Occurred() ? nullptr : PyErr_Format(PyExc_ValueError, "ground_rain: a number for each place");
    }
    Py_BEGIN_ALLOW_THREADS palladion::eval::rain(on, by, of_room(height), of_room(soil));
    Py_END_ALLOW_THREADS return Py_BuildValue("NN", height, soil);
  });
}

PyObject* ground_slides(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 7) return PyErr_Format(PyExc_TypeError, "ground_slides takes across, along, cell, heights, soil, steepest, times");
  return checked([&]() -> PyObject* {
    const Numbers<double> steepest(a[5], 'd');
    PyObject *height = copied(a[3]), *soil = copied(a[4]);
    palladion::eval::Lattice on;
    const int times = int(PyLong_AsLong(a[6]));
    if (!height || !soil || !of_lattice(a, of_room(height).size(), on) || of_room(soil).size() != of_room(height).size() ||
        steepest.all().size() != of_room(height).size()) {
      Py_XDECREF(height), Py_XDECREF(soil);
      return PyErr_Occurred() ? nullptr : PyErr_Format(PyExc_ValueError, "ground_slides: a number for each place");
    }
    Py_BEGIN_ALLOW_THREADS palladion::eval::slides(on, steepest.all(), times, of_room(height), of_room(soil));
    Py_END_ALLOW_THREADS return Py_BuildValue("NN", height, soil);
  });
}

PyObject* ground_drains(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (n != 4) return PyErr_Format(PyExc_TypeError, "ground_drains takes across, along, cell, heights");
  return checked([&]() -> PyObject* {
    const Numbers<double> height(a[3], 'd');
    palladion::eval::Lattice on;
    if (!of_lattice(a, height.all().size(), on)) return nullptr;
    PyObject* out = room(height.all().size());
    if (!out) return nullptr;
    Py_BEGIN_ALLOW_THREADS palladion::eval::drains(on, height.all(), of_room(out));
    Py_END_ALLOW_THREADS return out;
  });
}

PyMethodDef module_methods[] = {{"install", install, METH_O, nullptr},
                                {"unit_normals", as_method<unit_normals>(), METH_FASTCALL, nullptr},
                                {"smooth_normals", as_method<smooth_normals>(), METH_FASTCALL, nullptr},
                                {"outline_needed", as_method<outline_needed>(), METH_FASTCALL, nullptr},
                                {"outline_ears", as_method<outline_ears>(), METH_FASTCALL, nullptr},
                                {"outline_crossing", as_method<outline_crossing>(), METH_FASTCALL, nullptr},
                                {"body_depth", as_method<body_depth>(), METH_FASTCALL, nullptr},
                                {"depths", as_method<depths>(), METH_FASTCALL, nullptr},
                                {"noise", as_method<noise>(), METH_FASTCALL, nullptr},
                                {"tube_at", as_method<tube_at>(), METH_FASTCALL, nullptr},
                                {"skin", as_method<skin>(), METH_FASTCALL, nullptr},
                                {"skin_at", as_method<skin_at>(), METH_FASTCALL, nullptr},
                                {"ground_rivers", as_method<ground_rivers>(), METH_FASTCALL, nullptr},
                                {"ground_rain", as_method<ground_rain>(), METH_FASTCALL, nullptr},
                                {"ground_slides", as_method<ground_slides>(), METH_FASTCALL, nullptr},
                                {"ground_drains", as_method<ground_drains>(), METH_FASTCALL, nullptr},
                                {nullptr, nullptr, 0, nullptr}};
PyModuleDef definition = {PyModuleDef_HEAD_INIT, "_palladion_wire", nullptr, -1, module_methods, nullptr, nullptr, nullptr, nullptr};

}  // namespace

static PyObject* load() {
  PyObject* python = PyImport_ImportModule("flatbuffers.builder");
  if (!python) return nullptr;
  static constexpr const char* kNames[] = {"IsNestedError", "IsNotNestedError", "OffsetArithmeticError",
                                           "StructIsNotInlineError", "BuilderSizeError", "BuilderNotFinishedError"};
  for (std::size_t i = 0; i < errors.size(); ++i)
    if (!(errors[i] = PyObject_GetAttrString(python, kNames[i]))) {
      Py_DECREF(python);
      return nullptr;
    }
  Py_DECREF(python);
  PyObject* numpy = PyImport_ImportModule("numpy");
  if (!numpy) return nullptr;
  ndarray = PyObject_GetAttrString(numpy, "ndarray");
  Py_DECREF(numpy);
  if (!ndarray) return nullptr;
  if (PyType_Ready(&BuilderType) || PyType_Ready(&FieldType)) return nullptr;
  PyObject* layout = PyLong_FromLong(palladion::pywire::kExprRecords);
  const int failed = layout ? PyDict_SetItemString(BuilderType.tp_dict, "expr_records", layout) : -1;
  Py_XDECREF(layout);
  if (failed) return nullptr;
  PyObject* m = PyModule_Create(&definition);
  if (!m) return nullptr;
  if (PyModule_AddObjectRef(m, "Builder", reinterpret_cast<PyObject*>(&BuilderType)) ||
      PyModule_AddStringConstant(m, "schema_module", kSchemaModule)) {
    Py_DECREF(m);
    return nullptr;
  }
  return m;
}

PyMODINIT_FUNC PyInit__palladion_wire() {
  PyObject* const m = load();
  if (!m) {  // the classes it had taken by then go back
    for (PyObject*& e : errors) Py_CLEAR(e);
    Py_CLEAR(ndarray);
  }
  return m;
}
