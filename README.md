# immer-zipper

[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)
[![C++](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![CMake](https://img.shields.io/badge/CMake-3.14+-blue.svg)](https://cmake.org)

A high-performance C++ library for functional tree navigation and manipulation using the zipper pattern, built on top of [immer](https://github.com/arximboldi/immer)'s persistent data structures.

## Features

- 🚀 **High Performance**: Leverages immer's structural sharing for efficient immutable updates
- 🧭 **Zipper Navigation**: Functional tree traversal with focus tracking
- ⚡ **Auto-commit**: Every operation returns a new consistent tree
- 🔄 **Time Travel**: Built-in undo/redo with configurable history
- 🧪 **Well Tested**: Comprehensive test suite with property-based testing
- 📊 **Benchmarked**: Extensive performance benchmarks included
- 🔧 **Configurable**: Compile-time feature flags for optional modules

## Quick Start

```cpp
#include <zipper/core/zipper.hpp>

// Define your tree node type
struct TreeNode {
    int value;
    immer::vector<immer::box<TreeNode>> children_;
    
    auto children() const { return children_; }
    TreeNode with_children(immer::vector<immer::box<TreeNode>> ch) const {
        return TreeNode{value, std::move(ch)};
    }
};

// Specialize the NodeModel
template<>
struct zipper::NodeModel<TreeNode> {
    using handle = immer::box<TreeNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TreeNode v) {
        return immer::box<TreeNode>{std::move(v)};
    }
};

// Use the zipper
int main() {
    auto root = zipper::NodeModel<TreeNode>::make(TreeNode{1, {
        zipper::NodeModel<TreeNode>::make(TreeNode{2, {}}),
        zipper::NodeModel<TreeNode>::make(TreeNode{3, {}})
    }});
    
    zipper::Zipper<TreeNode> z{root};
    
    // Navigate and modify
    auto z2 = z.down(0)                           // Focus on first child (value=2)
               .modify_focus([](const TreeNode& n) {
                   return TreeNode{n.value * 10, n.children_};
               })                                  // Change to value=20
               .up()                               // Back to root
               .down(1)                           // Focus on second child
               .insert_child(zipper::NodeModel<TreeNode>::make(TreeNode{4, {}}));
    
    // Get the modified tree
    auto new_root = z2.root();
}
```

## Installation

### Using CMake FetchContent (Recommended)

```cmake
include(FetchContent)
FetchContent_Declare(
    immer-zipper
    GIT_REPOSITORY https://github.com/lloyal-ai/immer-zipper.git
    GIT_TAG        main  # or specific version tag
)
FetchContent_MakeAvailable(immer-zipper)

target_link_libraries(your_target PRIVATE immer-zipper)
```

### Manual Build

```bash
git clone https://github.com/lloyal-ai/immer-zipper.git
cd immer-zipper
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make
make test  # Run tests
```

## Configuration Options

```cmake
# Enable optional modules
cmake .. -DZIPPER_WITH_CONCURRENCY=ON \
         -DZIPPER_WITH_SERIALIZATION=ON \
         -DZIPPER_WITH_SNAPSHOTS=ON \
         -DZIPPER_WITH_TRANSIENTS=ON \
         -DZIPPER_WITH_BRANCHING=ON

# Enable benchmarks
cmake .. -DZIPPER_BUILD_BENCHMARKS=ON
```

## Performance

On Apple M2 Pro (16GB):
- **Navigation**: 13-20M operations/sec for trees up to 10,000 depth
- **Modifications**: ~2μs for modifications in 1M node trees
- **Structural Sharing**: ~95% memory shared between versions

See [BENCHMARK_RESULTS_ACTUAL.md](BENCHMARK_RESULTS_ACTUAL.md) for detailed performance analysis.

## Documentation

- [Technical Specification](docs/tech-spec.md) - Detailed design and patterns
- [API Reference](docs/api-reference.md) - Complete API documentation (coming soon)
- [Examples](examples/) - Sample code and use cases

## Known Limitations

- **Stack Overflow**: Trees deeper than ~50,000 levels may cause stack overflow during destruction due to recursive destructors. Solutions:
  - Increase stack size: `ulimit -s 65536`
  - Use GC memory policy: `-DZIPPER_USE_GC_MEMORY=1` (requires libgc)
  - See [tech-spec.md](docs/tech-spec.md#known-limitations) for details

## Requirements

- C++17 compatible compiler
- CMake 3.14+
- Dependencies (automatically fetched):
  - [immer](https://github.com/arximboldi/immer) v0.8.1
  - [Catch2](https://github.com/catchorg/Catch2) v3.4.0 (for tests)
  - [Google Benchmark](https://github.com/google/benchmark) v1.8.3 (optional)

## Contributing

Contributions are welcome! Please feel free to submit issues and pull requests.

## License

This project is licensed under the Apache License 2.0 - see the [LICENSE](LICENSE) file for details.

## Acknowledgments

- Built on top of [immer](https://github.com/arximboldi/immer) by Juan Pedro Bolivar Puente
- Inspired by functional programming concepts from Clojure and Haskell
- Part of the [lloyal-ai](https://github.com/lloyal-ai) ecosystem