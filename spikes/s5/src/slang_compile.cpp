#include "slang_compile.hpp"
#include "slang.h"
#include "slang-com-ptr.h"
#include <chrono>
namespace s5 {
static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static Slang::ComPtr<slang::IGlobalSession> g_global;
static int g_counter = 0;
static bool g_reuse = false;
static Slang::ComPtr<slang::ISession> g_sessions[3];
void slang_reuse_session(bool on) { g_reuse = on; }
std::string slang_compile(const std::string& src, SlangTarget tgt, SlangTiming& t, std::string& err) {
  double t0 = now_ms();
  if (!g_global) {
    if (SLANG_FAILED(slang::createGlobalSession(g_global.writeRef()))) { err = "createGlobalSession failed"; return {}; }
    t.global_session_ms = now_ms() - t0;
  }
  double t1 = now_ms();
  slang::TargetDesc td{};
  td.format = tgt == SlangTarget::SPIRV ? SLANG_SPIRV : tgt == SlangTarget::Metal ? SLANG_METAL : SLANG_WGSL;
  td.profile = g_global->findProfile(tgt == SlangTarget::SPIRV ? "spirv_1_5" : tgt == SlangTarget::Metal ? "metal" : "wgsl");
  slang::SessionDesc sd{}; sd.targets = &td; sd.targetCount = 1;
  Slang::ComPtr<slang::ISession> session;
  if (g_reuse && g_sessions[(int)tgt]) session = g_sessions[(int)tgt];
  else {
    if (SLANG_FAILED(g_global->createSession(sd, session.writeRef()))) { err = "createSession failed"; return {}; }
    if (g_reuse) g_sessions[(int)tgt] = session;
  }
  double t2 = now_ms(); t.session_ms = t2 - t1;
  Slang::ComPtr<slang::IBlob> diag;
  std::string name = "expr" + std::to_string(g_counter++);
  slang::IModule* m = session->loadModuleFromSourceString(name.c_str(), (name + ".slang").c_str(), src.c_str(), diag.writeRef());
  if (!m) { err = diag ? (const char*)diag->getBufferPointer() : "loadModule failed"; return {}; }
  Slang::ComPtr<slang::IEntryPoint> ep;
  if (SLANG_FAILED(m->findEntryPointByName("s5_main", ep.writeRef()))) { err = "no entry point"; return {}; }
  slang::IComponentType* comps[] = {m, ep};
  Slang::ComPtr<slang::IComponentType> composed, linked;
  if (SLANG_FAILED(session->createCompositeComponentType(comps, 2, composed.writeRef(), diag.writeRef()))) { err = "compose failed"; return {}; }
  if (SLANG_FAILED(composed->link(linked.writeRef(), diag.writeRef()))) { err = diag ? (const char*)diag->getBufferPointer() : "link failed"; return {}; }
  Slang::ComPtr<slang::IBlob> code;
  if (SLANG_FAILED(linked->getEntryPointCode(0, 0, code.writeRef(), diag.writeRef())) || !code) {
    err = diag ? (const char*)diag->getBufferPointer() : "codegen failed"; return {}; }
  t.compile_ms = now_ms() - t2;
  return std::string((const char*)code->getBufferPointer(), code->getBufferSize());
}
}
