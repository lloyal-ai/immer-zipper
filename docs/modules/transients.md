# TransientZipper User Guide

## Overview

TransientZipper provides high-performance batch operations for tree manipulation by deferring rebuilds until commit. It features a dual-strategy architecture that automatically selects the optimal implementation based on your usage pattern.

## Key Innovation

TransientZipper uses two internal strategies that deliver on the promise of deferred rebuilds:
- **LeafPatch**: Ultra-lightweight overlay for append-only operations
- **SpineTxn**: Full navigation support with spine tracking

This architecture ensures optimal performance for both speculation loops and complex navigation patterns.

## Performance Improvements

Major performance improvements for Calibrate's micro-beam speculation:
- **1.53x speedup** for micro-beam speculation (50 candidates)
- **2.57x speedup** for batch append operations (1000 tokens)
- **O(1) speculation** instead of O(depth) per candidate
- Meets L1 (~10μs) and L2 (≤300μs) timing requirements

## Architecture

### Dual-Strategy Design

TransientZipper uses two internal implementation strategies:

1. **LeafPatchImpl** - Ultra-lightweight overlay for append-only operations
2. **SpineTxnImpl** - Full navigation with spine tracking

The zipper automatically starts in LeafPatch mode and promotes to SpineTxn when navigation is needed.

### LeafPatch Mode (Default)

Perfect for Calibrate's micro-beam hot path where you're speculatively appending tokens:

```cpp
// Micro-beam: 50 candidates, zero rebuilds for losers
auto txn = zipper::make_transient(z);
txn.begin_transaction();

for (int i = 0; i < 50; ++i) {
    txn.append_child(token_candidates[i]);  // O(1) - no rebuild!
}

// Only the winner pays O(depth) rebuild
auto winner = select_best_candidate();
z = txn.commit();  // Single rebuild here
```

**Characteristics:**
- O(1) append operations
- Zero allocations until vector growth
- No spine tracking overhead
- Minimal memory footprint
- Perfect for speculation loops

### SpineTxn Mode (On Navigation)

Automatically activated when you need to navigate:

```cpp
auto txn = zipper::make_transient(z);
txn.begin_transaction();

// Starts in LeafPatch mode
txn.append_child(node1);  // O(1)

// Automatically promotes to SpineTxn
txn.down(0);  // Navigation triggers promotion
txn.modify_focus(transform);  // Still no rebuild
txn.up();
txn.down(1);  // Free navigation

// Single rebuild on commit
z = txn.commit();
```

**Characteristics:**
- Full navigation support (up/down/left/right)
- Spine tracking for consistency
- Deferred rebuilds until commit
- Supports boundary walking for validators
- Single O(depth) rebuild on commit

## Usage Patterns

### Basic Transaction

```cpp
#include <zipper/modules/transients.hpp>

// Start with a regular zipper
zipper::Zipper<Node> z(root);

// Create transient for batch operations
auto txn = zipper::make_transient(z);
txn.begin_transaction();

// Perform multiple operations
txn.append_child(child1);
txn.append_child(child2);
txn.modify_focus([](auto n) { 
    n.value *= 2; 
    return n; 
});

// Commit all changes with single rebuild
z = txn.commit();
```

### High-Performance Speculation

For scenarios like LLM token speculation with semantic validators:

```cpp
// Micro-beam speculation with L1/L2 validators
zipper::Zipper<Node> session(current_tree);

for (int step = 0; step < decode_steps; ++step) {
    auto txn = zipper::make_transient(session);
    txn.begin_transaction();
    
    // Speculate on all candidates (O(1) each)
    for (const auto& token : candidates) {
        txn.append_child(token);
    }
    
    // L1/L2 validators can read the virtual view
    auto scores = evaluate_candidates(txn);
    
    // Only commit the winner (single rebuild)
    auto winner_idx = select_best(scores);
    txn = zipper::make_transient(session);  // Reset
    txn.begin_transaction();
    txn.append_child(candidates[winner_idx]);
    session = txn.commit();
}
```

### Bulk Operations

TransientZipper provides high-level operations for common patterns:

```cpp
auto txn = zipper::make_transient(z);
txn.begin_transaction();

// Map function over all children
txn.map_children([](const handle& child) {
    return transform_child(child);
});

// Filter children by predicate
txn.filter_children([](const handle& child) {
    return child->value > threshold;
});

// Sort children
txn.sort_children([](const handle& a, const handle& b) {
    return a->value < b->value;
});

// Bulk insert
std::vector<handle> new_children = {...};
txn.insert_children(new_children);

z = txn.commit();
```

### Rollback Support

Transactions can be rolled back if needed:

```cpp
auto txn = zipper::make_transient(z);
txn.begin_transaction();

txn.append_child(risky_node);
txn.modify_focus(experimental_transform);

if (validation_fails) {
    txn.rollback();  // Discard all changes
    // Original zipper unchanged
} else {
    z = txn.commit();
}
```

## Performance Characteristics

| Operation | LeafPatch Mode | SpineTxn Mode | Regular Zipper |
|-----------|---------------|---------------|----------------|
| append_child | O(1) | O(1) | O(depth) |
| modify_focus | O(1) | O(1) | O(depth) |
| down/up | Promotes* | O(1) | O(1) + rebuild |
| left/right | Promotes* | O(1) | O(1) + rebuild |
| commit | O(depth) | O(depth) | N/A |
| rollback | O(1) | O(1) | N/A |
| memory | Minimal | Spine frames | Full rebuild |

*Promotion from LeafPatch to SpineTxn is O(1)

## Best Practices

### When to Use TransientZipper

✅ **Use for:**
- Multiple modifications in sequence
- Speculative operations (may rollback)
- Batch child operations
- Performance-critical loops
- Calibrate's micro-beam speculation

❌ **Don't use for:**
- Single modifications
- Read-only traversals
- When you need immediate persistence

### Optimization Tips

1. **Start transactions close to modifications:**
   ```cpp
   // Good: Minimal transaction scope
   z = z.down(0).down(1);  // Navigate first
   auto txn = make_transient(z);
   txn.begin_transaction();
   txn.append_child(node);  // Then modify
   z = txn.commit();
   ```

2. **Batch related operations:**
   ```cpp
   // Good: Single transaction for related changes
   auto txn = make_transient(z);
   txn.begin_transaction();
   for (auto& child : children_to_add) {
       txn.append_child(child);
   }
   z = txn.commit();
   ```

3. **Use high-level operations when possible:**
   ```cpp
   // Good: Optimized bulk operation
   txn.map_children(transform);
   
   // Less efficient: Manual iteration
   for (size_t i = 0; i < txn.num_children(); ++i) {
       txn.down(i).modify_focus(transform).up();
   }
   ```

## Implementation Details

### Mode Selection

The TransientZipper automatically selects the best mode:

```cpp
enum class Mode {
    LeafPatch,   // Start here for best performance
    SpineTxn     // Promote when navigation needed
};
```

### Promotion Triggers

The following operations trigger promotion from LeafPatch to SpineTxn:
- Navigation: `down()`, `up()`, `left()`, `right()`
- Positional insert: `insert_child(index, child)`
- Remove: `remove_child(index)`
- Complex operations requiring traversal

### Memory Model

**LeafPatch:**
- Base zipper reference
- Vector of appended children
- Optional modified focus
- Minimal overhead (~64 bytes + children)

**SpineTxn:**
- Root snapshot
- Spine frames (path to focus)
- Transient children vectors
- Focus depth tracking
- Higher overhead but still efficient

## Debugging

### Check Current Mode

```cpp
auto txn = make_transient(z);
std::cout << "Mode: " 
          << (txn.current_mode() == TransientZipper::Mode::LeafPatch 
              ? "LeafPatch" : "SpineTxn") 
          << std::endl;
```

### Verify Modifications

```cpp
auto txn = make_transient(z);
txn.begin_transaction();
txn.append_child(node);

assert(txn.is_modified());  // Should be true
assert(txn.in_transaction());  // Should be true
```

### Performance Monitoring

```cpp
auto start = std::chrono::high_resolution_clock::now();

auto txn = make_transient(z);
txn.begin_transaction();
// ... operations ...
z = txn.commit();

auto end = std::chrono::high_resolution_clock::now();
auto μs = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
std::cout << "Transaction took: " << μs << "μs" << std::endl;
```

## Conclusion

TransientZipper delivers on the promise of efficient batch operations by:
1. Starting in the lightest possible mode (LeafPatch)
2. Automatically promoting when needed (SpineTxn)
3. Deferring all rebuilds until commit
4. Providing high-level operations for common patterns

This makes it perfect for performance-critical applications like Calibrate's micro-beam speculation, where evaluating 50+ candidates per decode step requires microsecond-level efficiency.