#pragma once

// ============================================================================
// immer-zipper Configuration
// ============================================================================

// ---- Feature flags (default off unless noted) ----

#ifndef ZIPPER_WITH_EXPECTED
#define ZIPPER_WITH_EXPECTED 0
#endif

#ifndef ZIPPER_DEBUG_ASSERTS
#define ZIPPER_DEBUG_ASSERTS 0
#endif

#ifndef ZIPPER_MEMORY_THREADSAFE
// Default to true; projects using unsafe refcount must set this to 0.
#define ZIPPER_MEMORY_THREADSAFE 1
#endif

#ifndef ZIPPER_NO_EXCEPTIONS
#define ZIPPER_NO_EXCEPTIONS 0
#endif

// Optional module flags
#ifndef ZIPPER_WITH_CONCURRENCY
#define ZIPPER_WITH_CONCURRENCY 0
#endif

#ifndef ZIPPER_WITH_SERIALIZATION
#define ZIPPER_WITH_SERIALIZATION 0
#endif

#ifndef ZIPPER_WITH_SNAPSHOTS
#define ZIPPER_WITH_SNAPSHOTS 0
#endif

#ifndef ZIPPER_WITH_TRANSIENTS
#define ZIPPER_WITH_TRANSIENTS 0
#endif

#ifndef ZIPPER_WITH_BRANCHING
#define ZIPPER_WITH_BRANCHING 0
#endif

// Garbage collection support (requires libgc)
#ifndef ZIPPER_USE_GC_MEMORY
#define ZIPPER_USE_GC_MEMORY 0
#endif

// Memory policy configuration
#include <immer/memory_policy.hpp>

#if ZIPPER_USE_GC_MEMORY
// GC memory policy - avoids recursive destruction for deep trees
// Requires: libgc (Boehm garbage collector)
// Benefits: No stack overflow on deep tree destruction
// Tradeoffs: Requires GC library, non-deterministic cleanup
#include <immer/heap/gc_heap.hpp>
#include <immer/refcount/no_refcount_policy.hpp>
using zipper_memory_policy = immer::memory_policy<
    immer::heap_policy<immer::gc_heap>,
    immer::no_refcount_policy,
    immer::default_lock_policy
>;
#elif ZIPPER_MEMORY_THREADSAFE
using zipper_memory_policy = immer::default_memory_policy;
#else
using zipper_memory_policy = immer::memory_policy<
    immer::free_list_heap_policy,
    immer::unsafe_refcount_policy
>;
#endif