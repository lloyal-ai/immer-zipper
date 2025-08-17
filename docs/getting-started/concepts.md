# Core Concepts

Understanding these fundamental concepts will help you use immer-zipper effectively.

## The Zipper Pattern

The zipper is a functional programming pattern for navigating and updating immutable data structures efficiently. Think of it as a "cursor" that maintains both:

1. **Focus**: The current node you're looking at
2. **Context**: The path from that node back to the root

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
zipper.up()      // Move to parent
zipper.down(i)   // Move to i-th child
zipper.left()    // Move to previous sibling
zipper.right()   // Move to next sibling
zipper.root()    // Get the root (returns handle, not zipper)
```

### Navigation Properties

- **O(1) Complexity**: All navigation operations are constant time
- **Immutable**: Navigation returns new zipper, doesn't modify original
- **Safe**: Out-of-bounds navigation returns unchanged zipper (no-op)

### Navigation Example

```cpp
// Navigate a family tree
auto z = make_zipper(root);

// Go to first child's second child
auto grandchild = z.down(0).down(1);

// Move between siblings
auto next = grandchild.right();
auto prev = next.left();

// Return to root
auto back = grandchild.up().up();
assert(&back.focus() == &z.focus());
```

## Modification Operations

### Types of Modifications

```cpp
// Modify current node
zipper.modify_focus([](auto node) {
    node.value *= 2;
    return node;
});

// Replace current node
zipper.with_focus(new_node);

// Child operations
zipper.insert_child(child);        // Append child
zipper.insert_child(index, child); // Insert at position
zipper.remove_child(index);        // Remove child
zipper.replace_child(index, child); // Replace child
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
For multiple modifications, consider transients:
```cpp
auto transient = make_transient(zipper);
auto result = transient
    .begin_transaction()
    .insert_child(child1)
    .insert_child(child2)
    .insert_child(child3)
    .commit();
```

### 3. Reuse Zippers
Keep zippers for frequently accessed positions:
```cpp
auto root_zipper = make_zipper(root);
auto important_node = root_zipper.down(0).down(2);
// Keep important_node for quick access
```

### 4. Think Functionally
Embrace immutability instead of fighting it:
```cpp
// Good: Return new state
auto process(auto zipper) {
    return zipper.modify_focus(transform);
}

// Avoid: Trying to mutate
void process(auto& zipper) {  // Can't mutate immutable!
    zipper = zipper.modify_focus(transform);  // Awkward
}
```

## Next Steps

Now that you understand the core concepts:

- Learn about [Basic Navigation](../user-guide/basic-navigation.md)
- Explore [Tree Modifications](../user-guide/tree-modification.md)
- Understand [Auto-Commit](../user-guide/auto-commit.md) in detail
- Discover [Structural Sharing](../user-guide/structural-sharing.md) benefits

Or jump into advanced patterns:
- [History and Undo/Redo](../patterns/history-undo-redo.md)
- [Thread-Safe Operations](../patterns/concurrency.md)
- [Batch Operations](../patterns/batch-operations.md)