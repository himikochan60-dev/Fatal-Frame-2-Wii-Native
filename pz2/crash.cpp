// When the game falls: userdata/crashes/crash-<time>.txt says where, with the game's own functions among the names (runtime/crash_report). No screen, no sending.
#include "crash.h"
#include <cstdio>
#include "crash_report.h"
#ifdef _WIN32
#include <windows.h>
#endif
namespace pz2::crash {
#ifdef _WIN32
namespace { LONG WINAPI fell(EXCEPTION_POINTERS* e) {
    char t[120]; const auto& r = *e->ExceptionRecord; std::snprintf(t, sizeof t, "exception %08lX at %p, address %p", r.ExceptionCode, r.ExceptionAddress, reinterpret_cast<void*>(r.NumberParameters > 1 ? r.ExceptionInformation[1] : 0));
    uc::crash_report_write(t, e->ContextRecord); std::fflush(nullptr); return EXCEPTION_CONTINUE_SEARCH; } }
void start(const std::filesystem::path& folder, std::function<std::string()> state) { uc::crash_report_init(folder, std::move(state)); uc::crash_guard_thread(); SetUnhandledExceptionFilter(fell); }
#else
void start(const std::filesystem::path& folder, std::function<std::string()> state) { uc::crash_report_init(folder, std::move(state)); }
#endif
void test() { volatile int* p = nullptr; *p = 1; }
}
