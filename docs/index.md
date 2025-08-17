# immer-zipper Documentation

Welcome to **immer-zipper**, a high-performance C++ library for functional tree manipulation using the zipper pattern.

## What is immer-zipper?

immer-zipper is a generic, header-only C++ library that brings functional programming concepts to tree manipulation. Built on top of [immer](https://github.com/arximboldi/immer)'s persistent data structures, it provides:

- **Efficient Navigation**: Move through trees with O(1) operations
- **Immutable Updates**: Every modification returns a new tree, preserving the original
- **Structural Sharing**: ~95% memory shared between tree versions
- **Thread Safety**: Lock-free concurrent operations
- **Time Travel**: Built-in undo/redo capabilities

## Why Use immer-zipper?

### Performance
- Leverages immer's HAMT and RRB-trees for optimal performance
- Structural sharing minimizes memory overhead
- Benchmarked operations in nanoseconds even for million-node trees

### Safety
- Immutable by default prevents accidental mutations
- Thread-safe operations without locks
- Type-safe generic implementation

### Flexibility
- Works with any tree-like data structure
- Modular design - use only what you need
- Extensive customization through traits

## Documentation Overview

### 📚 Learning Path

1. **[Getting Started](getting-started/installation.md)**
   - Installation and setup
   - Quick start guide
   - Core concepts

2. **[User Guide](user-guide/basic-navigation.md)**
   - Basic navigation operations
   - Tree modifications
   - Understanding auto-commit
   - Memory efficiency through structural sharing

3. **[Advanced Patterns](patterns/overview.md)**
   - Time-travel with history
   - Persistent serialization
   - Differential snapshots
   - Batch operations
   - Concurrent access
   - Branching exploration

4. **[API Reference](api/core/zipper.md)**
   - Complete class documentation
   - Template parameters
   - Method signatures

### 🚀 Quick Example

```cpp
#include <zipper/core/zipper.hpp>

// Define your tree node
struct Node {
    int value;
    immer::vector<immer::box<Node>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { 
        return Node{value, ch}; 
    }
};

int main() {
    // Create a tree
    auto root = make_node(1, {
        make_node(2, {}),
        make_node(3, {})
    });
    
    // Navigate and modify
    auto zipper = make_zipper(root);
    auto modified = zipper
        .down(0)           // Focus on first child
        .modify_focus([](auto n) { 
            n.value *= 10; 
            return n; 
        })
        .up()              // Back to root
        .insert_child(make_node(4, {}));
    
    // Original tree unchanged, new tree created
    assert(zipper.root() != modified.root());
}
```

## Key Features

### 🧭 **Navigation**
Navigate trees with `up()`, `down()`, `left()`, `right()` operations while maintaining focus context.

### ⚡ **Auto-Commit**
Every modification automatically rebuilds the path to root, ensuring consistency without manual intervention.

### 🔄 **Time Travel**
Built-in history management with configurable sliding window for undo/redo operations.

### 🔒 **Thread Safety**
Lock-free concurrent operations using atomic updates and optimistic concurrency control.

### 💾 **Persistence**
Serialize and deserialize trees with automatic deduplication and structural sharing preservation.

### 📊 **Performance**
Extensively benchmarked with operations measured in nanoseconds for trees up to 1M nodes.

## Platform Requirements

- **C++17** or later
- **CMake 3.14+** for building
- **[immer](https://github.com/arximboldi/immer)** library

## Quick Installation

```cmake
include(FetchContent)
FetchContent_Declare(
    immer-zipper
    GIT_REPOSITORY https://github.com/lloyal-ai/immer-zipper
    GIT_TAG main
)
FetchContent_MakeAvailable(immer-zipper)

target_link_libraries(your_app PRIVATE immer-zipper::core)
```

## Community

- **Issues & Questions**: [GitHub Issues](https://github.com/lloyal-ai/immer-zipper/issues)
- **Contributing**: See [Contributing Guide](https://github.com/lloyal-ai/immer-zipper/blob/main/CONTRIBUTING.md)
- **License**: [Apache 2.0](https://github.com/lloyal-ai/immer-zipper/blob/main/LICENSE)

## Next Steps

- **New Users**: Start with [Installation](getting-started/installation.md)
- **Quick Start**: Jump to [Quick Start Guide](getting-started/quick-start.md)
- **Concepts**: Learn about [The Zipper Pattern](getting-started/concepts.md)
- **Examples**: Browse [Working Examples](https://github.com/lloyal-ai/immer-zipper/tree/main/examples)

---

*immer-zipper is part of the lloyal-ai ecosystem, bringing functional programming patterns to high-performance C++ applications.*