# Calibrate - Real-time agentic decoding kernel

**Calibrate** is a **real-time agentic decoding kernel** that puts **semantic validation in the decode loop**. It eliminates most semantic retries by testing speculative micro-candidates against a **persistent, time-traveling state**, and committing exactly one token per step—with provenance.

**Result:** lower p95/p99 latency, fewer failure spirals, and **reliable on-device generation** without upsizing the model.

## CalKernel

_TBC_

## CalSession - Persistent State Kernel for Calibrate

[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)
[![C++](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![CMake](https://img.shields.io/badge/CMake-3.14+-blue.svg)](https://cmake.org)
[![Documentation](https://img.shields.io/badge/docs-online-brightgreen.svg)](docs/index.md)

> The persistent state kernel for **Calibrate** - an agentic decoding system with Type-0 semantic validation in the decode hot path. Built on [immer](https://github.com/arximboldi/immer)'s persistent data structures with immutable zipper-based tree navigation.

### ✨ Features - CalSession

- 🚀 **O(depth) Edits** - Immutable tree operations with structural sharing (>95% pointer reuse)
- 🔒 **Lock-Free Hot Path** - `fork_value()` enables parallel micro-beam validation
- ⏱️ **Time Travel** - Jump to prior states without reparsing, episodic persistence
- 🌳 **Branching** - Parallel futures and compositional KPN sub-pipelines
- 📊 **Provenance** - Every token decision tracked with version numbers
- ⚡ **3x Faster** - Value-mode batch operations critical for L0/L1/L2 budgets
- 🎯 **CalKernel Ready** - Direct integration with the micro-beam control loop

### 🚀 Quick Start

#### Installation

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

#### Basic Example

```cpp
#include <calibrate/calibrate.hpp>

// Define your decode state node
struct DecodeNode {
    int token_id;
    double score;
    immer::vector<immer::box<DecodeNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { 
        return DecodeNode{token_id, score, ch}; 
    }
};

// CalSession is THE persistent state kernel
auto root = make_decode_tree();
auto session = calibrate::CalSession<DecodeNode>::from_root(root);

// Navigate and modify with automatic path rebuilding
auto s = session
    .down(0)                    // Navigate to first child
    .modify_focus([](auto n) {  // Transform the node
        return DecodeNode{n.token_id, n.score * 0.9, n.children_};
    })
    .snapshot("checkpoint");    // Create restoration point

// CalKernel hot-path pattern (lock-free micro-beam)
auto sv = session.fork_value();  // No locks!
auto sx = calibrate::value_mode(session, [](auto z) {
    // L0/L1/L2 validation happens here
    return z.down(0).modify_focus(...).validate();
});

// Commit winning token
session = session.update([&](auto z) { 
    return z.append(best_token); 
});
```

[See full documentation →](docs/index.md)

### 📚 Documentation

#### Getting Started
- [Installation Guide](docs/session/getting-started/installation.md) - Setup instructions
- [Quick Start](docs/session/getting-started/quick-start.md) - Your first zipper program
- [Core Concepts](docs/session/getting-started/concepts.md) - Understanding the zipper pattern

#### CalSession Guides
- [API Reference](docs/session/api/core/zipper.md) - Complete API documentation
- [Performance Guide](docs/session/PERFORMANCE.md) - Optimization patterns
- [Session Handle Patterns](docs/session/session-handle.md) - Advanced usage

#### Strategic Documentation
- [Calibrate Roadmap](docs/strategic/roadmap.md) - Development milestones
- [Product Brief](docs/strategic/product.md) - Business case and positioning
- [Engineering Whitepaper](docs/strategic/engineering.md) - Technical deep dive

#### Examples
- [Simple Examples](examples/minimal.cpp) - Basic usage
- [Complex Trees](examples/complex_tree_test.cpp) - Advanced scenarios
- [Deep Recursion](examples/deep_recursion_test.cpp) - Handling deep trees

### 🎯 Use Cases

CalSession excels at:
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
  auto candidate2 = calibrate::value_mode(session, [](auto z) { 
      return z.down(0).modify_focus(parse_as_yaml); 
  });
  // Select best candidate based on validity/score
  session = select_best({candidate1, candidate2});
  ```

### 🛠️ Advanced Features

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

### 📊 Performance

Benchmarked on Apple M2 Pro (16GB):

| Operation | Performance | Details |
|-----------|------------|---------|
| **Navigation** | 13-20M ops/sec | 10,000 depth tree |
| **Navigate Down** | ~59-70 ns/level | 13.2% faster after refactor |
| **Navigate Up** | ~60 ns/level | 5.3% faster after refactor |
| **Deep Rebuild** | ~289 ns/level | 3.6% faster after refactor |
| **Modification** | ~2μs | 1M nodes |
| **Value Mode** | 3x faster | In tight loops |
| **Memory Sharing** | ~95% | Between versions |

#### Performance Patterns

For performance-critical code, use the included batch helpers:

```cpp
#include <calibrate/calibrate.hpp>

// Value mode: 3x faster in tight loops
session = calibrate::value_mode(session, [](auto z) {
    return z.down(0).modify_focus(...).right().modify_focus(...);
});

// Batch modifications
session = calibrate::batch_modify(session,
    [](auto& n) { n.value += 1; },
    [](auto& n) { n.label = "modified"; }
);

// Efficient deep navigation
session = calibrate::navigate_to_path(session, {0, 2, 1, 3});
```

See [Performance Guide](docs/session/PERFORMANCE.md) for detailed patterns and benchmarks.

### 🤝 Contributing

We welcome contributions! Please see our [Contributing Guide](CONTRIBUTING.md) for details.

#### Ways to Contribute
- 🐛 Report bugs and issues
- 💡 Suggest new features
- 📝 Improve documentation
- 🔧 Submit pull requests
- ⭐ Star the project

### 📋 Requirements

- **C++17** or later
- **CMake 3.14+**
- **[immer](https://github.com/arximboldi/immer)** (fetched automatically)

### 📄 License

Apache License 2.0 - see [LICENSE](LICENSE) for details.

### 🙏 Acknowledgments

- Built on [immer](https://github.com/arximboldi/immer) by Juan Pedro Bolivar Puente
- Inspired by Clojure's zippers and Haskell's functional patterns
- Part of the [lloyal-ai](https://github.com/lloyal-ai) ecosystem

### 🔗 Links

- [GitHub Repository](https://github.com/lloyal-ai/immer-zipper)
- [Documentation](docs/index.md)
- [Issue Tracker](https://github.com/lloyal-ai/immer-zipper/issues)
- [lloyal-ai Organization](https://github.com/lloyal-ai)
