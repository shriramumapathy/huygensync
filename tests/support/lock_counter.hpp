// Counts pthread_mutex_lock calls made by the current thread while armed (the function is interposed
// for the test executable that links lock_counter.cpp). Not available under sanitizers, which intercept
// the same symbol; lock_counter_available() then returns false.
#pragma once

#include <cstddef>

namespace huysync::test {

bool lock_counter_available() noexcept;
void arm_lock_counter() noexcept;
std::size_t disarm_lock_counter() noexcept;

}  // namespace huysync::test
