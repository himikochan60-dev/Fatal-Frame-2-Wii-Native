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


# pz2/ butuh kode hasil terjemahan game: hanya dipakai kalau generated/ ada
patch("CMakeLists.txt", "add_subdirectory(pz2)",
      'if(NOT ANDROID OR EXISTS "${CMAKE_SOURCE_DIR}/generated")\n  add_subdirectory(pz2)\nendif()')
# kode game: runtime/sched.h tidak boleh menutupi <sched.h>
patch("pz2/CMakeLists.txt", "if(UC_LINUX)\n  target_compile_options(pz2_game",
      "if(UC_LINUX OR ANDROID)\n  target_compile_options(pz2_game")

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

# ---- penerjemah: bisa dibangun di Linux (dipakai workflow) -----------------
T = "tools/translator/main.cpp"
patch(T, "#define WIN32_LEAN_AND_MEAN\n#define NOMINMAX\n#include <windows.h>\n",
      "#ifdef _WIN32\n#define WIN32_LEAN_AND_MEAN\n#define NOMINMAX\n#include <windows.h>\n#else\n#include <unistd.h>\n#endif\n")
patch(T, "std::to_string(GetCurrentProcessId())",
      "std::to_string(\n#ifdef _WIN32\n        GetCurrentProcessId()\n#else\n        getpid()\n#endif\n        )")
patch(T, "    if (!MoveFileExW(temporary.c_str(), published.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {\n",
      "#ifdef _WIN32\n"
      "    if (!MoveFileExW(temporary.c_str(), published.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {\n")
patch(T, "previous generation retained\\n\", GetLastError()); return 1;\n    }\n",
      "previous generation retained\\n\", GetLastError()); return 1;\n    }\n"
      "#else\n"
      "    std::error_code rename_error;\n"
      "    std::filesystem::rename(temporary, published, rename_error);\n"
      "    if (rename_error) { std::fprintf(stderr, \"cannot publish game_sources.cmake\\n\"); return 1; }\n"
      "#endif\n")

# ---- renderer: Vulkan 1.1 --------------------------------------------------
V = "renderer/vulkan_renderer.cpp"
patch(V, "if (version < VK_API_VERSION_1_3) throw", "if (version < VK_API_VERSION_1_1) throw")
patch(V, "application.apiVersion = VK_API_VERSION_1_3;", "application.apiVersion = VK_API_VERSION_1_1;")
patch(V, "if (properties.apiVersion < VK_API_VERSION_1_3) continue;",
      "if (properties.apiVersion < VK_API_VERSION_1_1) continue;")
patch(V, "if (!features13.dynamicRendering || !features13.synchronization2) continue;",
      "/* dynamic rendering dan synchronization2 ditiru oleh vk11_compat */")
patch(V, "device_info.pNext = &features13;",
      "device_info.pNext = present_fences_ ? &retirement : nullptr;")
# GPU tanpa logicOp: gambar tanpa operasi logika daripada crash
patch(V, "    if (blend.mode==2 && !logic_ops_) throw",
      "    if (blend.mode==2 && !logic_ops_) blend.mode=0;\n    if (blend.mode==2 && !logic_ops_) throw")

for path in ("renderer/menu_overlay.cpp", "renderer/prompt_overlay.cpp"):
    patch(path, "info.ApiVersion=VK_API_VERSION_1_3;", "info.ApiVersion=VK_API_VERSION_1_1;")

R = "renderer/CMakeLists.txt"
s = open(R, encoding="utf-8").read().replace("spirv_1_5", "spirv_1_3")
if "vk11_compat" not in s:
    s += """
if(ANDROID)
  target_sources(uc_vulkan PRIVATE ${CMAKE_SOURCE_DIR}/vk11_compat.cpp)
  foreach(t uc_vulkan uc_imgui_vulkan)
    target_compile_options(${t} PRIVATE "SHELL:-include ${CMAKE_SOURCE_DIR}/vk11_compat.h")
  endforeach()
endif()
"""
open(R, "w", encoding="utf-8").write(s)
print("patched:", R)

# ---- tanpa extended dynamic state: satu pipeline per cull/depth -------------
K = "renderer/pipeline_keys.h"
patch(K, "    key[0]&=~(3u<<14);\n    key[68]=(key[68]&17)==17 ? 17u : 0u;\n",
      "#ifndef __ANDROID__\n    key[0]&=~(3u<<14);\n    key[68]=(key[68]&17)==17 ? 17u : 0u;\n#endif\n")
patch(V, "VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, "
         "VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_DEPTH_BIAS};",
      "VK_DYNAMIC_STATE_SCISSOR,\n#ifndef __ANDROID__\n            VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, "
      "VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,\n#endif\n            VK_DYNAMIC_STATE_DEPTH_BIAS};")
