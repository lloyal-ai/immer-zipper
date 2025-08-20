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

target_link_libraries(your_app PRIVATE immer-zipper)
```

### Basic Example

```cpp
#include <zipper/zipper.hpp>  // Single include for everything

// Define your tree node
struct TreeNode {
    int value;
    immer::vector<immer::box<TreeNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { return TreeNode{value, ch}; }
};

// Using the facade API (recommended)
auto root = make_tree();
auto session = zipper::ImmerZipper<TreeNode>::from_root(root);

auto modified = session
    .down(0)                    // Navigate to first child
    .modify_focus([](auto n) {  // Transform the node
        return TreeNode{n.value * 2, n.children_};
    })
    .up()                       // Back to root
    .insert_child(make_node(4)); // Add new child

// Original tree unchanged, modified tree is new!

// Alternative: Core zipper API (if you need lower-level control)
auto zipper = zipper::Zipper<TreeNode>{root};
// ... same operations available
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
- **Agentic Parsing** - Structured decoding with counterfactual exploration:
  ```cpp
  // Branch to explore multiple parse paths
  auto candidate1 = value_mode(session, [](auto z) { 
      return z.down(0).modify_focus(parse_as_json); 
  });
  auto candidate2 = zipper::value_mode(session, [](auto z) { 
      return z.down(0).modify_focus(parse_as_yaml); 
  });
  // Select best candidate based on validity/score
  session = select_best({candidate1, candidate2});
  ```

## 📊 Performance

Benchmarked on Apple M2 Pro (16GB):

| Operation | Performance | Tree Size |
|-----------|------------|-----------|
| Navigation | 13-20M ops/sec | 10,000 depth |
| Modification | ~2μs | 1M nodes |
| Memory Sharing | ~95% | Between versions |

[Full benchmark results →](BENCHMARK_RESULTS_ACTUAL.md)

## 🛠️ Advanced Features

### All Features Included

All features are available by default via the unified facade. You can still link individual interface targets if you want finer-grained builds:

```cmake
# Recommended: Everything included
target_link_libraries(your_app PRIVATE immer-zipper)

# Optional: Fine-grained linking (if needed)
target_link_libraries(your_app PRIVATE
    immer-zipper::core         # Core functionality only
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

## 🚀 Performance

After the facade refactor, immer-zipper achieved significant performance improvements:

| Operation | Performance Gain | Speed |
|-----------|-----------------|-------|
| **Navigate Down** | 13.2% faster | ~59-70 ns/level |
| **Navigate Up** | 5.3% faster | ~60 ns/level |
| **Deep Rebuild** | 3.6% faster | ~289 ns/level |
| **Value Mode** | 3x faster in tight loops | See batch helpers |

### Performance Patterns

For performance-critical code, use the included batch helpers (automatically available via `#include <zipper/zipper.hpp>`):

```cpp
#include <zipper/zipper.hpp>  // Already includes batch_helpers.hpp

// Value mode: 3x faster in tight loops
session = zipper::value_mode(session, [](auto z) {
    return z.down(0).modify_focus(...).right().modify_focus(...);
});

// Batch modifications
session = zipper::batch_modify(session,
    [](auto& n) { n.value += 1; },
    [](auto& n) { n.label = "modified"; }
);

// Efficient deep navigation
session = zipper::navigate_to_path(session, {0, 2, 1, 3});
```

See [Performance Guide](docs/PERFORMANCE.md) for detailed patterns and benchmarks.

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