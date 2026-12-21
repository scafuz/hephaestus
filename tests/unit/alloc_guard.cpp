#include "alloc_guard.hpp"

#include <cstdlib>
#include <new>

namespace {

thread_local bool g_active = false;
thread_local std::size_t g_count = 0;

void* allocate(std::size_t size) {
    if (g_active) {
        ++g_count;
    }
    if (void* p = std::malloc(size == 0 ? 1 : size)) { // NOLINT: implementing operator new
        return p;
    }
    throw std::bad_alloc();
}

} // namespace

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void operator delete(void* p) noexcept { std::free(p); }   // NOLINT
void operator delete[](void* p) noexcept { std::free(p); } // NOLINT
void operator delete(void* p, std::size_t) noexcept { std::free(p); }   // NOLINT
void operator delete[](void* p, std::size_t) noexcept { std::free(p); } // NOLINT

namespace hep::test {

AllocationGuard::AllocationGuard() {
    g_count = 0;
    g_active = true;
}

AllocationGuard::~AllocationGuard() { g_active = false; }

std::size_t AllocationGuard::count() const { return g_count; }

} // namespace hep::test
