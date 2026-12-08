# immer-zipper v2.0

[![C++](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![CMake](https://img.shields.io/badge/CMake-3.16+-blue.svg)](https://cmake.org)

Unified zipper for immutable tree navigation, editing, branching, and snapshots. Built on [immer](https://github.com/arximboldi/immer) persistent data structures.

## ✨ Features

- 🚀 **Fast Navigation** - Constant-time navigation between adjacent nodes
- 🔒 **Memory Safe** - Exception-safe RAII patterns and bounded stack usage
- ⚡ **Transient Overlays** - Batch edits with deferred commit for performance
- 🌳 **Branching** - Branch creation and switching via structural sharing
- ⏰ **Differential Snapshots** - Ring buffer with 100-snapshot capacity and time-travel
- 🎯 **Focus Preservation** - Automatic focus tracking through edit operations
- 📜 **History APIs** - Audit trails, snapshot peeking, and semantic diff operations

## 📦 Building

```bash
# Production build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Build with benchmarks
cmake -B build -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON
cmake --build build

# Development build with tests
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DZIPPER_BUILD_TESTS=ON
cmake --build build
```

**Requirements**: C++20, CMake 3.16+, [immer](https://github.com/arximboldi/immer), [lloyal::InlinedVector](https://github.com/lloyal-ai/inlined-vector)

## 🚀 Quick Start

```cpp
#include "zipper/zipper.hpp"
#include <iostream>

struct TestNode {
    int value;
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children;

    TestNode(int v = 0) : value(v) {}

    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

int main() {
    using TestHandle = immer::box<TestNode, imz::HotPathMP>;
    using TestZipper = imz::Zipper<TestNode>;

    TestNode root_node(42);
    TestHandle root_handle(root_node);
    TestZipper zipper(root_handle);

    std::cout << "Root value: " << zipper.focus().value << std::endl;

    TestHandle child1(TestNode(100));
    TestHandle child2(TestNode(200));

    zipper.begin_overlay()
           .append_child(child1)
           .append_child(child2)
           .commit();

    std::cout << "Children count: " << zipper.focus().children.size() << std::endl;

    zipper = zipper.down(0);
    std::cout << "First child value: " << zipper.focus().value << std::endl;

    zipper = zipper.up();
    return 0;
}
```

## 🏗️ Core Architecture

### Unified Zipper Design

immer-zipper v2.0 provides a unified zipper that combines navigation, editing, branching, and snapshots in a single API:

```cpp
imz::Zipper<Node> zipper(root);

// Navigation
zipper = zipper.down(0).up().left().right();

// Transient editing
zipper.begin_overlay()
      .insert_child(1, new_node)
      .remove_child(2)
      .with_focus(modified_node)
      .commit();

// Branching
auto feature_branch = zipper.branch("feature");
feature_branch.checkout("main");

// Snapshots and history
uint64_t snapshot_id = zipper.snapshot();
zipper.restore(snapshot_id);
auto snapshots = zipper.list_snapshots(imz::Order::Desc);
auto previous_state = zipper.snapshot_root(snapshot_id);
```

## 🌳 Branching & Git-like Workflows

```cpp
// Create and switch branches
auto main_zipper = zipper;
auto feature_zipper = zipper.branch("feature");

// Work on feature branch
feature_zipper.begin_overlay()
              .append_child(feature_node)
              .commit();

// Switch back to main
bool success = feature_zipper.checkout("main");
assert(feature_zipper.current_branch() == "main");

// Branch metadata
std::cout << "Branches: " << zipper.branch_count() << std::endl;
std::cout << "Has feature: " << zipper.has_branch("feature") << std::endl;
```

## ⏰ Differential Snapshots & Time Travel

```cpp
// Create snapshots at key points
uint64_t before_edit = zipper.snapshot();

zipper.begin_overlay().append_child(risky_node).commit();
uint64_t after_edit = zipper.snapshot();

// Ring buffer automatically evicts old snapshots
std::cout << "Snapshots: " << zipper.snapshot_count() << std::endl;
std::cout << "Oldest ID: " << zipper.oldest_snapshot_id() << std::endl;
std::cout << "Newest ID: " << zipper.newest_snapshot_id() << std::endl;

// Restore a snapshot
bool restored = zipper.restore(before_edit);
assert(restored && "Should restore to valid snapshot");
```

## 📜 History APIs

```cpp
// Audit and analytics
auto snapshots = zipper.list_snapshots(imz::Order::Desc); // Newest first
for (const auto& snap : snapshots) {
    std::cout << "Commit " << snap.commit_id
              << " @ " << snap.branch_name
              << " (diff: " << (snap.has_diff ? "yes" : "no") << ")" << std::endl;
}

auto previous_root = zipper.snapshot_root(latest_snapshot_id);
if (previous_root && validate_decrement(current.value, previous_root->get().value)) {
    reward_points += 10;
}

auto diff_deltas = zipper.diff_between(checkpoint_id, current_id);
for (const auto& delta : diff_deltas) {
    analyze_semantic_change(delta);
}

// Map a commit ID to a snapshot
if (auto snap_meta = zipper.get_snapshot_meta(commit_id)) {
    uint64_t problem_snapshot = snap_meta->snapshot_id;
    auto baseline = zipper.snapshot_root(baseline_snapshot_id);
    auto problem = zipper.snapshot_root(problem_snapshot);

    diagnose_regression(baseline->get(), problem->get());
}
```

## 📊 Benchmarks

All numbers from production benchmarks on Apple M2 Pro:

### Navigation

- **down/up/left/right**: 256-269 ns (3.7-3.9M ops/sec)
- **Zero allocations**: Guaranteed for depth ≤64
- **Memory sharing**: 99.9%+ structural sharing preserved

### Focus Preservation

- **Path rebuild**: ~0.054 μs per level
- **Commit performance**: 71-99 μs for complex operations
- **Complexity scaling**: O(N log N) as expected
- **Hot path operations**: 1.4-10 μs for up to 63 elements

### Edit Operations

- **Transient overlay**: ~200 ns per operation (deferred)
- **Commit with rebuild**: 312-604 ns depending on tree size
- **Structural sharing**: 98.36%+ preservation after edits

### History Operations

- **Snapshot creation**: 0.3-0.5 μs per snapshot (with/without diff)
- **State peek**: `snapshot_root()` zero-copy access via structural sharing
- **Diff computation**: ~18 μs for tree diffing between states
- **Audit listing**: O(n) ring buffer traversal with configurable ordering

### Memory Efficiency

- **Zipper instance**: ~9KB (mostly 100-snapshot ring buffer)
- **Structural sharing**: 95%+ node reuse across branches
- **Ring buffer**: Bounded memory with automatic eviction

## 🧪 Testing

```bash
cmake --build build && cd build
./test_navigation_boundaries
./test_overlay_operations
./test_focus_preservation_comprehensive
./test_branching_operations
./test_snapshot_ring
./test_history_operations
```

## 🎯 Integration Example

```cpp
// Micro-beam speculation
for (const auto& token : candidates) {
    auto candidate_zipper = session.branch(token.id);
    candidate_zipper.begin_overlay()
                    .append_child(token)
                    .commit();

    auto l1_score = validate_l1(candidate_zipper);
    auto l2_score = validate_l2(candidate_zipper);

    scores[token.id] = l1_score + l2_score;
}

// Commit the winner and discard other branches
auto winner_id = select_best_candidate(scores);
session.checkout(winner_id);
```

## 📚 Documentation

- [API Reference](docs/public/API.md) - Public API documentation

## 🤝 Development Workflow

```bash
# Run correctness tests
cmake --build build && cd build
./test_navigation_boundaries
./test_overlay_operations
./test_focus_preservation_comprehensive
./test_branching_operations
./test_snapshot_ring
./test_history_operations

# Run benchmarks in Release mode
cmake -B build -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON
cmake --build build && cd build
./bench_focus_preservation_overhead
./bench_navigation
```

## 🙏 Acknowledgments

- Built on [immer](https://github.com/arximboldi/immer) by Juan Pedro Bolívar Puente
- Uses [lloyal::InlinedVector](https://github.com/lloyal-ai/inlined-vector) for optimized small-buffer containers
