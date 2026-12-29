// Windows gives a freed large block back to the system and hands out fresh zeroed pages the next time; a picture's corners (tens of MB) paid that thirty times a second.
// Blocks of 64 KB and more are kept and handed out again. Only this program's own new / delete; the DLLs have theirs.
#ifdef _WIN32
#include <atomic>
#include <bit>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <windows.h>
namespace {
constexpr size_t kFrom = 64u << 10, kKeep = 384u << 20; constexpr int kClasses = 60;   // four sizes per doubling, up to 1 GB
struct Free { Free* next; size_t size; };
SRWLOCK lock = SRWLOCK_INIT; Free* list[kClasses]; size_t kept = 0;   // plain data: usable before any constructor has run
int floor_class(size_t n) { const int top = std::bit_width(n) - 1; return (top - 16) * 4 + int(n >> (top - 2) & 3); }
size_t class_size(int c) { return size_t(4 + (c & 3)) << (c / 4 + 14); }
int ceil_class(size_t n) { const int c = floor_class(n); return class_size(c) < n ? c + 1 : c; }
void* take(size_t n) {
    if (n < kFrom) return std::malloc(n ? n : 1);
    const int c = ceil_class(n); if (c >= kClasses) return std::malloc(n);
    AcquireSRWLockExclusive(&lock); Free* f = list[c]; if (f) { list[c] = f->next; kept -= f->size; } ReleaseSRWLockExclusive(&lock);
    return f ? f : std::malloc(class_size(c));
}
void give(void* p, size_t n) {
    if (n >= kFrom) {
        const size_t size = _msize(p); const int c = floor_class(size); bool in = false;
        if (c < kClasses) { AcquireSRWLockExclusive(&lock); if (kept + size <= kKeep) { list[c] = new (p) Free{list[c], size}; kept += size; in = true; } ReleaseSRWLockExclusive(&lock); }
        if (in) return;
    }
    std::free(p);
}
}
void* operator new(size_t n) { for (;;) { if (void* p = take(n)) return p; if (auto h = std::get_new_handler()) h(); else throw std::bad_alloc(); } }
void* operator new[](size_t n) { return operator new(n); }
void* operator new(size_t n, const std::nothrow_t&) noexcept { return take(n); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { return take(n); }
void operator delete(void* p, size_t n) noexcept { if (p) give(p, n); }
void operator delete[](void* p, size_t n) noexcept { if (p) give(p, n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
#endif
