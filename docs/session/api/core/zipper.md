# ImmerZipper API Reference

## Synopsis

```cpp
namespace zipper {
template<typename Node>
class ImmerZipper;
}
```

The `ImmerZipper` facade provides a unified interface for tree navigation and manipulation with integrated patterns.

## Construction

```cpp
// Create from root node
static ImmerZipper from_root(handle root, size_t history_size = 100);
```

### Example
```cpp
auto root = make_node(/* ... */);
auto session = zipper::ImmerZipper<MyNode>::from_root(root);
```

## Important: Session Semantics

**ImmerZipper is a shared mutable session handle**, not a pure immutable value:

```cpp
auto session1 = ImmerZipper<Node>::from_root(root);
auto session2 = session1;  // SHARES the same underlying state!

session2 = session2.modify_focus(transform);
// Both session1 and session2 see the change!
```

## Navigation Operations

### Basic Movement

```cpp
ImmerZipper up() const;           // Move to parent
ImmerZipper down(size_t i = 0) const;  // Move to child
ImmerZipper left() const;         // Move to previous sibling  
ImmerZipper right() const;        // Move to next sibling
ImmerZipper to_root() const;      // Jump to root position
```

### Navigation Queries

```cpp
bool can_up() const;    // Has parent?
bool can_down() const;  // Has children?
bool can_left() const;  // Has previous sibling?
bool can_right() const; // Has next sibling?

size_t depth() const;   // Distance from root
```

## Modification Operations

### Node Operations

```cpp
// Modify current focus
template<typename Fn>
ImmerZipper modify_focus(Fn&& f) const;

// Replace current focus  
ImmerZipper replace_focus(const node_type& new_node) const;
```

### Child Operations

```cpp
// Insert operations
ImmerZipper insert_child(handle h) const;                    // Append
ImmerZipper insert_child(size_t idx, handle h) const;        // At position

// Remove operations
ImmerZipper remove_child(size_t idx) const;
```

## Fork Methods (Isolation)

**Critical for getting independent state:**

```cpp
// Get immutable value for pure computation
Zipper<Node> fork_value() const;

// Create independent session with own SharedState
ImmerZipper fork_session() const;

// Document shared intent
ImmerZipper share() const;  // Returns copy with same SharedState
```

### Fork Example
```cpp
// Pure computation on value
auto value = session.fork_value();
auto modified = value.down().modify_focus(transform);
// session unchanged

// Independent session
auto isolated = session.fork_session();
isolated = isolated.modify_focus(experiment);
// session unchanged
```

## Access Methods

```cpp
// Get focused node value (safe copy)
node_type focus_value() const;

// Get focused node handle
handle focus_handle() const;

// Get root of tree
handle root() const;

// Get current immutable zipper
Zipper<Node> current() const;
```

## Version Tracking

```cpp
// Get current version number
uint64_t version() const;

// Block until version changes or timeout
template<typename Duration>
std::optional<Zipper<Node>> wait_for_change(
    uint64_t last_version, 
    Duration timeout
) const;
```

## History Operations

```cpp
// Navigate history - returns optional since operation may fail
std::optional<ImmerZipper> undo() const;
std::optional<ImmerZipper> redo() const;
std::optional<ImmerZipper> goto_state(size_t index) const;

// Query history
bool can_undo() const;
bool can_redo() const;
size_t history_size() const;
size_t history_index() const;

// Clear history
ImmerZipper clear_history() const;
```

## Snapshot Operations

```cpp
// Create snapshots - returns string ID
std::string snapshot(const std::string& description = "") const;
std::string incremental_snapshot(const std::string& description = "") const;

// Restore from snapshot - returns bool for success
bool restore(const std::string& snapshot_id) const;

// List snapshots
std::vector<typename SnapshotManager<Z>::SnapshotMeta> list_snapshots() const;

// Compare snapshots
std::optional<typename SnapshotManager<Z>::SnapshotDiff> diff_snapshots(
    const std::string& from_id,
    const std::string& to_id
) const;
```

## Branch Operations

```cpp
// Create and manage branches
void create_branch(const std::string& name) const;
bool checkout(const std::string& name) const;  // Returns success
std::vector<std::string> list_branches() const;
bool delete_branch(const std::string& name) const;  // Returns success
std::string current_branch() const;
```

## Batch Operations

```cpp
// Batch modifications using transients - fn receives TransientZipper&
template<typename BatchFn>
ImmerZipper batch_modify(BatchFn&& fn) const;

// Modify all nodes matching predicate
template<typename Pred, typename Fn>
ImmerZipper modify_all(Pred&& predicate, Fn&& transform) const;

// Convenience method for batch child operations
template<typename Fn>
ImmerZipper modify_children(Fn&& fn) const;
```

## Advanced Operations

```cpp
// Apply function to underlying zipper
template<typename Op>
ImmerZipper apply_(Op&& op) const;

// Update with new zipper value
template<typename Fn>
ImmerZipper update(Fn&& fn) const;

// Best-of selection
template<typename Gen, typename Score>
ImmerZipper best_of(Gen&& generator, Score&& scorer) const;
```

## Batch Helper Functions

These are included via `#include <zipper/zipper.hpp>`:

```cpp
namespace zipper {

// Execute operations in value space (3x faster in loops)
template<typename T, typename Op>
ImmerZipper<T> value_mode(const ImmerZipper<T>& session, Op&& op);

// Batch multiple modifications
template<typename T, typename... Fns>
ImmerZipper<T> batch_modify(const ImmerZipper<T>& session, Fns&&... fns);

// Navigate to path efficiently
template<typename T>
ImmerZipper<T> navigate_to_path(const ImmerZipper<T>& session, 
                                const std::vector<size_t>& path);

// Batch child operations
template<typename T>
ImmerZipper<T> batch_child_ops(const ImmerZipper<T>& session,
                               const std::vector<ChildOp<T>>& ops);
}
```

### Batch Helpers Example
```cpp
// 3x faster in tight loops
session = zipper::value_mode(session, [](auto z) {
    return z.down(0)
            .modify_focus(transform1)
            .right()
            .modify_focus(transform2);
});

// Multiple modifications with single rebuild
session = zipper::batch_modify(session,
    [](auto& n) { n.value *= 2; },
    [](auto& n) { n.label = "modified"; }
);
```

## Performance Characteristics

| Operation | Complexity | Notes |
|-----------|------------|-------|
| Navigation | O(1) | All directions |
| Modification | O(depth) | Rebuilds to root |
| Fork value | O(1) | Returns reference |
| Fork session | O(1) | New SharedState |
| Version check | O(1) | Atomic read |
| History ops | O(1) | Vector indexed |
| Batch modify | O(n) amortized | Uses transients |

## Memory Management

- Uses immer's structural sharing (~95% shared)
- SharedState is reference counted via `shared_ptr`
- History has configurable sliding window
- Snapshots use differential storage

## Thread Safety

**All operations are thread-safe** through internal synchronization:
- Single mutex protects SharedState
- Condition variable for wait notifications
- Version tracking via atomic counter

## Complete Example

```cpp
#include <zipper/zipper.hpp>

struct Node {
    int value;
    immer::vector<immer::box<Node>> children_;
    
    auto children() const { return children_; }
    Node with_children(auto ch) const { return {value, ch}; }
};

namespace zipper {
template<> struct NodeModel<Node> {
    using handle = immer::box<Node>;
    using children_type = immer::vector<handle>;
    static handle make(Node n) { return immer::box<Node>(n); }
};
}

int main() {
    // Create session
    auto root = make_tree();
    auto session = zipper::ImmerZipper<Node>::from_root(root);
    
    // Navigate and modify (shared state)
    session = session.down(0)
                     .modify_focus([](auto n) { 
                         n.value *= 2; 
                         return n; 
                     })
                     .up();
    
    // Fork for isolation
    auto isolated = session.fork_session();
    isolated = isolated.modify_focus([](auto n) {
        n.value = 999;
        return n;
    });
    // session unaffected
    
    // Batch operations for performance
    session = zipper::value_mode(session, [](auto z) {
        return z.down(0).modify_focus(transform).up();
    });
    
    // History (undo/redo return optional)
    auto before = session;
    session = session.modify_focus(change);
    if (auto undone = session.undo()) {
        session = *undone;  // Back to before
    }
    
    // Snapshots
    std::string snap = session.snapshot("checkpoint");
    session = session.modify_focus(risky_change);
    if (failed) {
        if (session.restore(snap)) {
            // Successfully restored
        }
    }
}
```

## See Also

- [Facade Usage Guide](../../facade_usage.md) - Detailed usage patterns
- [Session Handle Architecture](../../session-handle.md) - Design rationale
- [Batch Helpers](../../batch-helpers.md) - Performance optimization
- [Migration Guide](../../migration-guide.md) - Upgrading from core zipper
- [Performance Benchmarks](../../PERFORMANCE.md) - Measured improvements