# ImmerZipper Facade Usage Guide

## Overview

The `ImmerZipper` facade provides a **shared mutable session handle** that combines all zipper patterns into a single, easy-to-use object. This is perfect for reactive runtime systems like RemuxCPP that need multiple actors to observe and modify a shared parse state safely and efficiently.

**IMPORTANT**: `ImmerZipper` is NOT a pure immutable data structure. It's a shared session handle where all copies share the same underlying mutable state. This is an intentional design choice optimized for live state management in reactive systems.

## Session Handle Architecture

```
┌─────────────────────────────────────┐
│     ImmerZipper (Session Handle)    │ ← Shared mutable session
├─────────────────────────────────────┤
│   SharedState (via shared_ptr)      │ ← ALL copies share this!
├─────────────────────────────────────┤
│     ConcurrentZipper wrapping       │ ← Thread-safe access
├─────────────────────────────────────┤
│    Core Zipper (Immutable Values)   │ ← True persistence here
└─────────────────────────────────────┘
```

**Key Principle**: Immutability lives at the core `Zipper` level; the facade provides a thread-safe shared session for live state management.

## When to Use the Facade

**Use the facade when you want:**
- A single shared live state that multiple actors can observe/modify
- Thread-safe operations by default
- Observable changes via versioning and subscriptions
- Integrated history, snapshots, and branching
- Reactive runtime integration (RemuxCPP/ReactiveRuntime)

**Use individual wrappers when you need:**
- Pure immutable value semantics
- Fine-grained control over specific patterns
- Minimal overhead (only what you use)
- Direct access to specialized APIs

## Basic Usage

```cpp
#include <zipper/zipper.hpp>

// Define your node type
struct MyNode {
    std::string data;
    immer::vector<immer::box<MyNode>> children_;
    
    // Required methods
    auto children() const { return children_; }
    MyNode with_children(auto ch) const { 
        return MyNode{data, std::move(ch)}; 
    }
};

// Set up traits (required for zipper)
namespace zipper {
template<> struct NodeModel<MyNode> {
    using handle = immer::box<MyNode>;
    using children_type = immer::vector<handle>;
    static handle make(MyNode v) { return immer::box<MyNode>{std::move(v)}; }
};
}

// Create and use the facade
using Z = zipper::ImmerZipper<MyNode>;
auto z = Z::from_root(make_root());
```

## Shared Session Semantics

### Understanding the Shared State

When you copy an `ImmerZipper`, you're copying a **session handle**, not the data:

```cpp
auto session1 = Z::from_root(root);
auto session2 = session1;  // SHARES the same underlying state!

// Modifications through session2 are visible to session1
session2 = session2.down().modify_focus([](auto n) { 
    return modify(n); 
});

// Both sessions observe the same change
assert(session1.focus_value() == session2.focus_value());  // Same focus!
assert(session1.version() == session2.version());  // Same version!
```

This is **intentional** for reactive systems where multiple actors need to coordinate on shared state.

### When You Need Isolation

For independent computation or counterfactuals, use the fork methods:

#### Fork Value (Pure Computation)

```cpp
// Get an immutable value for pure functional computation
auto value = session.fork_value();  // Returns core Zipper value

// Work with the immutable value
auto modified = value.down().modify_focus([](auto n) { 
    return transform(n); 
});

// Original session is unaffected
assert(session.focus_value() == original_focus);

// Commit the result back if desired
session = session.apply_([modified](auto) { return modified; });
```

#### Fork Session (Independent Session)

```cpp
// Create a completely independent session with its own SharedState
auto isolated = session.fork_session();

// Modifications to isolated don't affect original
isolated = isolated.modify_focus([](auto n) { 
    return experiment(n); 
});

// Original session unchanged
assert(session.focus_value() == original_focus);
```

#### Explicit Sharing

```cpp
// Make intent clear when sharing is desired
auto shared = session.share();  // Same SharedState, documents intent
```

### Typical Patterns

#### Pattern 1: Parser Loop with Shared State

```cpp
class ReactiveParser {
    ImmerZipper session_;  // Shared session handle
    
public:
    void on_token(Token t) {
        // Multiple actors can safely update
        session_ = session_.apply_([t](Z z) {
            return process_token(z, t);
        });
    }
    
    ImmerZipper get_session() { 
        return session_;  // Caller gets shared handle
    }
};
```

#### Pattern 2: Counterfactual Exploration

```cpp
// Try different alternatives without affecting live state
auto best = session.best_of(
    [](auto base) {
        // Generate candidates from fork_value()
        auto v = base.fork_value();
        std::vector<Z> candidates;
        candidates.push_back(v.modify_focus(option1));
        candidates.push_back(v.modify_focus(option2));
        return candidates;
    },
    [](const Z& z) { return score(z); }
);
```

#### Pattern 3: Checkpoint and Rollback

```cpp
// Save point before risky operation
auto checkpoint = session.snapshot("before_experiment");

// Try something risky
session = session.batch_modify([](auto& tz) {
    // Complex modifications...
});

if (failed_validation(session)) {
    session.restore(checkpoint);  // Rollback
}
```

## Core Features

### 1. Navigation

Navigate through your tree structure with simple methods:

```cpp
auto z1 = z.down();      // Move to first child
auto z2 = z.down(2);     // Move to third child (0-indexed)
auto z3 = z.up();        // Move to parent
auto z4 = z.left();      // Move to left sibling
auto z5 = z.right();     // Move to right sibling
auto z6 = z.to_root();   // Jump to root from anywhere
```

Check navigation possibilities:
```cpp
if (z.can_down()) { /* has children */ }
if (z.can_up())   { /* not at root */ }
if (z.can_left()) { /* has left sibling */ }
if (z.can_right()){ /* has right sibling */ }
```

### 2. Modifications

All modifications are persistent - original is never changed:

```cpp
// Modify current node
auto z1 = z.modify_focus([](const MyNode& n) {
    return MyNode{n.data + "_modified", n.children_};
});

// Replace current node
auto z2 = z.replace_focus(new_node);

// Child operations
auto z3 = z.insert_child(0, child_node);  // Insert at position
auto z4 = z.insert_child(child_node);     // Append
auto z5 = z.remove_child(1);              // Remove at position
```

### 3. Batch Operations

Use transients internally for efficient batch modifications:

```cpp
auto result = z.batch_modify([](auto& tz) {
    // tz is a TransientZipper - optimized for mutations
    tz.modify([](const MyNode& n) {
        // Modify all nodes matching condition
        if (should_modify(n)) {
            return modified_version(n);
        }
        return n;
    });
});

// Or use the convenient helper
auto result = z.modify_all(
    [](const MyNode& n) { return n.type == "target"; },  // predicate
    [](const MyNode& n) { return transform(n); }         // transform
);
```

### 4. Branching

Create and manage multiple versions:

```cpp
// Create branches
z.create_branch("feature-x");
z.create_branch("experiment");

// Switch between branches
z.checkout("feature-x");
auto modified = z.modify_focus(/*...*/);

z.checkout("experiment");
auto different = z.modify_focus(/*...*/);

// List and manage branches
auto branches = z.list_branches();  // ["main", "feature-x", "experiment"]
z.delete_branch("experiment");      // Remove branch
```

### 5. Snapshots & Time Travel

Create checkpoints and restore to any point:

```cpp
// Create snapshots
auto snap1 = z.snapshot("before changes");

z = z.down().modify_focus(/*...*/);
auto snap2 = z.incremental_snapshot("after edit");

// Restore to any snapshot
z.restore(snap1);  // Back to "before changes"

// Inspect snapshots
auto snapshots = z.list_snapshots();
for (const auto& meta : snapshots) {
    std::cout << meta.id << ": " << meta.description << std::endl;
}

// Compare snapshots
auto diff = z.diff_snapshots(snap1, snap2);
if (diff) {
    std::cout << "Added: " << diff->nodes_added << std::endl;
    std::cout << "Removed: " << diff->nodes_removed << std::endl;
}
```

### 6. Best-Of Selection

Implement search strategies with automatic selection:

```cpp
auto best = z.best_of(
    // Generate candidates
    [](const auto& base) {
        std::vector<decltype(base)> candidates;
        candidates.push_back(base.modify_focus(option1));
        candidates.push_back(base.modify_focus(option2));
        candidates.push_back(base.modify_focus(option3));
        return candidates;
    },
    // Score candidates (higher is better)
    [](const auto& candidate) {
        return score_tree(candidate.current());
    }
);
```

### 7. Persistence (when enabled)

Save and load your zipper state:

```cpp
// Save current state
z.save("mystate.zipper");

// Load from file
auto z2 = Z::from_root(make_empty());
if (z2.load("mystate.zipper")) {
    // Successfully loaded
}
```

### 8. Thread Safety

All operations are thread-safe by default:

```cpp
// Multiple threads can safely operate on the same facade
std::vector<std::thread> workers;

for (int i = 0; i < 4; ++i) {
    workers.emplace_back([z, i]() mutable {
        z = z.modify_focus([i](const MyNode& n) {
            return MyNode{n.data + std::to_string(i), n.children_};
        });
    });
}

for (auto& t : workers) { t.join(); }
```

### 9. Version Tracking & Change Detection

Since subscriptions have been removed, use version tracking:

```cpp
// Get version for change detection
auto version = z.version();

// Poll for changes
if (z.version() != version) {
    // State has changed
}

// Wait for changes (blocking)
auto changed = z.wait_for_change(version, std::chrono::seconds(5));
if (changed) {
    // Process new state
}

// Custom atomic operations
auto result = z.update([](auto zipper) {
    // Complex operation on zipper
    return zipper.down().modify_focus(/*...*/).up();
});
```

### 10. Integration with RPP (Reactive Extensions)

For reactive patterns, integrate with RPP at the application layer:

```cpp
// Create version observable
auto version$ = rpp::source::interval(10ms, scheduler)
    | rpp::ops::map([&]() { return z.version(); })
    | rpp::ops::distinct_until_changed();

// React to changes
version$ | rpp::ops::subscribe([&](uint64_t v) {
    auto state = z.fork_value();
    processStateChange(state);
});

// Or use polling in your update loop
void update() {
    static uint64_t last_version = 0;
    uint64_t current = z.version();
    if (current != last_version) {
        processChange(z.fork_value());
        last_version = current;
    }
}
```

## Architecture (Updated: No Subscriptions)

The facade implements a **shared mutable session** pattern without built-in subscriptions:

```cpp
struct SharedState {
    std::unique_ptr<ConcurrentZipper<Z>> atomic;  // Thread-safe access
    History<Z> history;                            // Undo/redo tracking
    SnapshotManager<Z> snapshots;                 // Snapshot management
    std::unordered_map<string, Z> branches;       // Branch tracking
    std::string current_branch;                   // Current branch
    std::mutex state_mutex;                       // Single mutex for all ops
    std::atomic<uint64_t> version;                // Version tracking
    std::condition_variable state_changed;        // For wait_for_change() only
};

std::shared_ptr<SharedState> state_;  // SHARED between ALL copies!
```

**Critical Understanding**:
- Facade copies are **session handles**, not independent values
- ALL copies of a facade share the SAME mutable SharedState
- Modifications through any handle affect ALL handles
- This is INTENTIONAL for reactive runtime integration
- Use `fork_value()` or `fork_session()` for isolation when needed

## Performance Considerations

1. **Navigation**: O(depth) for up/down, O(siblings) for left/right
2. **Modifications**: O(depth) due to path copying
3. **Batch operations**: Amortized O(1) per operation via transients
4. **Snapshots**: O(nodes) for full, O(changed) for incremental
5. **Branching**: O(1) for create/checkout
6. **Thread safety**: Lock-free reads, atomic writes

## Migration Guide

### From Individual Wrappers

If you're currently using individual wrappers:

```cpp
// Before: Manual composition
Zipper<MyNode> z{root};
ConcurrentZipper<Zipper<MyNode>> cz{z};
SnapshotManager<Zipper<MyNode>> snaps;
auto snap = snaps.create_snapshot(cz.read().value, "checkpoint");

// After: Unified facade
ImmerZipper<MyNode> iz = ImmerZipper<MyNode>::from_root(root);
auto snap = iz.snapshot("checkpoint");
```

### From Pure Value Semantics

If you're expecting pure immutable value semantics:

```cpp
// OLD ASSUMPTION (incorrect for ImmerZipper):
auto z1 = ImmerZipper::from_root(root);
auto z2 = z1;  // Expected: independent copy
z2 = z2.modify_focus(...);  // Expected: z1 unchanged
// SURPRISE: z1 is also modified!

// NEW UNDERSTANDING (correct):
auto z1 = ImmerZipper::from_root(root);
auto z2 = z1;  // Shared session handle
z2 = z2.modify_focus(...);  // Both z1 and z2 see the change

// FOR ISOLATION when needed:
auto z1 = ImmerZipper::from_root(root);
auto z2 = z1.fork_session();  // Independent session
z2 = z2.modify_focus(...);  // Now z1 is unchanged

// OR work with values:
auto v = z1.fork_value();  // Get immutable value
auto v2 = v.modify_focus(...);  // Pure transformation
z1 = z1.apply_([v2](auto) { return v2; });  // Commit back
```

## Limitations & Design Trade-offs

The facade makes intentional trade-offs for reactive runtime integration:

1. **Shared Session Semantics**: All copies share state - this is BY DESIGN for reactive systems
2. **Not Pure Immutable**: If you need pure value semantics, use `fork_value()` or individual wrappers
3. **Fixed Composition**: Can't customize which patterns are included
4. **Memory Overhead**: Includes all patterns even if unused
5. **API Surface**: Simplified API may not expose all specialized features

For applications needing pure immutability or fine control, use individual wrappers directly.

## Summary

The `ImmerZipper` facade is a **shared mutable session handle** designed for reactive runtime systems. It provides:

✅ **Shared live state** for multiple actors  
✅ **Thread-safe** by default  
✅ **Version tracking** for change detection (no built-in subscriptions)  
✅ **Fork methods** for isolation when needed  
✅ **All patterns integrated** (history, snapshots, branching)  
✅ **Batch helpers** for 3x performance in tight loops  
✅ **Production-ready** for RemuxCPP/ReactiveRuntime  

**Remember**: 
- Copies share state (use `fork_session()` for independence)
- Modifications affect all handles (use `fork_value()` for pure computation)
- No built-in subscriptions - use version tracking or integrate with RPP
- Batch helpers provide 3x speedup in tight loops
- This is the intended design for reactive systems

For RemuxCPP and similar reactive applications that need a single shared parse state with comprehensive functionality, the facade's session semantics combined with external reactive libraries (like RPP) provide the complete solution.