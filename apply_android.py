#!/usr/bin/env python3
"""Tahap 1: agar mesin (runtime + renderer) bisa dikompilasi untuk Android arm64."""
import sys


def patch(path, old, new):
    s = open(path, encoding="utf-8").read()
    if new in s:
        return
    if s.count(old) != 1:
        sys.exit("ERROR: expected 1 match in %s, found %d for:\n%s" % (path, s.count(old), old))
    open(path, "w", encoding="utf-8").write(s.replace(old, new))
    print("patched:", path)


# pz2/ butuh kode hasil terjemahan game: belum dipakai di tahap ini
patch("CMakeLists.txt", "add_subdirectory(pz2)", "if(NOT ANDROID)\n  add_subdirectory(pz2)\nendif()")

# runtime/sched.h menutupi <sched.h>, sama seperti di Linux
patch("runtime/CMakeLists.txt", "if(UC_LINUX)   # by quote only", "if(UC_LINUX OR ANDROID)   # by quote only")

# intrinsik x86
patch("runtime/compat.h", "#include <x86intrin.h>\n",
      "#if defined(__x86_64__)\n#include <x86intrin.h>\n#endif\n")
patch("runtime/ax_audio.cpp", "#include <xmmintrin.h>\n",
      "#if defined(__x86_64__) || defined(_M_X64)\n#include <xmmintrin.h>\n#endif\n")
patch("runtime/ax_audio.cpp",
      "_mm_prefetch(reinterpret_cast<const char*>(uintptr_t(c.mem)+address),_MM_HINT_T0);",
      "__builtin_prefetch(reinterpret_cast<const char*>(uintptr_t(c.mem)+address));")

# register PC saat crash
patch("runtime/fatal_posix.cpp",
      "    const void* pc = reinterpret_cast<void*>(registers->uc_mcontext.gregs[REG_RIP]);\n",
      "#if defined(__aarch64__)\n"
      "    const void* pc = reinterpret_cast<void*>(registers->uc_mcontext.pc);\n"
      "#else\n"
      "    const void* pc = reinterpret_cast<void*>(registers->uc_mcontext.gregs[REG_RIP]);\n"
      "#endif\n")

# backtrace() baru ada di Android 13: dikosongkan dulu
patch("runtime/crash_report_posix.cpp", "#include <execinfo.h>\n",
      "#ifdef __ANDROID__\n"
      "static inline int backtrace(void**, int) { return 0; }\n"
      "static inline char** backtrace_symbols(void* const*, int) { return nullptr; }\n"
      "static inline void backtrace_symbols_fd(void* const*, int, int) {}\n"
      "#else\n#include <execinfo.h>\n#endif\n")

# bionic tidak punya pthread_setaffinity_np
patch("runtime/sched.cpp", "pthread_setaffinity_np(thread, sizeof set, &set);",
      "\n#ifdef __ANDROID__\n"
      "        sched_setaffinity(pthread_gettid_np(thread), sizeof set, &set);\n"
      "#else\n"
      "        pthread_setaffinity_np(thread, sizeof set, &set);\n"
      "#endif\n")

# bionic tidak punya pthread_timedjoin_np: tunggu tanpa batas waktu
patch("runtime/sched.cpp",
      "        const int result = pthread_timedjoin_np(reinterpret_cast<pthread_t>(handle), nullptr, &limit);\n",
      "#ifdef __ANDROID__\n"
      "        (void)limit;\n"
      "        const int result = pthread_join(reinterpret_cast<pthread_t>(handle), nullptr);\n"
      "#else\n"
      "        const int result = pthread_timedjoin_np(reinterpret_cast<pthread_t>(handle), nullptr, &limit);\n"
      "#endif\n")
