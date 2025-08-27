# immer-zipper

[![CI](https://github.com/lloyal-ai/immer-zipper/actions/workflows/ci.yml/badge.svg)](https://github.com/lloyal-ai/immer-zipper/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/lloyal-ai/immer-zipper/branch/main/graph/badge.svg)](https://codecov.io/gh/lloyal-ai/immer-zipper)
[![License](https://img.shields.io/badge/License-Apache%202.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)
[![C++](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![CMake](https://img.shields.io/badge/CMake-3.14+-blue.svg)](https://cmake.org)

High-performance immutable tree navigation and manipulation using the zipper pattern, built on [immer](https://github.com/arximboldi/immer).

## ✨ Features

- 🚀 **Blazing Fast** - O(1) navigation, structural sharing for memory efficiency
- 🔒 **Thread-Safe** - Lock-free concurrent operations with `immer::atom`
- ⚡ **Auto-Commit** - Automatic path rebuilding ensures consistency
- 🔄 **Time Travel** - Built-in undo/redo with history management
- 💾 **Persistence** - Save/load trees with proper serialization
- 🌳 **Branching** - Explore multiple evolution paths simultaneously
- 📊 **Benchmarked** - Extensively tested with trees up to 1M nodes
- 🎯 **Transients** - High-performance batch operations with deferred rebuilds

## 📦 Installation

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

Requirements: C++17+, CMake 3.14+, [immer](https://github.com/arximboldi/immer)

## 🔧 Building

```bash
# Quick build for production use
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Build with tests and benchmarks (auto-selects Release mode)
cmake -B build_bench -DZIPPER_BUILD_BENCHMARKS=ON
cmake --build build_bench

# Development build with debug symbols
cmake -B build_debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build_debug
```

> ⚠️ **Important**: Always use Release mode for benchmarks. Debug mode causes 10-100x slower performance.

See [Build Configuration Guide](docs/build-configurations.md) for detailed options including sanitizers, coverage, and more.

## 💻 Quick Start

```cpp
#include <zipper/core/zipper.hpp>

// Define your tree node
struct Node {
    int value;
    immer::vector<std::shared_ptr<Node>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto c) const { return Node{value, c}; }
};

// Configure zipper for your node type
namespace zipper {
template<>
struct NodeModel<Node> {
    using handle = std::shared_ptr<Node>;
    using children_type = immer::vector<handle>;
    
    static handle make(const Node& n) {
        return std::make_shared<Node>(n);
    }
    
    static const Node& deref(const handle& h) {
        return *h;
    }
};
}

int main() {
    auto root = make_tree();
    zipper::Zipper<Node> z(root);
    
    // Navigate and modify
    z = z.down(0)                    // Focus on first child
         .modify_focus([](auto n) {   // Transform node
             n.value *= 2;
             return n;
         })
         .up();                       // Back to parent
}
```

## 🎯 Core Modules

### Navigation & Modification (`core/zipper.hpp`)

The foundation - immutable tree navigation with automatic path rebuilding:

```cpp
zipper::Zipper<Node> z(root);

// Navigate in any direction - O(1)
z = z.down(0).right().up();

// Modifications rebuild path to root - O(depth)
z = z.modify_focus([](auto n) { 
    n.value += 10; 
    return n; 
});

// Insert/remove children
z = z.insert_child(make_node(42))
     .remove_child(0);
```

### Time Travel (`core/history.hpp`)

Built-in undo/redo with configurable history size:

```cpp
zipper::History<Zipper<Node>> history(z, 100);  // Keep 100 states

history.push(z.modify_focus(transform));
auto previous = history.undo();  // Go back
auto next = history.redo();      // Go forward
```

### High-Performance Batch Operations (`modules/transients.hpp`)

Defer rebuilds for massive performance gains:

```cpp
#include <zipper/modules/transients.hpp>

auto txn = zipper::make_transient(z);
txn.begin_transaction();

// Batch operations - no rebuilds yet!
for (int i = 0; i < 1000; ++i) {
    txn.append_child(make_node(i));  // O(1) each
}
txn.modify_focus(transform);
txn.filter_children(predicate);

// Single rebuild on commit
z = txn.commit();  // O(depth) once
```

**Performance**: 2.57x faster for batch operations, 1.53x for speculation loops

### Persistence (`modules/persistence.hpp`)

Save and load entire trees with proper serialization:

```cpp
#include <zipper/modules/persistence.hpp>

// Save to disk
zipper::SimplePersistence<Zipper<Node>>::save(z, "tree.dat", "session1");

// Load from disk
auto loaded = zipper::SimplePersistence<Zipper<Node>>::load("tree.dat");

// JSON format for debugging
zipper::SimplePersistence<Zipper<Node>>::save_json(z, "tree.json");
```

### Differential Snapshots (`modules/snapshots.hpp`)

Efficient snapshot management with structural sharing:

```cpp
#include <zipper/modules/snapshots.hpp>

zipper::SnapshotManager<Zipper<Node>> snapshots;

// Create snapshots
auto id1 = snapshots.snapshot(z, "before changes");
z = z.modify_focus(risky_operation);
auto id2 = snapshots.snapshot(z, "after changes");

// Restore if needed
z = snapshots.restore(id1);

// Analyze differences
auto diff = snapshots.diff(id1, id2);
std::cout << "Nodes changed: " << diff.nodes_changed << "\n";
std::cout << "Memory shared: " << diff.shared_ratio << "%\n";
```

### Branching & Counterfactuals (`modules/branching.hpp`)

Git-like branching for exploring multiple paths:

```cpp
#include <zipper/modules/branching.hpp>

zipper::BranchingZipper<Zipper<Node>> branches(z);

// Create branches
branches.create_branch("feature1");
branches.checkout("feature1");
branches.commit(z.modify_focus(transform1), "Added feature 1");

branches.create_branch("feature2");
branches.checkout("feature2");
branches.commit(z.modify_focus(transform2), "Added feature 2");

// Merge branches
branches.checkout("main");
auto merged = branches.merge("feature1");

// Cherry-pick commits
branches.cherry_pick("commit_id_from_feature2");
```

## 🔒 Thread Safety

Use `immer::atom` for lock-free concurrent access:

```cpp
#include <immer/atom.hpp>

// Thread-safe shared zipper
immer::atom<immer::box<Zipper<Node>>> shared_zipper{
    immer::box<Zipper<Node>>(initial_tree)
};

// Safe concurrent update (may retry on contention)
shared_zipper.update([](auto z) {
    // Must be pure - no side effects!
    return immer::box<Zipper<Node>>(
        z->down(0).modify_focus(transform)
    );
});
```

See [Thread Safety Guide](docs/guides/thread-safety.md) for details.

## 🎯 Use Cases

### Calibrate Integration

Designed for real-time semantic validation during LLM decoding:

```cpp
// Micro-beam speculation with L1/L2 validators
auto txn = make_transient(session);
txn.begin_transaction();

for (const auto& token : candidates) {
    txn.append_child(token);         // O(1) speculation
    auto l1 = validate_l1(txn);      // ~10μs budget
    auto l2 = validate_l2(txn);      // ≤300μs budget
}

session = txn.commit();  // Single rebuild for winner
```

### Other Applications

- **Compilers**: AST transformation with undo/redo
- **Text Editors**: Document trees with time travel
- **Game Engines**: Scene graph management with snapshots
- **Configuration**: Nested config with version control
- **Data Processing**: Functional transformations on hierarchical data

## 📊 Performance

### Operation Complexity

| Operation | Complexity | Notes |
|-----------|------------|-------|
| Navigation (up/down/left/right) | O(1) | Constant time movement |
| Modify focus | O(depth) | Rebuilds path to root |
| Insert/remove child | O(depth + n) | n = children count |
| Transient append | O(1) | Until commit |
| Transient commit | O(depth) | Single rebuild |
| Snapshot | O(1) | Structural sharing |
| Restore | O(1) | Reference swap |

### Benchmarks

On Apple M2 Pro (16GB):
- Navigation: 13-20M ops/sec
- Modification: ~2μs for 1M node trees
- Memory sharing: ~95% between versions
- Batch operations: 2.57x speedup with transients

## 📚 Documentation

- [Build Configuration Guide](docs/build-configurations.md) - Build types, options, and workflows
- [Thread Safety Guide](docs/guides/thread-safety.md)
- [Transients Design](docs/transients-design.md)
- [Transients User Guide](docs/modules/transients.md)

## 🤝 Contributing

Contributions welcome! Please ensure:
- Tests pass: `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build`
- Performance benchmarks run in Release mode: `cmake -B build_bench -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON`
- Documentation updated for API changes
- See [Build Configuration Guide](docs/build-configurations.md) for build options

## 📄 License

Apache 2.0 - See [LICENSE](LICENSE) for details.

## 🙏 Acknowledgments

Built on [immer](https://github.com/arximboldi/immer) by Juan Pedro Bolívar Puente.