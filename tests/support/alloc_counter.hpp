// Counts global operator new calls made by the current thread while armed. Linking alloc_counter.cpp into a
// test executable replaces the global allocation functions for that executable only.
#pragma once

#include <cstddef>

namespace huysync::test {

void arm_alloc_counter() noexcept;
std::size_t disarm_alloc_counter() noexcept;  // returns allocations seen while armed

}  // namespace huysync::test
