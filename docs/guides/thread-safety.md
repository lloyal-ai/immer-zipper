# Thread-Safe Zippers with immer::atom

For thread-safe operations, use immer's built-in `immer::atom` utility with the core Zipper type.

## Why immer::atom Instead of ConcurrentZipper

The removed `ConcurrentZipper` module was 400+ lines of code that duplicated what immer::atom provides in a much simpler API. immer::atom is:
- Battle-tested and well-maintained
- Lock-free with automatic retry on contention
- Designed specifically for immutable data structures
- Part of the immer library we're already using

## Basic Pattern

```cpp
#include <immer/atom.hpp>
#include <immer/box.hpp>
#include <zipper/core/zipper.hpp>

using Z = zipper::Zipper<Node>;

// Create thread-safe shared state
immer::atom<immer::box<Z>> shared_zipper{
    immer::box<Z>(Z{initial_tree})
};

// Thread-safe read (three equivalent ways)
auto current1 = shared_zipper.load();           // Explicit load
auto current2 = immer::box<Z>(shared_zipper);   // Implicit conversion
auto current3 = Z(shared_zipper);               // Double conversion

// Thread-safe write
shared_zipper.store(immer::box<Z>(new_zipper));

// Thread-safe update (may retry internally on contention)
shared_zipper.update([](auto current) {
    // WARNING: Must be pure - no side effects!
    // This function may be called multiple times
    return immer::box<Z>(current->down(0).modify_focus(...));
});

// Atomic exchange
auto previous = shared_zipper.exchange(immer::box<Z>(new_zipper));
```

## Critical Rules for update()

From the immer documentation:
> **Warning**: The update function must be a pure function and have no side effects! The function might be evaluated multiple times when multiple threads contend to update the value.

This means:
- ❌ NO logging inside the update function
- ❌ NO incrementing counters
- ❌ NO I/O operations
- ❌ NO modifying external state
- ✅ ONLY pure transformations of the input

## With Version Tracking

```cpp
class VersionedZipper {
    immer::atom<immer::box<Z>> zipper_;
    std::atomic<uint64_t> version_{0};
    
public:
    explicit VersionedZipper(const Z& z) 
        : zipper_{immer::box<Z>(z)} {}
    
    void update(std::function<Z(const Z&)> fn) {
        zipper_.update([&](auto current) {
            // fn must be pure!
            return immer::box<Z>(fn(*current));
        });
        // Version increment is outside update()
        version_.fetch_add(1);
    }
    
    uint64_t version() const { return version_.load(); }
    Z current() const { return *zipper_.load(); }
};
```

## For Single-Writer Pattern (Calibrate)

Since Calibrate uses a single-writer pattern, the concurrency needs are simpler:

```cpp
// CalSession just needs:
class CalSession {
    immer::atom<immer::box<Zipper<Node>>> root_;
    std::atomic<uint64_t> version_{0};
    
    void install(Zipper<Node> new_root) {
        // Simple store - no complex update logic needed
        root_.store(immer::box<Zipper<Node>>(new_root));
        version_.fetch_add(1);
    }
    
    Zipper<Node> current() const {
        return *root_.load();
    }
};
```

## Thread-Safe Memory Policy

By default, immer uses a thread-safe reference counting policy. If you've configured a custom memory policy, ensure it's thread-safe:

```cpp
// Default is thread-safe
using zipper_t = zipper::Zipper<Node>;

// Custom policy must be thread-safe for atom to work correctly
using custom_policy = immer::memory_policy<
    immer::heap_policy<immer::cpp_heap>,
    immer::refcount_policy,  // Must be thread-safe
    immer::spinlock_policy,  // Thread-safe
    immer::no_transience_policy,
    false
>;
```

## Performance Considerations

1. **update() may retry**: Under high contention, the update function may be called multiple times. Keep it lightweight.

2. **Batching**: Instead of many small updates, batch operations:
```cpp
// Bad: Many small updates
for (int i = 0; i < 100; ++i) {
    shared_zipper.update([i](auto z) {
        return immer::box<Z>(z->modify_focus(...));
    });
}

// Good: One batched update
shared_zipper.update([](auto z) {
    auto result = *z;
    for (int i = 0; i < 100; ++i) {
        result = result.modify_focus(...);
    }
    return immer::box<Z>(result);
});
```

3. **Read-heavy workloads**: `load()` is wait-free and very fast

4. **Write-heavy workloads**: Consider if you really need shared mutable state, or if immutable snapshots would work better

## Comparison with Removed ConcurrentZipper

The removed `ConcurrentZipper` module attempted to provide:
- Conflict resolution strategies → Application-specific, doesn't belong in library
- Retry logic → immer::atom handles this internally
- Merge functions → Application-specific concern
- Performance metrics → Application can track if needed
- Batch updates → Can be done at application level

These are all application concerns that shouldn't be in a general-purpose library. Use immer::atom for the concurrency primitive and implement domain-specific logic at the application level.