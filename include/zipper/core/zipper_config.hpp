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

// ALL PATTERNS ARE ALWAYS ENABLED!
// No more optional modules - everything is core functionality.
#define ZIPPER_WITH_CONCURRENCY 1
#define ZIPPER_WITH_SERIALIZATION 1
#define ZIPPER_WITH_SNAPSHOTS 1
#define ZIPPER_WITH_TRANSIENTS 1
#define ZIPPER_WITH_BRANCHING 1

// We always use cereal for serialization
#define ZIPPER_WITH_CEREAL 1

// Garbage collection support (requires libgc)
#ifndef ZIPPER_USE_GC_MEMORY
#define ZIPPER_USE_GC_MEMORY 0
#endif

// Configuration options (can be set via CMake)
#ifndef IMZ_INLINE_PATH_CAP
#define IMZ_INLINE_PATH_CAP 64  // Default inline capacity for path storage
#endif

// Allocation tracking for tests and benchmarks
#ifdef IMZ_TRACK_ALLOCS

#include <atomic>
#include <cstddef>
#include <memory>
#include <type_traits>

namespace zipper::detail {
    // Global allocation counters (thread-safe)
    inline std::atomic<std::size_t> alloc_count{0};
    inline std::atomic<std::size_t> alloc_bytes{0};
    
    // Increment allocation counters
    inline void alloc_inc(std::size_t bytes) noexcept {
        alloc_count.fetch_add(1, std::memory_order_relaxed);
        alloc_bytes.fetch_add(bytes, std::memory_order_relaxed);
    }
    
    // Decrement allocation counters
    inline void alloc_dec(std::size_t bytes) noexcept {
        alloc_count.fetch_sub(1, std::memory_order_relaxed);
        alloc_bytes.fetch_sub(bytes, std::memory_order_relaxed);
    }
    
    // Reset counters (useful for tests)
    inline void alloc_reset() noexcept {
        alloc_count.store(0, std::memory_order_relaxed);
        alloc_bytes.store(0, std::memory_order_relaxed);
    }
    
    // Get current counts
    inline std::size_t get_alloc_count() noexcept {
        return alloc_count.load(std::memory_order_relaxed);
    }
    
    inline std::size_t get_alloc_bytes() noexcept {
        return alloc_bytes.load(std::memory_order_relaxed);
    }
    
    // RAII guard for measuring allocations in a scope
    struct alloc_guard {
        std::size_t count_before;
        std::size_t bytes_before;
        
        alloc_guard() noexcept
            : count_before(get_alloc_count())
            , bytes_before(get_alloc_bytes()) {}
        
        std::size_t count_delta() const noexcept {
            return get_alloc_count() - count_before;
        }
        
        std::size_t bytes_delta() const noexcept {
            return get_alloc_bytes() - bytes_before;
        }
        
        void reset() noexcept {
            count_before = get_alloc_count();
            bytes_before = get_alloc_bytes();
        }
    };
}

namespace zipper {

// Tracking allocator for use with containers
template<typename T>
class tracking_allocator {
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;
    using is_always_equal = std::true_type;
    
    tracking_allocator() noexcept = default;
    
    template<typename U>
    tracking_allocator(const tracking_allocator<U>&) noexcept {}
    
    [[nodiscard]] T* allocate(std::size_t n) {
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        
        std::size_t bytes = n * sizeof(T);
        detail::alloc_inc(bytes);
        
        if (auto p = static_cast<T*>(::operator new(bytes))) {
            return p;
        }
        throw std::bad_alloc();
    }
    
    void deallocate(T* p, std::size_t n) noexcept {
        detail::alloc_dec(n * sizeof(T));
        ::operator delete(p);
    }
    
    template<typename U>
    struct rebind {
        using other = tracking_allocator<U>;
    };
    
    friend bool operator==(const tracking_allocator&, const tracking_allocator&) noexcept {
        return true;
    }
    
    friend bool operator!=(const tracking_allocator&, const tracking_allocator&) noexcept {
        return false;
    }
};

} // namespace zipper

#else // !IMZ_TRACK_ALLOCS

#include <cstddef>

namespace zipper::detail {
    inline void alloc_reset() noexcept {}
    inline std::size_t get_alloc_count() noexcept { return 0; }
    inline std::size_t get_alloc_bytes() noexcept { return 0; }
}

#endif // IMZ_TRACK_ALLOCS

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