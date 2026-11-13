// The in-memory Store, under the name the tests use.
#pragma once

#include "fake/memory_store.hpp"

namespace huysync::test {
using MemoryStore = backends::fake::MemoryStore;
}  // namespace huysync::test
