# immer-zipper

[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)
[![C++](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![CMake](https://img.shields.io/badge/CMake-3.14+-blue.svg)](https://cmake.org)
[![Documentation](https://img.shields.io/badge/docs-online-brightgreen.svg)](docs/index.md)

> A high-performance C++ library for functional tree navigation and manipulation using the zipper pattern, built on [immer](https://github.com/arximboldi/immer)'s persistent data structures.

## ✨ Features

- 🚀 **Blazing Fast** - O(1) navigation, structural sharing for memory efficiency
- 🔒 **Thread-Safe** - Lock-free concurrent operations
- ⚡ **Auto-Commit** - Automatic path rebuilding ensures consistency
- 🔄 **Time Travel** - Built-in undo/redo with history management
- 💾 **Persistence** - Save/load trees with automatic deduplication
- 🌳 **Branching** - Explore multiple evolution paths simultaneously
- 📊 **Benchmarked** - Extensively tested with trees up to 1M nodes

## 🚀 Quick Start

### Installation

```cmake
include(FetchContent)
FetchContent_Declare(
    immer-zipper
    GIT_REPOSITORY https://github.com/lloyal-ai/immer-zipper.git
    GIT_TAG main
)
FetchContent_MakeAvailable(immer-zipper)

target_link_libraries(your_app PRIVATE immer-zipper::core)
```

### Basic Example

```cpp
#include <zipper/core/zipper.hpp>

// Define your tree node
struct TreeNode {
    int value;
    immer::vector<immer::box<TreeNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { return TreeNode{value, ch}; }
};

// Navigate and modify trees immutably
auto root = make_tree();
auto zipper = zipper::make_zipper(root);

auto modified = zipper
    .down(0)                    // Navigate to first child
    .modify_focus([](auto n) {  // Transform the node
        n.value *= 2;
        return n;
    })
    .up()                       // Back to root
    .insert_child(make_node(4)); // Add new child

// Original tree unchanged, modified tree is new!
```

[See full documentation →](docs/index.md)

## 📚 Documentation

### Getting Started
- [Installation Guide](docs/getting-started/installation.md) - Setup instructions
- [Quick Start](docs/getting-started/quick-start.md) - Your first zipper program
- [Core Concepts](docs/getting-started/concepts.md) - Understanding the zipper pattern

### Guides
- [User Guide](docs/user-guide/basic-navigation.md) - Navigation and modifications
- [Advanced Patterns](docs/patterns/overview.md) - 7 powerful patterns
- [API Reference](docs/api/core/zipper.md) - Complete API documentation

### Examples
- [Simple Examples](examples/minimal.cpp) - Basic usage
- [Complex Trees](examples/complex_tree_test.cpp) - Advanced scenarios
- [Deep Recursion](examples/deep_recursion_test.cpp) - Handling deep trees

## 🎯 Use Cases

immer-zipper excels at:
- **Text Editors** - Document trees with undo/redo
- **Game Development** - Game state management with time travel
- **Compilers** - AST manipulation and transformation
- **UI Frameworks** - Virtual DOM and state management
- **Data Processing** - Functional transformations on hierarchical data

## 📊 Performance

Benchmarked on Apple M2 Pro (16GB):

| Operation | Performance | Tree Size |
|-----------|------------|-----------|
| Navigation | 13-20M ops/sec | 10,000 depth |
| Modification | ~2μs | 1M nodes |
| Memory Sharing | ~95% | Between versions |

[Full benchmark results →](BENCHMARK_RESULTS_ACTUAL.md)

## 🛠️ Advanced Features

### Optional Modules

Enable advanced patterns as needed:

```cmake
target_link_libraries(your_app PRIVATE
    immer-zipper::core         # Core functionality
    immer-zipper::concurrency  # Thread-safe operations
    immer-zipper::snapshots    # Differential snapshots
    immer-zipper::transients   # Batch operations
    immer-zipper::branching    # Counterfactual exploration
)
```

### Configuration

```cpp
// Single-threaded optimization
#define ZIPPER_SINGLE_THREADED

// Debug assertions
#define ZIPPER_DEBUG_ASSERTS

// Use C++23 expected<T,E>
#define ZIPPER_WITH_EXPECTED
```

## 🤝 Contributing

We welcome contributions! Please see our [Contributing Guide](CONTRIBUTING.md) for details.

### Ways to Contribute
- 🐛 Report bugs and issues
- 💡 Suggest new features
- 📝 Improve documentation
- 🔧 Submit pull requests
- ⭐ Star the project

## 📋 Requirements

- **C++17** or later
- **CMake 3.14+**
- **[immer](https://github.com/arximboldi/immer)** (fetched automatically)

## 📄 License

Apache License 2.0 - see [LICENSE](LICENSE) for details.

## 🙏 Acknowledgments

- Built on [immer](https://github.com/arximboldi/immer) by Juan Pedro Bolivar Puente
- Inspired by Clojure's zippers and Haskell's functional patterns
- Part of the [lloyal-ai](https://github.com/lloyal-ai) ecosystem

## 🔗 Links

- [GitHub Repository](https://github.com/lloyal-ai/immer-zipper)
- [Documentation](docs/index.md)
- [Issue Tracker](https://github.com/lloyal-ai/immer-zipper/issues)
- [lloyal-ai Organization](https://github.com/lloyal-ai)

---

*Made with ❤️ for the C++ functional programming community*