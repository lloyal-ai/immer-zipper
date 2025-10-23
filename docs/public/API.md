# immer-zipper v2.0 API Reference

Complete documentation for all public APIs in the unified zipper interface.

```cpp
#include "zipper/zipper.hpp"
```

## Table of Contents

- [Core Types](#core-types)
- [Navigation API](#navigation-api)
- [Editing Operations](#editing-operations)
- [Branching System](#branching-system)
- [Snapshot System](#snapshot-system)
- [History Enablers](#history-enablers)
- [State Inspection](#state-inspection)
- [Exception Handling](#exception-handling)

## Core Types

### `imz::Zipper<T>`

The main zipper class providing unified tree navigation, editing, branching, and history.

```cpp
template<typename T>
class Zipper {
    using handle = immer::box<T, HotPathMP>;
    using children_container = immer::flex_vector<handle, HotPathMP>;
    // ...
};
```

### Memory Policy

```cpp
// Recommended memory policy for performance-critical paths
using HotPathMP = immer::default_heap_policy;
```

### Supporting Types

```cpp
// Snapshot metadata for history operations
struct SnapshotMeta {
    uint64_t snapshot_id;
    uint64_t commit_id; 
    std::string branch_name;
    bool has_diff;
};

// Ordering control for history operations
enum class Order { 
    Asc,  // Chronological (oldest first)
    Desc  // Reverse chronological (newest first) 
};

// Focus preservation policies
enum class FocusPolicy { 
    Nearest, // Move to nearest valid position
    Parent   // Move to parent when focus invalid
};
```

## Navigation API

### Basic Navigation

#### `down(size_t index)`
Navigate down to child at specified index.

```cpp
auto child_zipper = zipper.down(0);  // Navigate to first child
```

- **Complexity**: O(1)
- **Performance**: ~256-269 ns
- **Returns**: New zipper focused on child
- **Preconditions**: `index < focus().children.size()`

#### `up()`
Navigate up to parent node.

```cpp
auto parent_zipper = child_zipper.up();
```

- **Complexity**: O(1) 
- **Performance**: ~256-269 ns
- **Returns**: New zipper focused on parent
- **Preconditions**: Not at root (depth > 0)

#### `left()` / `right()`
Navigate to previous/next sibling.

```cpp
auto prev_zipper = zipper.left();
auto next_zipper = zipper.right();
```

- **Complexity**: O(1)
- **Performance**: ~256-269 ns
- **Returns**: New zipper focused on sibling
- **Preconditions**: Has previous/next sibling

### Navigation Queries

#### `can_go_up()` / `can_go_down()` / `can_go_left()` / `can_go_right()`
Check if navigation is possible.

```cpp
if (zipper.can_go_down()) {
    zipper = zipper.down(0);
}
```

- **Complexity**: O(1)
- **Returns**: `bool`

#### `depth()`
Get current navigation depth.

```cpp
size_t current_depth = zipper.depth();  // 0 = root
```

- **Complexity**: O(1) with InlinedVector optimization
- **Returns**: `size_t` depth from root

## Editing Operations

### Transient Overlay System

#### `begin_overlay()`
Start a transient editing session with deferred commit.

```cpp
zipper.begin_overlay()
      .append_child(child1)
      .insert_child(1, child2)
      .remove_child(0)
      .commit();
```

- **Performance**: ~200 ns per operation (deferred)
- **Pattern**: Fluent API for chaining operations
- **Commit Required**: Must call `commit()` to persist changes

### Child Operations

#### `append_child(handle child)`
Add child to end of children list.

```cpp
auto new_child = immer::box<TestNode, HotPathMP>(TestNode(42));
zipper.append_child(new_child);
```

#### `insert_child(size_t index, handle child)`
Insert child at specified position.

```cpp
zipper.insert_child(1, new_child);  // Insert at position 1
```

#### `remove_child(size_t index)`
Remove child at specified position.

```cpp
zipper.remove_child(0);  // Remove first child
```

#### `with_focus(const T& new_value)`
Replace the focused node's value.

```cpp
zipper.with_focus(TestNode(999));  // Update current node
```

### Commit Operations

#### `commit()`
Persist all overlay changes with focus preservation.

```cpp
zipper.commit();  // O(d) complexity where d = depth
```

- **Complexity**: O(d) for ancestor rebuild
- **Performance**: 71-99 μs for complex operations
- **Focus Preservation**: Automatic with configurable policy
- **Exception Safety**: Strong guarantee

## Branching System

### Branch Management

#### `branch(const std::string& name)`
Create new branch from current state.

```cpp
auto feature_branch = zipper.branch("feature");
```

- **Complexity**: O(1) via structural sharing
- **Returns**: New zipper on the created branch
- **Memory**: 95%+ structural sharing preserved

#### `checkout(const std::string& name)`
Switch to existing branch.

```cpp
bool success = zipper.checkout("main");
```

- **Returns**: `bool` indicating success
- **Side Effect**: Updates current zipper state
- **Performance**: O(1) branch switching

### Branch Queries

#### `current_branch()`
Get current branch name.

```cpp
std::string branch = zipper.current_branch();
```

#### `branch_count()`
Get total number of branches.

```cpp
size_t count = zipper.branch_count();
```

#### `has_branch(const std::string& name)`
Check if branch exists.

```cpp
if (zipper.has_branch("feature")) {
    zipper.checkout("feature");
}
```

## Snapshot System

### Snapshot Creation

#### `snapshot()`
Create full snapshot with differential storage.

```cpp
uint64_t snapshot_id = zipper.snapshot();
```

- **Performance**: ~0.49 μs per snapshot
- **Storage**: Differential with structural sharing
- **Capacity**: 100-snapshot ring buffer
- **Returns**: Unique snapshot ID

#### `snapshot_without_diff()`
Create lightweight snapshot without diff computation.

```cpp  
uint64_t snapshot_id = zipper.snapshot_without_diff();
```

- **Performance**: ~0.3 μs per snapshot
- **Use Case**: High-frequency auto-snapshots
- **Limitation**: No `diff_between()` support

### Snapshot Restoration

#### `restore(uint64_t snapshot_id)`
Time-travel to previous snapshot.

```cpp
bool restored = zipper.restore(snapshot_id);
if (restored) {
    // Successfully restored to snapshot state
}
```

- **Returns**: `bool` indicating success
- **Side Effect**: Updates current zipper state
- **Focus**: May reset to root for safety

### Snapshot Queries

#### `snapshot_count()`
Get number of retained snapshots.

```cpp
size_t count = zipper.snapshot_count();  // ≤ 100
```

#### `oldest_snapshot_id()` / `newest_snapshot_id()`
Get boundary snapshot IDs.

```cpp
uint64_t oldest = zipper.oldest_snapshot_id();
uint64_t newest = zipper.newest_snapshot_id();
```

## History Enablers

*Comprehensive audit trail APIs designed for CalSession L1 validators and CalMap semantic analysis.*

### Audit & Analytics

#### `list_snapshots(Order order = Order::Asc)`
List all retained snapshots with metadata.

```cpp
// Get chronological audit trail
auto snapshots = zipper.list_snapshots(imz::Order::Asc);

// Get newest-first for analytics
auto recent = zipper.list_snapshots(imz::Order::Desc);

for (const auto& snap : snapshots) {
    std::cout << "Commit " << snap.commit_id 
              << " @ " << snap.branch_name
              << " (diff: " << (snap.has_diff ? "yes" : "no") << ")"
              << std::endl;
}
```

- **Complexity**: O(n) where n = snapshot count
- **Ordering**: Configurable chronological/reverse
- **Use Case**: Analytics pipelines, audit trails

#### `get_snapshot_meta(uint64_t commit_id)`
Map commit ID to snapshot metadata.

```cpp
if (auto meta = zipper.get_snapshot_meta(problem_commit_id)) {
    uint64_t snapshot_id = meta->snapshot_id;
    // Use snapshot_id for further analysis
}
```

- **Returns**: `std::optional<SnapshotMeta>`
- **Use Case**: Incident investigation, commit tracking

### Semantic Operations

#### `snapshot_root(uint64_t snapshot_id)`
Peek at snapshot state without affecting current zipper.

```cpp
auto previous_state = zipper.snapshot_root(latest_snapshot_id);
if (previous_state) {
    // L1 validator pattern - compare states
    if (validate_decrement(current.value, previous_state->get().value)) {
        reward_points += 10;  // Reward decreasing trend
    }
}
```

- **Complexity**: O(1) via structural sharing
- **Returns**: `std::optional<handle>` to root node
- **Use Case**: L1 validators, CalMap analysis
- **Zero-Copy**: No zipper state modification

#### `diff_between(uint64_t from_id, uint64_t to_id)`
Compute structural diff between snapshots.

```cpp
auto diff_deltas = zipper.diff_between(baseline_id, current_id);
for (const auto& delta : diff_deltas) {
    analyze_semantic_change(delta);  // Custom CalSession logic
}
```

- **Performance**: ~18 μs for tree diffing
- **Returns**: `immer::vector<Delta>` of changes
- **Use Case**: Semantic analysis, change tracking
- **Graceful**: Handles evicted snapshots

## State Inspection

### Focus Operations

#### `focus()`
Get reference to currently focused node.

```cpp
const TestNode& current = zipper.focus();
std::cout << "Current value: " << current.value << std::endl;
```

- **Complexity**: O(1)
- **Returns**: `const T&` reference
- **Lifetime**: Valid until zipper modification

#### `focus_path_indices()`
Get navigation path from root to focus.

```cpp
auto path = zipper.focus_path_indices();
// path = [2, 1, 0] means root->children[2]->children[1]->children[0]
```

- **Returns**: `std::vector<size_t>`
- **Use Case**: Debugging, state inspection

### Commit Tracking

#### `commit_id()`
Get current commit identifier.

```cpp
uint64_t current_commit = zipper.commit_id();
```

- **Returns**: Monotonically increasing commit ID
- **Persistence**: Survives navigation, not modification

## Exception Handling

### Exception Safety Guarantees

The zipper provides **strong exception safety** for all operations:

- **Navigation**: No-throw guarantee (O(1) operations)
- **Overlay Operations**: Strong guarantee (deferred execution)
- **Commit**: Strong guarantee (atomic ancestor rebuild)
- **Branching**: Strong guarantee (structural sharing)
- **Snapshots**: Strong guarantee (ring buffer management)

### Error Conditions

#### Invalid Navigation
```cpp
// These operations return safely modified zippers or are no-ops:
auto safe_down = zipper.down(999);      // Returns current if invalid
auto safe_up = root_zipper.up();        // Returns current if at root
```

#### Invalid Snapshots
```cpp
bool restored = zipper.restore(999999);  // Returns false
auto root = zipper.snapshot_root(999999); // Returns std::nullopt
```

#### Resource Limits
- **Ring Buffer**: Automatic eviction maintains 100-snapshot capacity
- **Memory Pressure**: Graceful degradation via structural sharing
- **Deep Trees**: InlinedVector optimization for depth ≤ 64

## Performance Characteristics

### Complexity Guarantees

| Operation | Time Complexity | Space Complexity | Performance |
|-----------|----------------|------------------|-------------|
| Navigation | O(1) | O(1) | ~256-269 ns |
| Focus Access | O(1) | O(1) | Immediate |
| Overlay Ops | O(1) deferred | O(k) pending | ~200 ns |
| Commit | O(d) | O(d) | 71-99 μs |
| Branch/Checkout | O(1) | O(1) sharing | ~1 μs |
| Snapshot | O(1) | O(1) sharing | 0.3-0.5 μs |
| Restore | O(1) | O(1) sharing | ~1 μs |
| History List | O(n) | O(n) | Linear |
| Diff Between | O(tree size) | O(changes) | ~18 μs |

### Memory Efficiency

- **Zipper Instance**: ~9KB (100-snapshot ring buffer)
- **Structural Sharing**: 95%+ node reuse across branches
- **Zero Allocations**: Guaranteed for navigation depth ≤ 64
- **Bounded Memory**: Ring buffer prevents unbounded growth

## Usage Patterns

### CalSession L1 Validators

```cpp
// Reward decreasing trend pattern
auto snapshots = zipper.list_snapshots(imz::Order::Desc);
if (snapshots.size() >= 2) {
    auto current_root = zipper.snapshot_root(snapshots[0].snapshot_id);
    auto previous_root = zipper.snapshot_root(snapshots[1].snapshot_id);
    
    if (current_root && previous_root) {
        int current_val = current_root->get().value;
        int previous_val = previous_root->get().value;
        
        if (current_val < previous_val) {
            reward_points += 10;  // Semantic reward
        }
    }
}
```

### Incident Investigation

```cpp
// Map performance issue to snapshot
if (detect_performance_issue()) {
    uint64_t problem_commit = get_current_commit_id();
    
    if (auto meta = zipper.get_snapshot_meta(problem_commit)) {
        auto problem_state = zipper.snapshot_root(meta->snapshot_id);
        auto baseline_state = zipper.snapshot_root(baseline_snapshot_id);
        
        // Compare without affecting current session
        diagnose_regression(baseline_state->get(), problem_state->get());
    }
}
```

### Analytics Pipeline

```cpp
// Comprehensive audit with metadata
auto audit_trail = zipper.list_snapshots(imz::Order::Asc);
for (const auto& snapshot : audit_trail) {
    analytics::record_commit(
        snapshot.commit_id,
        snapshot.branch_name,
        snapshot.has_diff
    );
}

// Compute change velocity
auto recent_changes = zipper.diff_between(
    audit_trail.front().snapshot_id,
    audit_trail.back().snapshot_id
);
double change_rate = recent_changes.size() / audit_trail.size();
```