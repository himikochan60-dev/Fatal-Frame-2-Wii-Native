// Tests: where one thread spends its time. Stops it a thousand times a second and notes the function it is in (addresses to be looked up in pz2.map).
#pragma once
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <thread>
#include <vector>
namespace pz2 {
inline void profile(double seconds) {
    HANDLE self = nullptr; DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, 0, FALSE, DUPLICATE_SAME_ACCESS);
    std::thread([self, seconds] {
        std::map<uintptr_t, int> leaf, ours; const auto base = uintptr_t(GetModuleHandleW(nullptr)); const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew); const uintptr_t end = base + nt->OptionalHeader.SizeOfImage; int n = 0;
        static uintptr_t stack[64];
        for (const DWORD64 until = GetTickCount64() + DWORD64(seconds * 1000); GetTickCount64() < until; Sleep(1)) {
            if (SuspendThread(self) == DWORD(-1)) break; CONTEXT c; c.ContextFlags = CONTEXT_FULL; size_t depth = 0;
            if (GetThreadContext(self, &c)) while (c.Rip && depth < 24) { stack[depth++] = c.Rip; DWORD64 image = 0; auto* f = RtlLookupFunctionEntry(c.Rip, &image, nullptr); if (!f) { if (depth > 1) break; c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8; continue; } void* h = nullptr; DWORD64 e = 0; RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, f, &c, &h, &e, nullptr); }
            ResumeThread(self); ++n; const auto start = [&](uintptr_t at) { DWORD64 image = 0; auto* f = RtlLookupFunctionEntry(at, &image, nullptr); return f ? uintptr_t(image + f->BeginAddress) : at; };
            if (depth) { const auto s = start(stack[0]); ++leaf[s]; for (size_t i = 0; i < depth; ++i) if (stack[i] >= base && stack[i] < end) { ++ours[start(stack[i]) - base]; break; } }
        }
        const auto show = [&](const char* name, const std::map<uintptr_t, int>& m, bool module) { std::vector<std::pair<int, uintptr_t>> v; for (auto& [a, k] : m) v.push_back({k, a}); std::sort(v.rbegin(), v.rend());
            for (size_t i = 0; i < v.size() && i < 40; ++i) { char file[MAX_PATH] = "pz2"; uintptr_t off = v[i].second; if (module) { HMODULE h = nullptr; if (GetModuleHandleExA(6, reinterpret_cast<const char*>(off), &h) && h) { GetModuleFileNameA(h, file, MAX_PATH); off -= uintptr_t(h); } } const char* s = strrchr(file, '\\'); std::fprintf(stderr, "[profile] %s %5.1f%% %s+%llX\n", name, 100. * v[i].first / n, s ? s + 1 : file, (unsigned long long)off); } };
        show("in", leaf, true); show("under", ours, false); CloseHandle(self);
    }).detach();
}
}
#else
namespace pz2 { inline void profile(double) {} }
#endif
