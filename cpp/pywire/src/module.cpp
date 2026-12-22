// The compiled writer's Python face: `_palladion_wire`, which python/palladion/ir/builder.py loads from the build.
//
//   Builder(size)          the methods of flatbuffers.Builder the SDK writes a scene with (builder.h has the bytes)
//   install(schema_fb)     replaces the module's one-call field functions by compiled ones; each keeps the function it
//                          replaces and calls it when it is given any other builder (flatbuffers' own)
//   schema_module          SHA-256 of the schema_fb.py the field table was read from
//
// Refusals are the Python Builder's: its exception classes, and its TypeError for a number out of a field's range.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
// Python.h comes first, as its documentation asks.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <new>
#include <string_view>
#include <type_traits>
#include <vector>

#include "palladion/pywire/builder.h"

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

struct PyBuilder {
  PyObject_HEAD
  Builder* b;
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
  return PyByteArray_FromStringAndSize(reinterpret_cast<const char*>(s.data()), Py_ssize_t(s.size()));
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
    reinterpret_cast<PyBuilder*>(self)->b = new Builder(size < 0 ? Builder::kMaxSize + 1 : std::size_t(size));
    return self;
  });
  if (!ok) Py_DECREF(self);
  return ok;
}

void builder_dealloc(PyObject* self) {
  delete reinterpret_cast<PyBuilder*>(self)->b;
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

PyMethodDef module_methods[] = {{"install", install, METH_O, nullptr}, {nullptr, nullptr, 0, nullptr}};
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
