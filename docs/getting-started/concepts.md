# Core Concepts

Understanding these fundamental concepts will help you use immer-zipper effectively.

## The Zipper Pattern

The zipper is a functional programming pattern for navigating and updating immutable data structures efficiently. Think of it as a "cursor" that maintains both:

1. **Focus**: The current node you're looking at
2. **Context**: The path from that node back to the root

### ImmerZipper: Session Handle Architecture

The `ImmerZipper` facade provides a **shared mutable session handle** over immutable zipper values. This means:
- Multiple copies of an `ImmerZipper` share the same underlying state
- Modifications through any handle affect all handles
- Use `fork_value()` or `fork_session()` when you need isolation

### Visual Representation

Imagine navigating this tree:
```
       A
      / \
     B   C
    / \   \
   D   E   F
```

When focused on node `E`, the zipper maintains:
- **Focus**: Node `E`
- **Context**: The path back [`B` (parent), `A` (grandparent)]

This allows efficient navigation in all directions and modifications that preserve immutability.

## Immutability and Structural Sharing

### Why Immutability?

Immutable data structures provide:
- **Thread Safety**: No locks needed, multiple threads can read safely
- **Time Travel**: Previous versions remain accessible
- **Predictability**: Functions can't modify their inputs
- **Debugging**: State changes are explicit and traceable

### Structural Sharing

When you modify an immutable tree, immer-zipper doesn't copy the entire structure. Instead, it shares unchanged parts:

```cpp
auto original = make_tree();     // Tree with 1000 nodes
auto modified = zipper
    .down(0)
    .modify_focus(transform);     // Only modifies one node

// modified shares ~99.9% of structure with original
// Only the path from modified node to root is new
```

#### Memory Efficiency Example

```
Original:        Modified:
    A               A'        (new root)
   / \             / \
  B   C           B'  C       (B' is new, C is shared)
 / \             / \
D   E           D'  E         (D' is new, E is shared)

Shared nodes: C, E (and their entire subtrees)
New nodes: A', B', D' (only the path to root)
```

## Auto-Commit Semantics

### The Problem

Without auto-commit, after editing a node, navigating up would show the old parent that doesn't reference the edited child:

```cpp
// Without auto-commit (broken):
auto z = zipper.down(0);
auto edited = z.modify_focus(transform);
auto parent = edited.up();  // Parent still has OLD child!
```

### The Solution

immer-zipper implements auto-commit: every modification automatically rebuilds the path to the root:

```cpp
// With auto-commit (correct):
auto edited = zipper.down(0).modify_focus(transform);
auto parent = edited.up();  // Parent has NEW child
```

### How It Works

1. Modify the focused node
2. Create new parent with updated child reference
3. Create new grandparent with updated parent reference
4. Continue until reaching root
5. Return zipper focused at same position in new tree

This ensures the tree is always consistent after any operation.

## Navigation Operations

### Basic Movements

```cpp
session.up()        // Move to parent
session.down(i)     // Move to i-th child  
session.left()      // Move to previous sibling
session.right()     // Move to next sibling
session.root()      // Get the root tree
session.to_root()   // Navigate to root position
```

### Navigation Properties

- **O(1) Complexity**: All navigation operations are constant time
- **Immutable**: Navigation returns new zipper, doesn't modify original
- **Safe**: Out-of-bounds navigation returns unchanged zipper (no-op)

### Navigation Example

```cpp
// Create a session from root
auto session = zipper::ImmerZipper<Node>::from_root(root);

// Go to first child's second child
session = session.down(0).down(1);

// Move between siblings
session = session.right();
session = session.left();

// Return to root
session = session.to_root();
assert(session.depth() == 0);
```

## Modification Operations

### Types of Modifications

```cpp
// Modify current node
session = session.modify_focus([](auto node) {
    node.value *= 2;
    return node;
});

// Replace current node
session = session.replace_focus(new_node);

// Child operations
session = session.insert_child(child);        // Append child
session = session.insert_child(index, child); // Insert at position
session = session.remove_child(index);        // Remove child
session = session.replace_child(index, child); // Replace child
```

### Modification Properties

- **Auto-Commit**: Path to root automatically rebuilt
- **Structural Sharing**: Unmodified subtrees are shared
- **Type Safety**: Modifications preserve node contracts

## The HandleAccess Pattern

immer-zipper works with both value types and handle types (like `immer::box`):

```cpp
// Value type node
struct ValueNode {
    int data;
    std::vector<ValueNode> children_;
};

// Handle type node (recommended)
struct HandleNode {
    int data;
    immer::vector<immer::box<HandleNode>> children_;
};
```

The `HandleAccess` helper abstracts this difference:

```cpp
template<typename T>
struct HandleAccess {
    static const T& deref(const T& value) { return value; }
    static const T& deref(const immer::box<T>& handle) { return handle.get(); }
};
```

## Memory Policies

Configure memory management for your use case:

### Default (Thread-Safe)
```cpp
using zipper_memory_policy = immer::default_memory_policy;
```

### Single-Threaded (Faster)
```cpp
using zipper_memory_policy = immer::memory_policy<
    immer::free_list_heap_policy,
    immer::unsafe_refcount_policy
>;
```

### Garbage Collection (Deep Trees)
```cpp
using zipper_memory_policy = immer::memory_policy<
    immer::heap_policy<immer::gc_heap>,
    immer::no_refcount_policy
>;
```

## Error Handling Strategies

Configure how navigation errors are handled:

### Silent (Default)
```cpp
auto z = zipper.down(999);  // Returns unchanged if out of bounds
```

### Assertions (Debug)
```cpp
#define ZIPPER_DEBUG_ASSERTS
auto z = zipper.down(999);  // assert() in debug builds
```

### Expected (C++23)
```cpp
#define ZIPPER_WITH_EXPECTED
auto result = zipper.down(999);
if (!result) {
    // Handle error
}
```

## Best Practices

### 1. Use Handle Types
Prefer `immer::box` for better performance:
```cpp
immer::vector<immer::box<Node>> children;  // Good
std::vector<Node> children;                // Less efficient
```

### 2. Batch Operations
Use the included batch helpers for 3x performance:
```cpp
// Value mode for tight loops
session = zipper::value_mode(session, [](auto z) {
    return z.down(0)
            .modify_focus(transform1)
            .right()
            .modify_focus(transform2);
});

// Batch modifications
session = zipper::batch_modify(session,
    [](auto& n) { n.value *= 2; },
    [](auto& n) { n.label = "modified"; }
);
```

### 3. Fork for Isolation
Use fork methods when you need independent state:
```cpp
// Get immutable value for pure computation
auto value = session.fork_value();
auto modified = value.down(0).modify_focus(transform);

// Create independent session
auto isolated = session.fork_session();
isolated = isolated.modify_focus(experiment);
// Original session unaffected
```

### 4. Understand Session Semantics
Remember that ImmerZipper is a shared session:
```cpp
// Copies share state
auto session1 = zipper::ImmerZipper<Node>::from_root(root);
auto session2 = session1;  // SHARES state

session2 = session2.modify_focus(transform);
// session1 sees the change too!

// Use fork for isolation
auto independent = session1.fork_session();
independent = independent.modify_focus(transform);
// session1 unaffected
```

## Next Steps

Now that you understand the core concepts:

- Learn about [Facade Usage](../facade_usage.md) and shared session semantics
- Understand [Session Handle](../session-handle.md) architecture in detail
- Explore [Batch Helpers](../batch-helpers.md) for 3x performance
- Read the [Migration Guide](../migration-guide.md) if upgrading

Or explore the complete API:
- [ImmerZipper API Reference](../api/core/zipper.md)
- [Performance Benchmarks](../PERFORMANCE.md)