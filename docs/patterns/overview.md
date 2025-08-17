# Advanced Patterns Overview

immer-zipper provides seven powerful patterns for advanced tree manipulation scenarios. Each pattern is optional and can be enabled independently based on your needs.

## Available Patterns

### 🔄 [Pattern 1: Core Zipper](../user-guide/basic-navigation.md)
**Always Available** | `zipper/core/zipper.hpp`

The foundation - immutable tree navigation with auto-commit semantics.

**Use When:**
- You need basic tree navigation and modification
- Working with immutable data structures
- Building other patterns on top

**Key Features:**
- O(1) navigation operations
- Automatic path rebuilding on modifications
- Structural sharing for memory efficiency

---

### ⏮️ [Pattern 2: Time-Travel History](history-undo-redo.md)
**Module:** `zipper/core/history.hpp`

Undo/redo functionality with configurable history management.

**Use When:**
- Building editors or interactive applications
- Need to revert changes
- Want to track state evolution

**Key Features:**
- Sliding window history with max size
- Undo/redo operations
- Jump to specific history state
- History compaction

---

### 💾 [Pattern 3: Persistent Serialization](serialization.md)
**Module:** `zipper/modules/serialization.hpp` | **Requires:** cereal

Save and load tree state with automatic deduplication.

**Use When:**
- Need to persist tree state to disk
- Sending trees over network
- Creating checkpoints
- Implementing save/load functionality

**Key Features:**
- Node deduplication
- Collision-resistant interning
- Schema versioning
- Structural sharing preservation

---

### 📸 [Pattern 4: Differential Snapshots](snapshots.md)
**Module:** `zipper/modules/snapshots.hpp`

Efficient state snapshots with delta compression.

**Use When:**
- Need multiple save points
- Want to track changes over time
- Implementing version control-like features
- Memory-efficient state management

**Key Features:**
- Delta-based storage
- Named snapshots with metadata
- Automatic compaction
- Compute diffs between snapshots

---

### ⚡ [Pattern 5: Batch Operations](batch-operations.md)
**Module:** `zipper/modules/transients.hpp`

High-performance batch modifications using transients.

**Use When:**
- Performing many modifications at once
- Building trees from scratch
- Bulk updates to children
- Performance-critical modifications

**Key Features:**
- Transaction-based API
- Amortized O(1) operations
- Bulk child operations (map, filter, sort)
- Commit/rollback semantics

---

### 🔒 [Pattern 6: Thread-Safe Operations](concurrency.md)
**Module:** `zipper/modules/concurrency.hpp`

Lock-free concurrent access to shared trees.

**Use When:**
- Multiple threads need to read/write trees
- Building concurrent applications
- Need thread-safe state management
- Implementing parallel algorithms

**Key Features:**
- Lock-free operations
- Optimistic concurrency control
- Conflict resolution strategies
- Performance metrics

---

### 🌳 [Pattern 7: Counterfactual Branching](branching.md)
**Module:** `zipper/modules/branching.hpp`

Explore multiple tree evolution paths simultaneously.

**Use When:**
- Implementing "what-if" scenarios
- A/B testing different approaches
- Building version control systems
- Game AI decision trees

**Key Features:**
- Git-like branching model
- Merge and rebase operations
- Cherry-pick changes
- Branch history tracking

## Choosing the Right Pattern

### For Basic Usage
Start with the **Core Zipper** (Pattern 1). It's always available and provides all fundamental operations.

### For Interactive Applications
Add **History** (Pattern 2) for undo/redo functionality.

### For Persistence
Choose between:
- **Serialization** (Pattern 3) for simple save/load
- **Snapshots** (Pattern 4) for multiple save points with deltas

### For Performance
Use **Transients** (Pattern 5) when making many modifications.

### For Concurrent Access
Enable **Concurrency** (Pattern 6) for thread-safe operations.

### For Complex Workflows
Implement **Branching** (Pattern 7) for exploring alternatives.

## Combining Patterns

Patterns can be combined for powerful functionality:

### Editor with Save/Load
```cpp
// Combine History + Serialization
History<Zipper> history;
PersistentZipper<Zipper> persistent;

// Edit with history
history.push(zipper.modify_focus(edit));

// Save current state
persistent.save("document.dat");

// Can still undo after save
auto previous = history.undo();
```

### Concurrent Editor with Snapshots
```cpp
// Combine Concurrency + Snapshots + History
ConcurrentZipper<Zipper> concurrent(initial);
SnapshotManager<Zipper> snapshots;
History<Zipper> history;

// Multiple threads can edit
auto result = concurrent.update([](auto z) {
    return z.modify_focus(transform);
});

// Create snapshot of current state
snapshots.create_snapshot(result.value, "checkpoint");

// Track in history
history.push(result.value);
```

### Experimental Branches with Batch Ops
```cpp
// Combine Branching + Transients
BranchingZipper<Zipper> branching(initial);
branching.create_branch("experiment");

// Batch modifications on branch
auto transient = make_transient(branching.current());
auto result = transient
    .begin_transaction()
    .insert_children(many_children)
    .filter_children(predicate)
    .commit();

branching.commit(result, "Bulk update");
```

## Performance Characteristics

| Pattern | Navigation | Modification | Memory | Thread-Safe |
|---------|------------|--------------|---------|-------------|
| Core Zipper | O(1) | O(depth) | Shared | No |
| History | O(1) | O(1) | Sliding window | No |
| Serialization | N/A | N/A | Deduplicated | No |
| Snapshots | O(1) | O(delta) | Delta compressed | No |
| Transients | O(1) | O(1) amortized | Temporary | No |
| Concurrency | O(1) | O(depth) + CAS | Shared | Yes |
| Branching | O(1) | O(depth) | Per branch | No |

## Module Dependencies

```
Core (always available)
  ├── History (built on core)
  ├── Serialization (requires cereal)
  ├── Snapshots
  ├── Transients
  ├── Concurrency (requires thread-safe memory)
  └── Branching
```

## Configuration Example

Enable specific patterns in your CMake:

```cmake
target_link_libraries(your_app PRIVATE
    immer-zipper::core         # Always needed
    immer-zipper::concurrency  # For thread safety
    immer-zipper::snapshots    # For snapshots
)

target_compile_definitions(your_app PRIVATE
    ZIPPER_WITH_CONCURRENCY=1
    ZIPPER_WITH_SNAPSHOTS=1
)
```

## Next Steps

- Start with [Basic Navigation](../user-guide/basic-navigation.md)
- Learn each pattern in detail (links above)
- See [API Reference](../api/core/zipper.md) for complete documentation
- Browse [Examples](https://github.com/lloyal-ai/immer-zipper/tree/main/examples)