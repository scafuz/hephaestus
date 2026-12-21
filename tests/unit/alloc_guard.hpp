#pragma once

// Counts heap allocations made on the current thread while a guard is alive.
// The test binary replaces global operator new to implement it: used to prove
// that Engine::process() never allocates (spec §3.3, §8.1 "no allocazioni").

#include <cstddef>

namespace hep::test {

class AllocationGuard {
public:
    AllocationGuard();
    ~AllocationGuard();
    AllocationGuard(const AllocationGuard&) = delete;
    AllocationGuard& operator=(const AllocationGuard&) = delete;

    std::size_t count() const;
};

} // namespace hep::test
