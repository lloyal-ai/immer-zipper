# Configuration Guide

This guide covers all configuration options for immer-zipper, including build flags, memory policies, and customization points.

## Build Configuration Flags

### Core Module (Always Enabled)

```cpp
#define ZIPPER_CORE  // Automatically defined
```

Provides:
- Basic zipper navigation (`up()`, `down()`, `left()`, `right()`)
- Tree modifications with auto-commit
- Structural sharing
- `History<T>` for undo/redo

### Optional Modules

Enable modules based on your needs:

```cpp
// Thread-safe operations
#define ZIPPER_WITH_CONCURRENCY     // ConcurrentZipper class

// Serialization support
#define ZIPPER_WITH_SERIALIZATION   // PersistentZipper (requires cereal)

// Differential snapshots
#define ZIPPER_WITH_SNAPSHOTS        // SnapshotManager class

// Batch operations
#define ZIPPER_WITH_TRANSIENTS       // TransientZipper for performance

// Branching/merging
#define ZIPPER_WITH_BRANCHING        // BranchingZipper for exploration
```

### Feature Flags

```cpp
// Error handling
#define ZIPPER_WITH_EXPECTED         // Use std::expected<T,E> for errors
#define ZIPPER_DEBUG_ASSERTS         // Enable debug-mode assertions
#define ZIPPER_NO_EXCEPTIONS         // Replace exceptions with asserts

// Memory management
#define ZIPPER_USE_GC_MEMORY         // Use garbage collection (for deep trees)
#define ZIPPER_MEMORY_THREADSAFE 1   // Thread-safe reference counting (default)

// Performance
#define ZIPPER_SINGLE_THREADED       // Optimize for single-thread use
```

## CMake Configuration

### Basic Setup

```cmake
# Fetch immer-zipper
include(FetchContent)
FetchContent_Declare(
    immer-zipper
    GIT_REPOSITORY https://github.com/lloyal-ai/immer-zipper.git
    GIT_TAG main
)
FetchContent_MakeAvailable(immer-zipper)

# Link core functionality
target_link_libraries(your_app PRIVATE immer-zipper::core)
```

### Enabling Optional Modules

```cmake
# Link specific modules
target_link_libraries(your_app PRIVATE
    immer-zipper::core
    immer-zipper::concurrency    # Thread-safe operations
    immer-zipper::serialization  # Save/load support
    immer-zipper::snapshots      # Differential snapshots
    immer-zipper::transients     # Batch operations
    immer-zipper::branching      # Branching exploration
)

# Or enable via compile definitions
target_compile_definitions(your_app PRIVATE
    ZIPPER_WITH_CONCURRENCY=1
    ZIPPER_WITH_SERIALIZATION=1
    ZIPPER_WITH_SNAPSHOTS=1
    ZIPPER_WITH_TRANSIENTS=1
    ZIPPER_WITH_BRANCHING=1
)
```

### Build Options

```cmake
# Configure build options
option(ZIPPER_BUILD_TESTS "Build test suite" OFF)
option(ZIPPER_BUILD_EXAMPLES "Build examples" OFF)
option(ZIPPER_BUILD_BENCHMARKS "Build benchmarks" OFF)
option(ZIPPER_USE_GC_MEMORY "Use GC for deep trees" OFF)

# Example build command
cmake .. -DCMAKE_BUILD_TYPE=Release \
         -DZIPPER_BUILD_TESTS=ON \
         -DZIPPER_BUILD_BENCHMARKS=ON \
         -DZIPPER_WITH_CONCURRENCY=ON
```

## Memory Policy Configuration

### Default (Thread-Safe)

```cpp
// Automatically used - safe for multi-threaded access
using zipper_memory_policy = immer::default_memory_policy;
#define ZIPPER_MEMORY_THREADSAFE true
```

### Single-Threaded Optimization

```cpp
// Faster for single-threaded applications
using zipper_memory_policy = immer::memory_policy<
    immer::free_list_heap_policy,
    immer::unsafe_refcount_policy,  // Not thread-safe!
    immer::no_lock_policy
>;
#define ZIPPER_MEMORY_THREADSAFE false
```

### Garbage Collection (Deep Trees)

```cpp
// For trees deeper than 50,000 levels
#define ZIPPER_USE_GC_MEMORY 1

// This configures:
using zipper_memory_policy = immer::memory_policy<
    immer::heap_policy<immer::gc_heap>,
    immer::no_refcount_policy,
    immer::default_lock_policy
>;

// Requires: libgc (Boehm GC)
// Install: brew install bdw-gc (macOS)
//          apt-get install libgc-dev (Ubuntu)
```

### Custom Memory Policy

```cpp
// Define your own policy
using my_memory_policy = immer::memory_policy<
    immer::heap_policy<my_allocator>,
    immer::refcount_policy,
    immer::spinlock_policy
>;

// Use in node types
using my_vector = immer::vector<int, my_memory_policy>;
```

## Error Handling Configuration

### Option 1: Silent No-Op (Default)

```cpp
// No configuration needed
auto z = zipper.down(999);  // Returns unchanged if out of bounds
```

### Option 2: Debug Assertions

```cpp
#define ZIPPER_DEBUG_ASSERTS

auto z = zipper.down(999);  // assert(idx < children.size()) in debug
```

### Option 3: Expected Return Type (C++23)

```cpp
#define ZIPPER_WITH_EXPECTED
#include <expected>  // or tl::expected for C++17

auto result = zipper.down(999);
if (!result) {
    // Handle error
    auto error = result.error();
}
```

### Option 4: No Exceptions

```cpp
#define ZIPPER_NO_EXCEPTIONS

// Replaces all throw statements with asserts
// Useful for embedded systems or exception-free codebases
```

## Header Requirements

### Minimal Core Headers

```cpp
// Required for basic functionality
#include <zipper/core/zipper.hpp>
#include <zipper/core/concepts.hpp>
#include <zipper/core/traits.hpp>
```

### Module-Specific Headers

```cpp
// History/undo-redo
#include <zipper/core/history.hpp>

// Optional modules (when enabled)
#ifdef ZIPPER_WITH_CONCURRENCY
#include <zipper/modules/concurrency.hpp>
#endif

#ifdef ZIPPER_WITH_SERIALIZATION
#include <zipper/modules/serialization.hpp>
#endif

#ifdef ZIPPER_WITH_SNAPSHOTS
#include <zipper/modules/snapshots.hpp>
#endif

#ifdef ZIPPER_WITH_TRANSIENTS
#include <zipper/modules/transients.hpp>
#endif

#ifdef ZIPPER_WITH_BRANCHING
#include <zipper/modules/branching.hpp>
#endif
```

### Required immer Headers

```cpp
// Core immer types (automatically included)
#include <immer/vector.hpp>
#include <immer/box.hpp>
#include <immer/map.hpp>

// For concurrent module
#include <immer/atom.hpp>

// For transient module
#include <immer/vector_transient.hpp>
```

### External Dependencies

```cpp
// For serialization module
#ifdef ZIPPER_WITH_SERIALIZATION
#include <cereal/archives/binary.hpp>
#include <cereal/archives/json.hpp>
#include <cereal/types/vector.hpp>
#include <cereal/types/unordered_map.hpp>
#endif

// For GC memory
#ifdef ZIPPER_USE_GC_MEMORY
#include <gc/gc.h>
#endif
```

## Customization Points

### NodeModel Specialization

```cpp
// Required for your node types
template<>
struct zipper::NodeModel<MyNode> {
    // Value semantics
    using handle = MyNode;
    
    // Or handle semantics (recommended)
    using handle = immer::box<MyNode>;
    
    using children_type = immer::vector<handle>;
    
    static handle make(MyNode node) {
        return immer::box<MyNode>(std::move(node));
    }
};
```

### NodeTraits Specialization

```cpp
template<>
struct zipper::NodeTraits<MyNode> {
    using model = NodeModel<MyNode>;
    
    // Feature detection
    static constexpr bool has_id = true;
    static constexpr bool has_type = true;
    static constexpr bool supports_pointer_identity = true;
    
    // Optional accessors
    static std::optional<std::string> get_id(const MyNode& n) {
        return n.id;
    }
    
    static std::optional<std::string> get_type(const MyNode& n) {
        return n.type;
    }
    
    // Required for serialization
    static size_t get_structural_hash(const MyNode& n) {
        // Implement hash computation
    }
    
    static bool structurally_equal(const MyNode& a, const MyNode& b) {
        // Implement equality check
    }
};
```

### SerializationTraits Specialization

```cpp
template<>
struct zipper::SerializationTraits<MyNode> {
    template<typename Archive>
    static void save_node_data(Archive& ar, const MyNode& node) {
        ar(node.id, node.data, node.metadata);
    }
    
    template<typename Archive>
    static void load_node_data(Archive& ar, MyNode& node) {
        ar(node.id, node.data, node.metadata);
    }
    
    static MyNode make_node_with_id(const std::string& id) {
        return MyNode{id, {}, {}};
    }
};
```

## Platform-Specific Configuration

### macOS

```cpp
// Increase stack size for deep trees
#ifdef __APPLE__
    #include <sys/resource.h>
    
    void configure_for_macos() {
        struct rlimit rl;
        getrlimit(RLIMIT_STACK, &rl);
        rl.rlim_cur = 64 * 1024 * 1024;  // 64MB
        setrlimit(RLIMIT_STACK, &rl);
    }
#endif
```

### Linux

```cpp
#ifdef __linux__
    // Linux-specific optimizations
    #define ZIPPER_USE_JEMALLOC  // Use jemalloc if available
#endif
```

### Windows

```cmake
# In CMakeLists.txt for MSVC
if(MSVC)
    # Increase stack size
    set_target_properties(your_app PROPERTIES 
        LINK_FLAGS "/STACK:67108864"
    )
    
    # Enable parallel builds
    add_compile_options(/MP)
endif()
```

## Performance Tuning

### Compiler Optimizations

```cmake
# Release build with optimizations
set(CMAKE_BUILD_TYPE Release)
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native")

# Link-time optimization
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
```

### Profiling Build

```cmake
# Enable profiling
set(CMAKE_CXX_FLAGS_PROFILE "-O2 -g -fno-omit-frame-pointer")
```

## Debugging Configuration

### Enable All Checks

```cpp
// Development configuration
#define ZIPPER_DEBUG_ASSERTS
#define ZIPPER_WITH_EXPECTED
#define ZIPPER_ENABLE_LOGGING
#define ZIPPER_VALIDATE_INVARIANTS
```

### Minimal Release Build

```cpp
// Production configuration
#define NDEBUG
#define ZIPPER_NO_EXCEPTIONS
#undef ZIPPER_DEBUG_ASSERTS
```

## Example: Complete Configuration File

```cpp
// zipper_config.hpp
#pragma once

// ===== Build Configuration =====

// Choose your threading model
#if defined(SINGLE_THREADED_APP)
    #define ZIPPER_SINGLE_THREADED
    using zipper_memory_policy = /* single-threaded policy */;
#else
    #define ZIPPER_MEMORY_THREADSAFE true
    using zipper_memory_policy = immer::default_memory_policy;
#endif

// Enable modules you need
#define ZIPPER_WITH_CONCURRENCY     // Thread-safe operations
#define ZIPPER_WITH_SNAPSHOTS        // Differential snapshots
// #define ZIPPER_WITH_SERIALIZATION // Uncomment if needed

// Error handling
#ifdef DEBUG
    #define ZIPPER_DEBUG_ASSERTS
#else
    #define ZIPPER_NO_EXCEPTIONS     // Production: no exceptions
#endif

// Deep tree support
#ifdef EXPECT_DEEP_TREES
    #define ZIPPER_USE_GC_MEMORY
#endif

// ===== Include Configuration =====
#include <zipper/core/zipper.hpp>

#ifdef ZIPPER_WITH_CONCURRENCY
    #include <zipper/modules/concurrency.hpp>
#endif

// ===== Application-Specific =====
namespace app {
    using MyZipper = zipper::Zipper<MyNode>;
    
    #ifdef ZIPPER_WITH_CONCURRENCY
    using SafeZipper = zipper::ConcurrentZipper<MyZipper>;
    #endif
}
```

## Troubleshooting

### Issue: Undefined ZIPPER_WITH_* macros
**Solution**: Define before including any zipper headers

### Issue: Link errors with modules
**Solution**: Ensure CMake target links the module library

### Issue: Performance regression with thread-safe policy
**Solution**: Use single-threaded policy if concurrency not needed

### Issue: cereal headers not found
**Solution**: Install cereal or disable ZIPPER_WITH_SERIALIZATION

## See Also

- [Installation Guide](../getting-started/installation.md)
- [Memory Policies](memory-policies.md)
- [Deep Trees](deep-trees.md)
- [Performance Tuning](performance-tuning.md)