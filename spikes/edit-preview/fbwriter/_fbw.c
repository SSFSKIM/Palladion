// PRIVATE PROTOTYPE (edit-preview): flatbuffers.Builder's writing half as a C type with the same method
// names and the same bytes, and the generated per-field functions as C callables (Slot). Not for main.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef struct { uint32_t hash, off; uint16_t n; uint16_t *v; } Vt;
typedef struct {
  PyObject_HEAD
  uint8_t *buf; Py_ssize_t cap, head; Py_ssize_t minalign, objectEnd, vecN;
  int nested, force, finished; uint32_t *cur; int ncur, ccur;
  Vt *vts; size_t vcap, vlen; PyObject *shared;
} B;
#define OFF(b) ((b)->cap - (b)->head)
static int grow(B *b, Py_ssize_t need) {
  while (b->head < need) {
    Py_ssize_t n = b->cap ? b->cap * 2 : 1;
    if (n > ((Py_ssize_t)1 << 31)) { PyErr_SetString(PyExc_OverflowError, "flatbuffers: cannot grow buffer beyond 2 gigabytes"); return -1; }
    uint8_t *p = PyMem_Malloc(n); if (!p) { PyErr_NoMemory(); return -1; }
    memcpy(p + n - (b->cap - b->head), b->buf + b->head, b->cap - b->head);
    PyMem_Free(b->buf); b->head += n - b->cap; b->buf = p; b->cap = n;
  }
  return 0;
}
static int prep(B *b, Py_ssize_t size, Py_ssize_t extra) {
  if (size > b->minalign) b->minalign = size;
  Py_ssize_t a = (~(OFF(b) + extra) + 1) & (size - 1);
  if (grow(b, a + size + extra)) return -1;
  b->head -= a; memset(b->buf + b->head, 0, a); return 0;
}
static inline void put(B *b, const void *v, int n) { b->head -= n; memcpy(b->buf + b->head, v, n); }
static int nest(B *b, int want) {
  if (b->nested == want) return 0;
  PyErr_SetString(PyExc_RuntimeError, want ? "flatbuffers: not nested" : "flatbuffers: nested"); return -1;
}
static int uoff(B *b, Py_ssize_t off) {
  if (prep(b, 4, 0)) return -1;
  if (off > OFF(b)) { PyErr_SetString(PyExc_ArithmeticError, "flatbuffers: Offset arithmetic error."); return -1; }
  uint32_t v = (uint32_t)(OFF(b) - off + 4); put(b, &v, 4); return 0;
}
static int startobj(B *b, int n) {
  if (nest(b, 0)) return -1;
  if (n > b->ccur) { b->cur = PyMem_Realloc(b->cur, n * sizeof *b->cur); b->ccur = n; }
  memset(b->cur, 0, n * sizeof *b->cur); b->ncur = n; b->objectEnd = OFF(b); b->nested = 1; return 0;
}
static uint32_t h16(const uint16_t *v, int n) { uint32_t h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ v[i]) * 16777619u; return h ^ (h >> 15); }
static Py_ssize_t endobj(B *b) {
  if (nest(b, 1)) return -1;
  b->nested = 0;
  int32_t z = 0; if (prep(b, 4, 0)) return -1; put(b, &z, 4);
  Py_ssize_t oo = OFF(b); int n = b->ncur; while (n && !b->cur[n - 1]) n--;
  uint16_t v[600]; v[0] = (uint16_t)((n + 2) * 2); v[1] = (uint16_t)(oo - b->objectEnd);
  for (int i = 0; i < n; i++) v[i + 2] = b->cur[i] ? (uint16_t)(oo - b->cur[i]) : 0;
  n += 2; uint32_t h = h16(v, n);
  if (b->vlen * 2 >= b->vcap) {
    size_t c = b->vcap ? b->vcap * 2 : 256; Vt *t = PyMem_Calloc(c, sizeof *t);
    for (size_t i = 0; i < b->vcap; i++) if (b->vts[i].v) { size_t j = b->vts[i].hash & (c - 1); while (t[j].v) j = (j + 1) & (c - 1); t[j] = b->vts[i]; }
    PyMem_Free(b->vts); b->vts = t; b->vcap = c;
  }
  size_t j = h & (b->vcap - 1);
  while (b->vts[j].v && !(b->vts[j].hash == h && b->vts[j].n == n && !memcmp(b->vts[j].v, v, n * 2))) j = (j + 1) & (b->vcap - 1);
  int32_t so;
  if (b->vts[j].v) so = (int32_t)(b->vts[j].off - oo);
  else {
    for (int i = n - 1; i >= 0; i--) { if (prep(b, 2, 0)) return -1; put(b, &v[i], 2); }
    Vt *t = &b->vts[j]; t->v = PyMem_Malloc(n * 2); memcpy(t->v, v, n * 2); t->n = n; t->hash = h; t->off = (uint32_t)OFF(b); b->vlen++;
    so = (int32_t)(OFF(b) - oo);
  }
  memcpy(b->buf + b->cap - oo, &so, 4); return oo;
}
static int startvec(B *b, Py_ssize_t es, Py_ssize_t n, Py_ssize_t al) {
  if (nest(b, 0)) return -1;
  b->nested = 1; b->vecN = n; return prep(b, 4, es * n) || prep(b, al, es * n) ? -1 : 0;
}
static Py_ssize_t endvec(B *b) { if (nest(b, 1)) return -1; b->nested = 0; uint32_t n = (uint32_t)b->vecN; put(b, &n, 4); return OFF(b); }
static Py_ssize_t bytesvec(B *b, const void *p, Py_ssize_t n, int nul) {
  if (nest(b, 0)) return -1;
  b->nested = 1; if (prep(b, 4, n + nul)) return -1;
  if (nul) b->buf[--b->head] = 0;
  b->head -= n; memcpy(b->buf + b->head, p, n); b->vecN = n; return endvec(b);
}
// scalar kinds
enum { BOOL, U8, U16, U32, U64, I8, I16, I32, I64, F32, F64, UOFF, STRUCT, OBJ, END, VEC };
static const int W[] = {1, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};
typedef union { int64_t i; uint64_t u; double d; float f; uint8_t raw[8]; } V;
static int conv(int k, PyObject *o, V *v) {
  if (k == F64 || k == F32) {
    double d = PyFloat_AsDouble(o); if (d == -1 && PyErr_Occurred()) return -1;
    if (k == F64) v->d = d; else { v->f = (float)d; if (isinf(v->f) && !isinf(d)) { PyErr_SetString(PyExc_OverflowError, "float too large to pack with f format"); return -1; } }
    return 0;
  }
  PyObject *n = PyLong_CheckExact(o) ? Py_NewRef(o) : PyNumber_Index(o); if (!n) return -1;
  if (k == U64) { v->u = PyLong_AsUnsignedLongLong(n); Py_DECREF(n); if (PyErr_Occurred()) goto bad; return 0; }
  int64_t i = PyLong_AsLongLong(n); Py_DECREF(n); if (i == -1 && PyErr_Occurred()) goto bad;
  static const int64_t lo[] = {0, 0, 0, 0, 0, -128, -32768, INT32_MIN, INT64_MIN}, hi[] = {1, 255, 65535, UINT32_MAX, 0, 127, 32767, INT32_MAX, INT64_MAX};
  if (i < lo[k] || i > hi[k]) goto bad;
  v->i = i; return 0;
bad: PyErr_Clear(); PyErr_Format(PyExc_TypeError, "bad number %R", o); return -1;
}
static int slot(B *b, int k, int s, PyObject *x, V d) {
  V v; if (conv(k, x, &v)) return -1;
  int same = k == F64 ? v.d == d.d : k == F32 ? v.f == d.f : v.u == d.u;
  if (same && !b->force) return 0;
  if (prep(b, W[k], 0)) return -1; put(b, v.raw, W[k]);
  if (nest(b, 1)) return -1; b->cur[s] = (uint32_t)OFF(b); return 0;
}
static PyObject *ret(int e) { if (e) return NULL; Py_RETURN_NONE; }
static PyObject *off(Py_ssize_t o) { return o < 0 ? NULL : PyLong_FromSsize_t(o); }
#define FN(n) static PyObject *n(B *b, PyObject *const *a, Py_ssize_t c)
#define SZ(i) PyLong_AsSsize_t(a[i])
FN(m_StartObject) { return ret(startobj(b, (int)SZ(0))); }
FN(m_EndObject) { return off(endobj(b)); }
FN(m_StartVector) { return startvec(b, SZ(0), SZ(1), SZ(2)) ? NULL : off(OFF(b)); }
FN(m_EndVector) { return off(endvec(b)); }
FN(m_Prep) { return ret(prep(b, SZ(0), SZ(1))); }
FN(m_Pad) { Py_ssize_t n = SZ(0); if (n > 0) { b->head -= n; memset(b->buf + b->head, 0, n); } Py_RETURN_NONE; }
FN(m_Offset) { return off(OFF(b)); }
FN(m_ForceDefaults) { b->force = PyObject_IsTrue(a[0]); Py_RETURN_NONE; }
FN(m_PrependUOffsetTRelative) { return ret(uoff(b, SZ(0))); }
FN(m_CreateByteVector) { if (!PyBytes_Check(a[0])) return PyErr_Format(PyExc_TypeError, "non-byte vector passed to CreateByteVector"); return off(bytesvec(b, PyBytes_AS_STRING(a[0]), PyBytes_GET_SIZE(a[0]), 0)); }
FN(m_CreateString) {
  if (PyUnicode_Check(a[0])) { Py_ssize_t n; const char *s = PyUnicode_AsUTF8AndSize(a[0], &n); return s ? off(bytesvec(b, s, n, 1)) : NULL; }
  if (PyBytes_Check(a[0])) return off(bytesvec(b, PyBytes_AS_STRING(a[0]), PyBytes_GET_SIZE(a[0]), 1));
  return PyErr_Format(PyExc_TypeError, "non-string passed to CreateString");
}
FN(m_CreateNumpyVector) {
  Py_buffer v; if (PyObject_GetBuffer(a[0], &v, PyBUF_CONTIG_RO)) return NULL;
  Py_ssize_t r = -1;
  if (v.ndim > 1) PyErr_SetString(PyExc_TypeError, "multidimensional-ndarray passed to CreateNumpyVector");
  else if (!startvec(b, v.itemsize, v.len / v.itemsize, v.itemsize)) { b->head -= v.len; memcpy(b->buf + b->head, v.buf, v.len); r = endvec(b); }
  PyBuffer_Release(&v); return off(r);
}
#define PRE(N, K) FN(m_Prepend##N) { V v; if (conv(K, a[0], &v) || prep(b, W[K], 0)) return NULL; put(b, v.raw, W[K]); Py_RETURN_NONE; }
PRE(Bool, BOOL) PRE(Uint8, U8) PRE(Uint16, U16) PRE(Uint32, U32) PRE(Uint64, U64) PRE(Int32, I32) PRE(Int64, I64) PRE(Float32, F32) PRE(Float64, F64)
static PyObject *m_Finish(B *b, PyObject *args, PyObject *kw) {
  static char *k[] = {"rootTable", "file_identifier", NULL}; Py_ssize_t root; const char *id = NULL; Py_ssize_t n = 0;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "n|z#", k, &root, &id, &n)) return NULL;
  if (prep(b, b->minalign, 4 + (id ? 4 : 0))) return NULL;
  if (id) { if (prep(b, 4, 4)) return NULL; put(b, id, 4); }
  if (uoff(b, root)) return NULL;
  b->finished = 1; return off(b->head);
}
FN(m_Output) { if (!b->finished) return PyErr_Format(PyExc_RuntimeError, "flatbuffers: not finished"); return PyByteArray_FromStringAndSize((char *)b->buf + b->head, OFF(b)); }
#define M(n) {#n, (PyCFunction)(void (*)(void))m_##n, METH_FASTCALL, NULL}
static PyMethodDef Bm[] = {M(StartObject), M(EndObject), M(StartVector), M(EndVector), M(Prep), M(Pad), M(Offset), M(ForceDefaults), M(PrependUOffsetTRelative),
  M(CreateByteVector), M(CreateString), M(CreateNumpyVector), M(PrependBool), M(PrependUint8), M(PrependUint16), M(PrependUint32), M(PrependUint64), M(PrependInt32),
  M(PrependInt64), M(PrependFloat32), M(PrependFloat64), M(Output), {"Finish", (PyCFunction)(void (*)(void))m_Finish, METH_VARARGS | METH_KEYWORDS, NULL}, {0}};
static PyObject *B_new(PyTypeObject *t, PyObject *a, PyObject *k) {
  Py_ssize_t n = 1024; if (!PyArg_ParseTuple(a, "|n", &n)) return NULL;
  B *b = (B *)t->tp_alloc(t, 0); b->buf = PyMem_Malloc(n ? n : 1); b->cap = b->head = n; b->minalign = 1; return (PyObject *)b;
}
static void B_del(B *b) { PyMem_Free(b->buf); PyMem_Free(b->cur); for (size_t i = 0; i < b->vcap; i++) PyMem_Free(b->vts[i].v); PyMem_Free(b->vts); Py_TYPE(b)->tp_free(b); }
static PyTypeObject BT = {PyVarObject_HEAD_INIT(NULL, 0).tp_name = "_fbw.Builder", .tp_basicsize = sizeof(B), .tp_flags = Py_TPFLAGS_DEFAULT, .tp_new = B_new, .tp_dealloc = (destructor)B_del, .tp_methods = Bm};
// Fn(kind, slot_or_count, default, align): a generated function
typedef struct { PyObject_HEAD vectorcallfunc vc; int k, s, al; V d; PyObject *py; } Fn;  // py: the generated function, for a Python builder
static PyObject *fn_call(PyObject *self, PyObject *const *a, size_t nf, PyObject *kw) {
  Fn *f = (Fn *)self; B *b = (B *)a[0]; Py_ssize_t n = PyVectorcall_NARGS(nf);
  if (n >= 1 && !Py_IS_TYPE(a[0], &BT) && f->py) return PyObject_Vectorcall(f->py, a, nf, kw);
  if (n < 1 || !Py_IS_TYPE(a[0], &BT) || kw || n < 1 + (f->k != OBJ && f->k != END)) return PyErr_Format(PyExc_TypeError, "a field function takes a _fbw.Builder and a value");
  if (f->k <= F64) return ret(slot(b, f->k, f->s, a[1], f->d));
  switch (f->k) {
    case UOFF: { Py_ssize_t x = SZ(1); if (x == -1 && PyErr_Occurred()) return NULL; if (x || b->force) { if (uoff(b, x) || nest(b, 1)) return NULL; b->cur[f->s] = (uint32_t)OFF(b); } Py_RETURN_NONE; }
    case STRUCT: { Py_ssize_t x = SZ(1); if (x == -1 && PyErr_Occurred()) return NULL; if (x) { if (x != OFF(b)) return PyErr_Format(PyExc_RuntimeError, "flatbuffers: struct not inline"); if (nest(b, 1)) return NULL; b->cur[f->s] = (uint32_t)x; } Py_RETURN_NONE; }
    case OBJ: return ret(startobj(b, f->s));
    case END: return off(endobj(b));
    default: return startvec(b, f->s, SZ(1), f->al) ? NULL : off(OFF(b));
  }
}
static PyObject *Fn_new(PyTypeObject *t, PyObject *a, PyObject *k) {
  int kind, s = 0, al = 0; PyObject *d = NULL, *py = NULL; if (!PyArg_ParseTuple(a, "i|iOiO", &kind, &s, &d, &al, &py)) return NULL;
  Fn *f = (Fn *)t->tp_alloc(t, 0); f->vc = fn_call; f->k = kind; f->s = s; f->al = al; f->d.u = 0; f->py = Py_XNewRef(py);
  if (d && d != Py_None && kind <= F64 && conv(kind, d, &f->d)) { Py_DECREF(f); return NULL; }
  return (PyObject *)f;
}
static PyMemberDef Fm[] = {{"__vectorcalloffset__", T_PYSSIZET, offsetof(Fn, vc), READONLY}, {0}};
static PyTypeObject FT = {PyVarObject_HEAD_INIT(NULL, 0).tp_name = "_fbw.Fn", .tp_basicsize = sizeof(Fn), .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_VECTORCALL, .tp_new = Fn_new, .tp_vectorcall_offset = offsetof(Fn, vc), .tp_call = PyVectorcall_Call, .tp_members = Fm};
typedef struct { const char *name; int k, s, al; V d; } Row;
#include "fields.inc"
// install(schema module): every row over the module's function of that name, which it keeps for Python builders
static PyObject *install(PyObject *m, PyObject *fb) {
  PyObject *d = PyModule_GetDict(fb); int n = (int)(sizeof ROWS / sizeof *ROWS);
  for (int i = 0; i < n; i++) {
    PyObject *py = PyDict_GetItemString(d, ROWS[i].name); if (!py) return PyErr_Format(PyExc_AttributeError, "schema_fb has no %s", ROWS[i].name);
    Fn *f = PyObject_New(Fn, &FT); if (!f) return NULL;
    f->vc = fn_call; f->k = ROWS[i].k; f->s = ROWS[i].s; f->al = ROWS[i].al; f->d = ROWS[i].d; f->py = Py_NewRef(py);
    int e = PyDict_SetItemString(d, ROWS[i].name, (PyObject *)f); Py_DECREF(f); if (e) return NULL;
  }
  return PyLong_FromLong(n);
}
static PyMethodDef F[] = {{"install", install, METH_O, NULL}, {0}};
static struct PyModuleDef mod = {PyModuleDef_HEAD_INIT, "_fbw", NULL, -1, F};
PyMODINIT_FUNC PyInit__fbw(void) {
  if (PyType_Ready(&BT) || PyType_Ready(&FT)) return NULL;
  PyObject *m = PyModule_Create(&mod); PyModule_AddObject(m, "Builder", Py_NewRef(&BT)); PyModule_AddObject(m, "Fn", Py_NewRef(&FT)); return m;
}
