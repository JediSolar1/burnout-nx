// burnout-nx (2026-11-24): a diagnostic for the Windows build only. When the process dies of an exception nobody
// handled, the call stack of the faulting thread goes to burnout_crash_stack.txt next to the executable, as addresses
// relative to the image (for `llvm-symbolizer --obj=renut.exe --relative-address`). Windows' own record of a crash
// (the Application event log) names one address only, which for a corrupted heap or a bad copy is the victim, not the
// cause. Nothing here runs unless the process is already crashing; the exception goes on to Windows as before.
#if defined(_WIN32)

#include <windows.h>

#include <cstdio>

namespace {

LONG WINAPI BurnoutCrashStack(EXCEPTION_POINTERS *info) {
  static LONG entered = 0;
  if (InterlockedExchange(&entered, 1))
    return EXCEPTION_CONTINUE_SEARCH;
  FILE *out = std::fopen("burnout_crash_stack.txt", "w");
  if (!out)
    return EXCEPTION_CONTINUE_SEARCH;
  const DWORD64 image = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
  const EXCEPTION_RECORD *record = info->ExceptionRecord;
  std::fprintf(out, "exception %08lX at %llX (image %llX) thread %lu\n", record->ExceptionCode,
               static_cast<unsigned long long>(reinterpret_cast<DWORD64>(record->ExceptionAddress)),
               static_cast<unsigned long long>(image), GetCurrentThreadId());
  if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2) {
    std::fprintf(out, "access %s address %llX\n", record->ExceptionInformation[0] ? "write" : "read",
                 static_cast<unsigned long long>(record->ExceptionInformation[1]));
  }
  CONTEXT context = *info->ContextRecord;
  std::fprintf(out, "rax %llX rcx %llX rdx %llX r8 %llX r9 %llX rsi %llX rdi %llX\n",
               static_cast<unsigned long long>(context.Rax), static_cast<unsigned long long>(context.Rcx),
               static_cast<unsigned long long>(context.Rdx), static_cast<unsigned long long>(context.R8),
               static_cast<unsigned long long>(context.R9), static_cast<unsigned long long>(context.Rsi),
               static_cast<unsigned long long>(context.Rdi));
  for (int frame = 0; frame < 64 && context.Rip; ++frame) {
    DWORD64 base = 0;
    const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
    if (base == image)
      std::fprintf(out, "frame %d renut+0x%llX\n", frame, static_cast<unsigned long long>(context.Rip - image));
    else
      std::fprintf(out, "frame %d other %llX (module base %llX)\n", frame, static_cast<unsigned long long>(context.Rip),
                   static_cast<unsigned long long>(base));
    if (!function) {
      // A leaf: the return address is at the stack pointer.
      context.Rip = *reinterpret_cast<DWORD64 *>(context.Rsp);
      context.Rsp += 8;
      continue;
    }
    void *handler_data = nullptr;
    DWORD64 establisher = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler_data, &establisher, nullptr);
  }
  std::fclose(out);
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

namespace banjo {
void BurnoutCrashStackInstall() {
  SetUnhandledExceptionFilter(BurnoutCrashStack);
}
}  // namespace banjo

#else

namespace banjo {
void BurnoutCrashStackInstall() {}
}  // namespace banjo

#endif
