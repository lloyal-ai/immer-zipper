# Known Limitations and Workarounds

This document describes known limitations of immer-zipper and their workarounds.

## Stack Overflow with Deep Trees

**Limitation**: Trees deeper than ~50,000 levels cause stack overflow during destruction.

**Impact**: Crash on destruction, platform-dependent limits.

**Solution**: See [Deep Trees Guide](../advanced/deep-trees.md) for comprehensive solutions including:
- Increasing stack size
- Using GC memory policy
- Design patterns for deep trees
- Platform-specific configurations

## Memory Overhead with Small Nodes

### Limitation
Using `immer::box` for very small nodes (e.g., single integers) adds memory overhead due to heap allocation and reference counting.

### Impact
- **8-16 bytes overhead** per node for reference counting
- **Heap allocation cost** for each node
- **Cache misses** due to indirection

### Workarounds
1. **Batch small values** into larger nodes
2. **Use value semantics** for leaf nodes
3. **Custom memory pools** for small allocations

### Example Optimization
```cpp
// Instead of this (overhead for each int)
struct Node {
    int value;
    immer::vector<immer::box<Node>> children_;
};

// Consider this (batch values)
struct Node {
    immer::vector<int> values;  // Batch leaf values
    immer::vector<immer::box<Node>> children_;  // Only for branches
};
```

## No Lazy Evaluation

### Limitation
All tree modifications are eager - the entire path to root is rebuilt immediately, even if the result is never used.

### Impact
- **Wasted computation** for speculative modifications
- **Memory allocation** for unused intermediate states
- **No infinite trees** support

### Workarounds
1. **Defer modifications** until needed
2. **Use branching** for speculative changes
3. **Implement custom lazy wrapper**

### Example Deferred Modification
```cpp
class LazyZipper {
    zipper::Zipper<Node> base_;
    std::function<zipper::Zipper<Node>(zipper::Zipper<Node>)> pending_;
    
public:
    void queue_modification(auto f) {
        auto old = pending_;
        pending_ = [old, f](auto z) {
            return f(old ? old(z) : z);
        };
    }
    
    zipper::Zipper<Node> force() {
        return pending_ ? pending_(base_) : base_;
    }
};
```

## Single-Focus Limitation

### Limitation
Zipper maintains focus on single node - cannot have multiple cursors in the same tree.

### Impact
- **Cannot edit multiple locations** simultaneously
- **Must navigate between edits** sequentially
- **No parallel tree traversal** with shared state

### Workarounds
1. **Use multiple zippers** with same root
2. **Collect positions** then apply changes
3. **Use path-based addressing**

### Example Multi-Cursor
```cpp
class MultiCursor {
    handle root_;
    std::vector<std::vector<size_t>> cursors_;  // Paths to nodes
    
public:
    void modify_all(auto transform) {
        auto new_root = root_;
        for (const auto& path : cursors_) {
            auto z = zipper::make_zipper(new_root);
            for (size_t idx : path) {
                z = z.down(idx);
            }
            z = z.modify_focus(transform);
            new_root = z.root();
        }
        root_ = new_root;
    }
};
```

## Type Erasure Limitations

### Limitation
Templates require knowing node type at compile time - no runtime polymorphism for different node types.

### Impact
- **Cannot mix node types** in single zipper
- **Template instantiation** for each node type
- **No dynamic tree schemas**

### Workarounds
1. **Use variant nodes** for multiple types
2. **Type-erased wrapper** with virtual dispatch
3. **Code generation** for schemas

### Example Variant Nodes
```cpp
using NodeVariant = std::variant<IntNode, StringNode, ListNode>;

struct PolyNode {
    NodeVariant data;
    immer::vector<immer::box<PolyNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const {
        return PolyNode{data, ch};
    }
};
```

## Performance Considerations

### Navigation
- **O(1) complexity** but with constant overhead
- **Memory allocations** for breadcrumb trail
- **Cache misses** following pointers

### Modifications
- **O(depth) rebuilding** on every change
- **Memory allocation** for each ancestor
- **No in-place updates** even for leaves

### Workarounds
1. **Batch modifications** with transients
2. **Minimize tree depth** where possible
3. **Cache frequently accessed paths**

## Serialization Limitations

### Limitation
Serialization requires complete type information at compile time.

### Impact
- **Must specialize traits** for each node type
- **No automatic serialization** for new types
- **Version compatibility** must be managed manually

### Workarounds
1. **Generate trait specializations** automatically
2. **Use schema versioning** in serialized data
3. **Implement migration functions** for versions

## Thread Safety Caveats

### Limitation
While zippers are immutable and safe to share, creating many versions can cause contention on reference counts.

### Impact
- **False sharing** of reference counts
- **Memory allocation contention**
- **Cache coherency traffic**

### Workarounds
1. **Use ConcurrentZipper** for shared state
2. **Minimize shared references**
3. **Consider per-thread trees** with periodic merging

## Build Size

### Limitation
Template-heavy implementation can lead to large binary sizes.

### Impact
- **Code bloat** from template instantiations
- **Longer compile times**
- **Larger debug symbols**

### Workarounds
1. **Use explicit instantiation** in separate compilation units
2. **Enable link-time optimization** (`-flto`)
3. **Strip symbols** from release builds

### Example Explicit Instantiation
```cpp
// zipper_instantiations.cpp
#include <zipper/core/zipper.hpp>

// Explicitly instantiate for your node types
template class zipper::Zipper<MyNode>;
template class zipper::History<zipper::Zipper<MyNode>>;

// Prevent implicit instantiation elsewhere
extern template class zipper::Zipper<MyNode>;
```

## Missing Features

### Not Implemented
- **Automatic tree diffing** - Must implement manually
- **Tree pattern matching** - No built-in DSL
- **Parallel tree operations** - Sequential only
- **Tree database backend** - Memory only
- **Network synchronization** - No built-in support

### Alternatives
- Use specialized libraries for these features
- Implement on top of immer-zipper primitives
- Contribute implementations to the project

## Platform-Specific Issues

### Windows
- Smaller default stack (1MB vs 8MB)
- Different iterator debugging in MSVC
- Path separator differences in serialization

### macOS
- SIP may prevent stack size changes
- Different mutex implementations
- Accelerate framework not utilized

### Linux
- Distribution-specific GC packages
- Different default allocators
- SELinux may restrict operations

## See Also

- [Deep Trees Guide](../advanced/deep-trees.md) - Detailed solutions for deep tree issues
- [Performance Tuning](../advanced/performance-tuning.md) - Optimization strategies
- [Configuration Guide](../advanced/configuration.md) - Build and runtime options
- [GitHub Issues](https://github.com/lloyal-ai/immer-zipper/issues) - Report new limitations