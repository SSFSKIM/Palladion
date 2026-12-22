// PRIVATE PROTOTYPE (edit-preview): Expr.__new__ in C over the Python class's own slots. The intern table holds its nodes
// for the life of the process, which is one build. Not for main.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include <descrobject.h>
#include <stdint.h>
#include <string.h>
static PyTypeObject *T; enum { OP, TYPE, ARGS, VALUE, INDEX, OWNER, HT, HR, HP, HL, NS };
static const char *NAMES[] = {"op", "type", "args", "value", "index", "owner", "has_time", "has_runtime_input", "has_param", "has_loop"};
static Py_ssize_t O[NS]; static long oTime, oRead, oRI, oParam, oLI, oLS, oLoop;
#define S(e, k) (*(PyObject **)((char *)(e) + O[k]))
typedef struct { uint64_t h; PyObject *e; long op, ty, ix; uint64_t bits; } Ent;
static Ent *tab; static size_t cap, len; static PyObject *adopt;
static inline uint64_t mix(uint64_t h, uint64_t v) { h ^= v; h *= 0x9E3779B97F4A7C15ull; return h ^ (h >> 29); }
static PyObject *make(PyObject *m, PyObject *const *a, Py_ssize_t n, PyObject *kw) {
  PyObject *v[7] = {0};  // cls op type args value index owner
  static const char *K[] = {"cls", "op", "type_", "args", "value", "index", "owner"};
  for (Py_ssize_t i = 0; i < n; i++) v[i] = a[i];
  if (kw) for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(kw); i++) { int k = 0; while (k < 7 && PyUnicode_CompareWithASCIIString(PyTuple_GET_ITEM(kw, i), K[k])) k++; if (k == 7) return PyErr_Format(PyExc_TypeError, "bad keyword"); v[k] = a[n + i]; }
  long op = PyLong_AsLong(v[1]), ty = PyLong_AsLong(v[2]), ix = v[5] ? PyLong_AsLong(v[5]) : 0; double d = v[4] ? PyFloat_AsDouble(v[4]) : 0.0;
  if (PyErr_Occurred()) return NULL;
  PyObject *args = v[3] ? PySequence_Tuple(v[3]) : PyTuple_New(0); if (!args) return NULL;
  PyObject *ow = v[6] ? v[6] : Py_None; int byid = op == oRI || op == oLI || op == oLS;
  uint64_t bits; memcpy(&bits, &d, 8);
  uint64_t h = mix(mix(mix(op * 64 + ty, ix), bits), 7); Py_ssize_t na = PyTuple_GET_SIZE(args);
  for (Py_ssize_t i = 0; i < na; i++) h = mix(h, (uint64_t)(uintptr_t)PyTuple_GET_ITEM(args, i));
  if (ow != Py_None) { Py_hash_t oh = byid ? (Py_hash_t)(uintptr_t)ow : PyObject_Hash(ow); if (oh == -1 && PyErr_Occurred()) { Py_DECREF(args); return NULL; } h = mix(h, (uint64_t)oh); }
  if (!h) h = 1;
  if (len * 2 >= cap) { size_t c = cap ? cap * 2 : 4096; Ent *t = PyMem_Calloc(c, sizeof *t); for (size_t i = 0; i < cap; i++) if (tab[i].e) { size_t j = tab[i].h & (c - 1); while (t[j].e) j = (j + 1) & (c - 1); t[j] = tab[i]; } PyMem_Free(tab); tab = t; cap = c; }
  size_t j = h & (cap - 1);
  for (; tab[j].e; j = (j + 1) & (cap - 1)) {
    Ent *t = &tab[j]; if (t->h != h || t->op != op || t->ty != ty || t->ix != ix || t->bits != bits) continue;
    PyObject *ta = S(t->e, ARGS), *to = S(t->e, OWNER); if (PyTuple_GET_SIZE(ta) != na) continue;
    Py_ssize_t i = 0; while (i < na && PyTuple_GET_ITEM(ta, i) == PyTuple_GET_ITEM(args, i)) i++; if (i < na) continue;
    if (to != ow) { if (byid) continue; int q = PyObject_RichCompareBool(to, ow, Py_EQ); if (q < 0) { Py_DECREF(args); return NULL; } if (!q) continue; }
    Py_DECREF(args); return Py_NewRef(t->e);
  }
  if (adopt) { Py_DECREF(args); tab[j] = (Ent){h, Py_NewRef(adopt), op, ty, ix, bits}; len++; return Py_NewRef(adopt); }
  PyObject *e = T->tp_alloc(T, 0); if (!e) return NULL;
  int f[4] = {op == oTime || op == oRead, op == oRI, op == oParam, op == oLI || op == oLS}; int body = op == oLI || op == oLS ? 0 : op == oLoop ? (int)(na / 2) : (int)na;
  for (Py_ssize_t i = 0; i < na; i++) { PyObject *x = PyTuple_GET_ITEM(args, i); for (int k = 0; k < 4; k++) if (!f[k] && (k < 3 || i < body)) f[k] = S(x, HT + k) == Py_True; }
  S(e, OP) = Py_NewRef(v[1]); S(e, TYPE) = Py_NewRef(v[2]); S(e, ARGS) = args; S(e, VALUE) = v[4] && PyFloat_CheckExact(v[4]) ? Py_NewRef(v[4]) : PyFloat_FromDouble(d);
  S(e, INDEX) = v[5] ? Py_NewRef(v[5]) : PyLong_FromLong(0); S(e, OWNER) = Py_NewRef(ow);
  for (int k = 0; k < 4; k++) S(e, HT + k) = PyBool_FromLong(f[k]);
  tab[j] = (Ent){h, Py_NewRef(e), op, ty, ix, bits}; len++; return e;
}
static PyObject *setup(PyObject *m, PyObject *a) {
  PyObject *t; if (!PyArg_ParseTuple(a, "Olllllll", &t, &oTime, &oRead, &oRI, &oParam, &oLI, &oLS, &oLoop)) return NULL;
  T = (PyTypeObject *)Py_NewRef(t);
  for (int i = 0; i < NS; i++) { PyObject *d = PyObject_GetAttrString(t, NAMES[i]); if (!d || !Py_IS_TYPE(d, &PyMemberDescr_Type)) return PyErr_Format(PyExc_TypeError, "no slot %s", NAMES[i]); O[i] = ((PyMemberDescrObject *)d)->d_member->offset; }
  Py_RETURN_NONE;
}
static PyObject *enter(PyObject *m, PyObject *e) {
  PyObject *a[7] = {(PyObject *)T, S(e, OP), S(e, TYPE), S(e, ARGS), S(e, VALUE), S(e, INDEX), S(e, OWNER)};
  adopt = e; PyObject *r = make(m, a, 7, NULL); adopt = NULL; return r;
}
static PyMethodDef F[] = {{"enter", enter, METH_O, NULL}, {"make", (PyCFunction)(void (*)(void))make, METH_FASTCALL | METH_KEYWORDS, NULL}, {"setup", setup, METH_VARARGS, NULL}, {0}};
static struct PyModuleDef mod = {PyModuleDef_HEAD_INIT, "_exprc", NULL, -1, F};
PyMODINIT_FUNC PyInit__exprc(void) { return PyModule_Create(&mod); }
