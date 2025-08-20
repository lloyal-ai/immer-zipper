# immer-zipper Documentation

Welcome to **immer-zipper**, a high-performance C++ library for functional tree manipulation using the zipper pattern.

## What is immer-zipper?

immer-zipper is a generic, header-only C++ library that brings functional programming concepts to tree manipulation. Built on top of [immer](https://github.com/arximboldi/immer)'s persistent data structures, it provides:

- **Efficient Navigation**: Move through trees with O(1) operations
- **Immutable Updates**: Every modification returns a new tree, preserving the original
- **Structural Sharing**: ~95% memory shared between tree versions
- **Thread Safety**: Lock-free concurrent operations
- **Time Travel**: Built-in undo/redo capabilities
- **Session Semantics**: Shared mutable session handle for reactive systems
- **Batch Operations**: 3x performance improvement for tight loops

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
- All patterns integrated in unified facade
- Extensive customization through traits
- Fork methods for isolation when needed

## Documentation Overview

### 📚 Learning Path

1. **[Getting Started](getting-started/installation.md)**
   - Installation and setup
   - Quick start guide
   - Core concepts

2. **[Facade Usage](facade_usage.md)**
   - Shared session semantics
   - Navigation and modifications
   - Fork methods for isolation
   - Batch operations for performance

3. **[Session Handle](session-handle.md)**
   - Understanding shared state
   - Version tracking
   - Thread-safe operations

4. **[API Reference](api/core/zipper.md)**
   - ImmerZipper facade API
   - Batch helper functions
   - Method signatures

### 🚀 Quick Example

```cpp
#include <zipper/zipper.hpp>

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
    
    // Create session and modify
    auto session = zipper::ImmerZipper<Node>::from_root(root);
    session = session
        .down(0)           // Focus on first child
        .modify_focus([](auto n) { 
            n.value *= 10; 
            return n; 
        })
        .up()              // Back to root
        .insert_child(make_node(4, {}));
    
    // Get immutable value for comparison
    auto modified_tree = session.root();
    assert(root != modified_tree);  // Original unchanged
}
```

## Key Features

### 🧭 **Navigation**
Navigate trees with `up()`, `down()`, `left()`, `right()` operations while maintaining focus context.

### ⚡ **Auto-Commit**
Every modification automatically rebuilds the path to root, ensuring consistency without manual intervention.

### 🔄 **Time Travel**
Built-in history management with undo/redo operations and snapshot capabilities.

### 🔒 **Thread Safety**
All operations are thread-safe through internal synchronization.

### 🎯 **Session Semantics**
Shared mutable session handle ideal for reactive systems where multiple actors observe/modify state.

### 📊 **Performance**
Extensively benchmarked with 15% navigation improvement and 3x speedup available via batch helpers.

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

target_link_libraries(your_app PRIVATE immer-zipper)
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