# Migration Guide

This guide helps you migrate to the latest ImmerZipper with unified facade and removed subscription system.

## Major Changes

### 1. All Features Now Included
- **Before**: Optional modules via `ZIPPER_WITH_*` flags
- **After**: Everything included in unified facade
- **Action**: Remove all module flags from build configuration

### 2. Subscriptions Removed
- **Before**: Built-in subscription system with background threads
- **After**: Version tracking with external reactive libraries (RPP)
- **Action**: Replace subscriptions with version tracking or RPP

### 3. Single Include Path
- **Before**: `#include <zipper/core/zipper.hpp>` and module-specific headers
- **After**: `#include <zipper/zipper.hpp>` includes everything
- **Action**: Update all includes

### 4. Facade API Default
- **Before**: Direct use of `Zipper<T>` class
- **After**: `ImmerZipper<T>` facade with session semantics
- **Action**: Understand shared session behavior

## Migration Scenarios

### From Core Zipper to Facade

**Old Code**:
```cpp
#include <zipper/core/zipper.hpp>

// Create zipper
auto z = zipper::make_zipper(root);

// Navigate and modify
auto modified = z.down(0)
                 .modify_focus(transform)
                 .up();

// z and modified are independent
```

**New Code**:
```cpp
#include <zipper/zipper.hpp>

// Create session
auto session = zipper::ImmerZipper<Node>::from_root(root);

// Navigate and modify (shared state!)
session = session.down(0)
                 .modify_focus(transform)
                 .up();

// For independent state, use fork
auto independent = session.fork_session();
```

### From Subscriptions to Version Tracking

**Old Code (REMOVED)**:
```cpp
// Subscribe to changes
auto subscription = session.subscribe([](const auto& z) {
    processChange(z);
});
// subscription destructor stops worker thread
```

**New Code - Option 1: Polling**:
```cpp
// Manual polling in update loop
uint64_t last_version = session.version();

void update() {
    uint64_t current = session.version();
    if (current != last_version) {
        processChange(session.fork_value());
        last_version = current;
    }
}
```

**New Code - Option 2: Blocking Wait**:
```cpp
// Blocking wait in worker thread
std::thread watcher([session]() mutable {
    uint64_t last = session.version();
    while (running) {
        if (auto z = session.wait_for_change(last, 100ms)) {
            processChange(*z);
            last = session.version();
        }
    }
});
```

**New Code - Option 3: RPP Integration**:
```cpp
#include <rpp/rpp.hpp>

// Create reactive stream
auto version$ = rpp::source::interval(10ms, scheduler)
    | rpp::ops::map([&]() { return session.version(); })
    | rpp::ops::distinct_until_changed();

// Subscribe via RPP
auto sub = version$.subscribe([&](uint64_t) {
    auto state = session.fork_value();
    processChange(state);
});
```

### From Optional Modules to Unified

**Old Code**:
```cpp
// CMakeLists.txt
target_compile_definitions(myapp PRIVATE
    ZIPPER_WITH_CONCURRENCY=1
    ZIPPER_WITH_SNAPSHOTS=1
    ZIPPER_WITH_HISTORY=1
)

// Different headers
#include <zipper/core/zipper.hpp>
#include <zipper/modules/concurrency.hpp>
#include <zipper/modules/snapshots.hpp>

// Manual composition
Zipper<Node> z{root};
ConcurrentZipper<Zipper<Node>> cz{z};
SnapshotManager<Zipper<Node>> snaps;
```

**New Code**:
```cpp
// CMakeLists.txt - no flags needed
target_link_libraries(myapp PRIVATE immer-zipper)

// Single include
#include <zipper/zipper.hpp>

// Everything integrated
auto session = zipper::ImmerZipper<Node>::from_root(root);
auto snap = session.snapshot("checkpoint");
session = session.undo();
// All patterns available
```

### Understanding Session Semantics

**Critical Change**: ImmerZipper is a shared mutable session handle

**Old Assumption (WRONG)**:
```cpp
auto z1 = make_zipper(root);
auto z2 = z1;  // Independent copy
z2 = z2.modify_focus(transform);
// z1 unchanged - TRUE for old Zipper
```

**New Reality**:
```cpp
auto s1 = ImmerZipper<Node>::from_root(root);
auto s2 = s1;  // SHARES state!
s2 = s2.modify_focus(transform);
// s1 ALSO sees the change!

// For independence:
auto s3 = s1.fork_session();  // New session
auto v = s1.fork_value();      // Immutable value
```

## Performance Optimization

### Use Batch Helpers

The new batch helpers provide 3x performance in tight loops:

**Before (Slow)**:
```cpp
for (int i = 0; i < 1000; ++i) {
    session = session.down(0).modify_focus(transform).up();
}
```

**After (3x Faster)**:
```cpp
for (int i = 0; i < 1000; ++i) {
    session = zipper::value_mode(session, [](auto z) {
        return z.down(0).modify_focus(transform).up();
    });
}
```

### Batch Multiple Modifications

**Before (Multiple Rebuilds)**:
```cpp
session = session.modify_focus(transform1);
session = session.modify_focus(transform2);
session = session.modify_focus(transform3);
```

**After (Single Rebuild)**:
```cpp
session = zipper::batch_modify(session,
    [](auto& n) { transform1(n); },
    [](auto& n) { transform2(n); },
    [](auto& n) { transform3(n); }
);
```

## API Changes

### Renamed/Changed Methods

| Old | New | Notes |
|-----|-----|-------|
| `make_zipper(root)` | `ImmerZipper<T>::from_root(root)` | Factory method |
| `zipper.focus()` | `session.focus_value()` | Returns copy, not reference |
| `subscribe(callback)` | Use `version()` tracking | Subscriptions removed |
| `add_listener()` | N/A | Removed |
| `remove_listener()` | N/A | Removed |

### New Methods

| Method | Purpose |
|--------|---------|
| `fork_value()` | Get immutable zipper value |
| `fork_session()` | Create independent session |
| `share()` | Document shared intent |
| `focus_handle()` | Get handle to focus |
| `version()` | Get version number |
| `wait_for_change()` | Block until change |

## Common Pitfalls

### 1. Expecting Value Semantics

**Problem**: Assuming copies are independent
```cpp
auto backup = session;  // NOT a backup!
session = session.modify_focus(risky_op);
// backup is also modified!
```

**Solution**: Use fork for isolation
```cpp
auto backup = session.fork_session();  // Real backup
session = session.modify_focus(risky_op);
// backup unaffected
```

### 2. Missing Batch Opportunities

**Problem**: Not using batch helpers in loops
```cpp
// Slow
for (auto& item : items) {
    session = session.process(item);
}
```

**Solution**: Use value_mode
```cpp
// Fast
session = zipper::value_mode(session, [&](auto z) {
    for (auto& item : items) {
        z = z.process(item);
    }
    return z;
});
```

### 3. Forgetting Thread Safety

**Problem**: Assuming thread-local state
```cpp
// Multiple threads modifying same session
std::thread t1([session]() mutable { session.modify(...); });
std::thread t2([session]() mutable { session.modify(...); });
```

**Solution**: Session operations are thread-safe
```cpp
// Safe - internal synchronization
std::thread t1([session]() mutable { 
    session = session.modify(...); 
});
std::thread t2([session]() mutable { 
    session = session.modify(...); 
});
```

## Build Configuration Changes

### CMakeLists.txt

**Before**:
```cmake
# Multiple targets
target_link_libraries(myapp PRIVATE 
    immer-zipper::core
    immer-zipper::concurrency
    immer-zipper::snapshots
)

# Module flags
target_compile_definitions(myapp PRIVATE
    ZIPPER_WITH_CONCURRENCY=1
    ZIPPER_WITH_SNAPSHOTS=1
)
```

**After**:
```cmake
# Single target
target_link_libraries(myapp PRIVATE immer-zipper)

# No flags needed - everything included
```

## Testing Changes

### Update Test Assertions

**Before**:
```cpp
TEST(ZipperTest, IndependentCopies) {
    auto z1 = make_zipper(root);
    auto z2 = z1;
    z2 = z2.modify_focus(transform);
    EXPECT_NE(z1.focus(), z2.focus());  // Different
}
```

**After**:
```cpp
TEST(ZipperTest, SharedSession) {
    auto s1 = ImmerZipper<Node>::from_root(root);
    auto s2 = s1;  // Shared
    s2 = s2.modify_focus(transform);
    EXPECT_EQ(s1.focus_value(), s2.focus_value());  // Same!
    
    // Test isolation
    auto s3 = s1.fork_session();
    s3 = s3.modify_focus(other_transform);
    EXPECT_NE(s1.focus_value(), s3.focus_value());  // Different
}
```

## Step-by-Step Migration

1. **Update includes**:
   - Replace all includes with `#include <zipper/zipper.hpp>`

2. **Update factory calls**:
   - Replace `make_zipper()` with `ImmerZipper<T>::from_root()`

3. **Handle session semantics**:
   - Add `fork_session()` where independent state needed
   - Add `fork_value()` for pure computations

4. **Replace subscriptions**:
   - Remove all `subscribe()` calls
   - Add version tracking or RPP integration

5. **Remove build flags**:
   - Remove all `ZIPPER_WITH_*` definitions
   - Simplify CMake configuration

6. **Add batch helpers**:
   - Identify tight loops
   - Wrap with `value_mode()`

7. **Test thoroughly**:
   - Verify session sharing behavior
   - Check performance improvements
   - Ensure thread safety

## Support

For questions or issues during migration:
- Check [Facade Usage Guide](facade_usage.md)
- Review [Batch Helpers](batch-helpers.md)
- See [API Reference](api/core/zipper.md)
- Examine [Performance Benchmarks](PERFORMANCE.md)