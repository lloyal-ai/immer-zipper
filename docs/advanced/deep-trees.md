# Handling Deep Trees

immer-zipper can handle extremely deep trees, but there are practical limits based on system stack size and memory management strategies.

## The Problem

When working with trees deeper than ~50,000 levels, you may encounter stack overflow during tree destruction:

```cpp
// This may crash with default settings
auto deep_tree = build_linear_tree(100000);
// Crash happens here when tree goes out of scope
```

## Why It Happens

The issue stems from recursive destruction in immer's reference-counted memory management:

1. Parent node destructor is called
2. Decrements child reference count to 0
3. Child destructor is called
4. Process repeats for entire depth
5. Stack overflow at ~50,000-100,000 levels

## Solutions

### Solution 1: Increase Stack Size

#### macOS/Linux
```bash
# Temporary (current session)
ulimit -s 65536  # 64MB stack

# Or unlimited (Linux)
ulimit -s unlimited

# Then run your program
./your_program
```

#### Windows (MSVC)
```cmake
# In CMakeLists.txt
set_target_properties(your_target PROPERTIES 
    LINK_FLAGS "/STACK:67108864"  # 64MB
)
```

#### Programmatic (Platform-specific)
```cpp
#include <sys/resource.h>

void increase_stack_size() {
    const rlim_t stack_size = 64 * 1024 * 1024;  // 64MB
    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) == 0) {
        rl.rlim_cur = stack_size;
        setrlimit(RLIMIT_STACK, &rl);
    }
}
```

### Solution 2: Use Garbage Collection

Configure immer-zipper with GC memory policy to avoid recursive destruction:

#### Setup
```bash
# Install Boehm GC
# macOS
brew install bdw-gc

# Ubuntu/Debian
sudo apt-get install libgc-dev

# Build with GC
cmake .. -DZIPPER_USE_GC_MEMORY=1
```

#### Configuration
```cpp
// In your config header or before including zipper
#define ZIPPER_USE_GC_MEMORY 1

// This enables:
using zipper_memory_policy = immer::memory_policy<
    immer::heap_policy<immer::gc_heap>,
    immer::no_refcount_policy,
    immer::default_lock_policy
>;
```

#### Usage
```cpp
// No changes to your code!
auto deep_tree = build_linear_tree(1000000);  // 1M depth OK
auto zipper = make_zipper(deep_tree);
// No stack overflow on destruction
```

### Solution 3: Design Patterns for Deep Trees

#### Breadth Over Depth
Instead of deep linear trees, use wider shallow trees:

```cpp
// Instead of this (depth 10,000)
auto deep = build_linear_tree(10000);

// Use this (depth 100, width 100)
auto wide = build_balanced_tree(100, 100);
// Same 10,000 nodes, no stack issues
```

#### Chunked Processing
Process deep trees in chunks:

```cpp
template<typename Zipper>
void process_deep_tree_safely(Zipper z, size_t chunk_size = 1000) {
    std::queue<Zipper> to_process;
    to_process.push(z);
    
    while (!to_process.empty()) {
        auto current = to_process.front();
        to_process.pop();
        
        // Process limited depth
        size_t depth = 0;
        auto node = current;
        
        while (depth < chunk_size && !node.is_leaf()) {
            process_node(node);
            node = node.down(0);
            depth++;
        }
        
        // Queue remaining work
        if (!node.is_leaf()) {
            to_process.push(node);
        }
    }
}
```

#### Iterative Navigation
Use iterative algorithms instead of recursive:

```cpp
// Recursive (may stack overflow)
template<typename Node>
int count_nodes_recursive(const Node& n) {
    int count = 1;
    for (const auto& child : n.children()) {
        count += count_nodes_recursive(child.get());
    }
    return count;
}

// Iterative (safe)
template<typename Node>
int count_nodes_iterative(const Node& root) {
    std::stack<Node> to_visit;
    to_visit.push(root);
    int count = 0;
    
    while (!to_visit.empty()) {
        auto node = to_visit.top();
        to_visit.pop();
        count++;
        
        for (const auto& child : node.children()) {
            to_visit.push(child.get());
        }
    }
    
    return count;
}
```

## Performance Characteristics

### Stack Size Limits

| Platform | Default Stack | Safe Depth | With 64MB | With GC |
|----------|---------------|------------|-----------|---------|
| macOS | 8MB | ~50,000 | ~400,000 | Unlimited* |
| Linux | 8MB | ~50,000 | ~400,000 | Unlimited* |
| Windows | 1MB | ~6,000 | ~400,000 | Unlimited* |

*Limited only by available RAM

### Memory Usage

| Tree Depth | Memory (RefCount) | Memory (GC) | Stack Used |
|------------|-------------------|-------------|------------|
| 1,000 | ~80KB | ~100KB | ~16KB |
| 10,000 | ~800KB | ~1MB | ~160KB |
| 100,000 | ~8MB | ~10MB | ~1.6MB |
| 1,000,000 | ~80MB | ~100MB | ~16MB |

## Benchmark Results

From actual benchmarks on Apple M2 Pro:

```cpp
// Linear tree navigation
BM_Navigate_Down/10      594 ns    16.87M ops/sec
BM_Navigate_Down/100     6,111 ns  16.51M ops/sec
BM_Navigate_Down/1000    66,273 ns 15.14M ops/sec
BM_Navigate_Down/10000   744,827 ns 13.45M ops/sec

// Deep tree modifications
BM_Modify_DeepRebuild/100    19,969 ns   50.2K ops/sec
BM_Modify_DeepRebuild/1000   212,023 ns  4.73K ops/sec
BM_Modify_DeepRebuild/10000  3,047,227 ns 329 ops/sec
```

## Recommendations

### For Most Applications
- Trees under 10,000 depth: No special handling needed
- Trees 10,000-50,000: Increase stack size
- Trees over 50,000: Use GC memory policy

### For Production Systems
1. **Set reasonable depth limits**:
```cpp
class SafeZipper {
    static constexpr size_t MAX_DEPTH = 10000;
    
    Zipper down(size_t idx) {
        if (depth() >= MAX_DEPTH) {
            throw std::runtime_error("Maximum tree depth exceeded");
        }
        return zipper_.down(idx);
    }
};
```

2. **Monitor depth in critical paths**:
```cpp
void validate_tree_depth(const auto& root) {
    size_t max_depth = compute_max_depth(root);
    if (max_depth > 50000) {
        LOG_WARNING("Tree depth {} exceeds safe limit", max_depth);
    }
}
```

3. **Use appropriate data structures**:
- For deep sequential data: Consider `immer::vector` instead
- For deep hierarchies: Balance width vs depth
- For infinite trees: Use lazy evaluation

## Testing Deep Trees

The library includes tests for deep trees:

```bash
# Run deep tree tests
./deep_recursion_test

# With custom depth
./deep_recursion_test --depth=100000

# With GC enabled
./deep_recursion_test --use-gc
```

## Configuration Example

```cpp
// deep_tree_config.hpp
#pragma once

// Choose based on your needs
#if defined(DEEP_TREES_EXPECTED)
    // Increase stack programmatically
    #include "stack_config.hpp"
    #define INIT_DEEP_TREES() increase_stack_size()
#elif defined(USE_GC_FOR_DEEP_TREES)
    // Use GC memory
    #define ZIPPER_USE_GC_MEMORY 1
    #define INIT_DEEP_TREES() GC_init()
#else
    // Default - works up to ~50k
    #define INIT_DEEP_TREES()
#endif

// Helper to build safe deep trees
template<typename Node>
auto build_safe_deep_tree(size_t depth) {
    if (depth > 50000 && !ZIPPER_USE_GC_MEMORY) {
        throw std::invalid_argument(
            "Depth > 50000 requires GC memory policy"
        );
    }
    return build_linear_tree<Node>(depth);
}
```

## Troubleshooting

### Symptom: Segmentation fault on destruction
**Cause**: Stack overflow in destructor chain
**Solution**: Use one of the solutions above

### Symptom: Slow destruction of deep trees
**Cause**: Reference counting overhead
**Solution**: Use GC memory policy for better performance

### Symptom: Out of memory with GC
**Cause**: GC not collecting fast enough
**Solution**: Manually trigger collection:
```cpp
#include <gc/gc.h>
GC_gcollect();  // Force collection
```

## See Also

- [Memory Policies](memory-policies.md) - Configuring memory management
- [Performance Tuning](performance-tuning.md) - Optimization strategies
- [Examples](../../examples/deep_recursion_test.cpp) - Deep tree test code