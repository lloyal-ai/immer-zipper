# Batch Helpers for ImmerZipper

## Overview

The batch helpers provide optimized patterns for working with ImmerZipper, achieving up to **3x performance improvement** in tight loops. These helpers are automatically included when you use `#include <zipper/zipper.hpp>`.

## Performance Measurements

From actual benchmarks (`test_batch_helpers`):
- **Direct facade operations**: 30,262 μs for 1000 iterations
- **Using value_mode**: 10,117 μs for 1000 iterations
- **Result**: 66.6% reduction in execution time (3x faster)

## Helper Functions

### 1. value_mode

Execute operations in immutable value space, then commit once:

```cpp
template<typename T, typename Op>
ImmerZipper<T> value_mode(const ImmerZipper<T>& session, Op&& op);
```

**Use Case**: Multiple navigations and modifications in a tight loop

**Example**:
```cpp
// Instead of this (slower):
for (int i = 0; i < 1000; ++i) {
    session = session.down(0)
                     .modify_focus([](auto n) { return transform(n); })
                     .up();
}

// Use this (3x faster):
for (int i = 0; i < 1000; ++i) {
    session = zipper::value_mode(session, [](auto z) {
        return z.down(0).modify_focus(transform).up();
    });
}
```

**How it works**:
1. Extracts immutable zipper value via `fork_value()`
2. Performs all operations on the value (no mutex locks)
3. Commits result back with single `update()` call

### 2. batch_modify

Apply multiple modifications with a single tree rebuild:

```cpp
template<typename T, typename... Fns>
ImmerZipper<T> batch_modify(const ImmerZipper<T>& session, Fns&&... fns);
```

**Use Case**: Multiple modifications to the same node

**Example**:
```cpp
// Instead of this (multiple rebuilds):
session = session.modify_focus([](auto n) { n.value *= 2; return n; });
session = session.modify_focus([](auto n) { n.label = "updated"; return n; });
session = session.modify_focus([](auto n) { n.flags |= MODIFIED; return n; });

// Use this (single rebuild):
session = zipper::batch_modify(session,
    [](auto& n) { n.value *= 2; },
    [](auto& n) { n.label = "updated"; },
    [](auto& n) { n.flags |= MODIFIED; }
);
```

**How it works**:
1. Applies all modifications to a single node copy
2. Performs one `modify_focus()` with the combined result
3. Single path rebuild to root

### 3. navigate_to_path

Navigate efficiently to a deep position:

```cpp
template<typename T>
ImmerZipper<T> navigate_to_path(const ImmerZipper<T>& session, 
                                const std::vector<size_t>& path);
```

**Use Case**: Direct navigation to known position

**Example**:
```cpp
// Instead of this:
session = session.down(0).down(2).down(1).down(3);

// Use this:
session = zipper::navigate_to_path(session, {0, 2, 1, 3});
```

**How it works**:
1. Performs navigation in value space
2. Single commit at the end
3. Avoids intermediate SharedState updates

### 4. batch_child_ops

Perform multiple child operations efficiently:

```cpp
template<typename T>
struct ChildOp {
    enum Type { Insert, Remove, Replace };
    Type type;
    size_t index;
    typename zipper::NodeModel<T>::handle child;
};

template<typename T>
ImmerZipper<T> batch_child_ops(const ImmerZipper<T>& session,
                               const std::vector<ChildOp<T>>& ops);
```

**Use Case**: Multiple child insertions/removals

**Example**:
```cpp
// Multiple child operations
std::vector<ChildOp<Node>> ops = {
    {ChildOp<Node>::Insert, 0, make_node("first")},
    {ChildOp<Node>::Remove, 2, {}},
    {ChildOp<Node>::Replace, 1, make_node("replaced")},
    {ChildOp<Node>::Insert, 3, make_node("last")}
};

session = zipper::batch_child_ops(session, ops);
```

## Performance Patterns

### Pattern 1: Tight Loop Optimization

**Problem**: Repeated operations in a loop cause multiple mutex locks and rebuilds

```cpp
// SLOW: Each iteration locks mutex and rebuilds
for (const auto& item : items) {
    session = session.insert_child(item);
}
```

**Solution**: Use value_mode for the entire loop

```cpp
// FAST: Single lock and rebuild
session = zipper::value_mode(session, [&items](auto z) {
    for (const auto& item : items) {
        z = z.insert_child(item);
    }
    return z;
});
```

### Pattern 2: Complex Navigation

**Problem**: Deep navigation with modifications at multiple levels

```cpp
// SLOW: Multiple SharedState updates
session = session.down(0);
session = session.modify_focus(transform1);
session = session.down(2);
session = session.modify_focus(transform2);
session = session.up().up();
```

**Solution**: Combine in value_mode

```cpp
// FAST: Single SharedState update
session = zipper::value_mode(session, [](auto z) {
    return z.down(0)
            .modify_focus(transform1)
            .down(2)
            .modify_focus(transform2)
            .up().up();
});
```

### Pattern 3: Tree Traversal

**Problem**: Visiting and modifying multiple nodes

```cpp
// SLOW: Each modification updates SharedState
void process_tree(ImmerZipper<Node>& session) {
    if (should_modify(session.focus_value())) {
        session = session.modify_focus(transform);
    }
    
    auto children = session.focus_value().children();
    for (size_t i = 0; i < children.size(); ++i) {
        session = session.down(i);
        process_tree(session);
        session = session.up();
    }
}
```

**Solution**: Process in value space

```cpp
// FAST: Process entire subtree, commit once
Zipper<Node> process_subtree(Zipper<Node> z) {
    if (should_modify(z.focus())) {
        z = z.modify_focus(transform);
    }
    
    auto children = z.focus().children();
    for (size_t i = 0; i < children.size(); ++i) {
        z = z.down(i);
        z = process_subtree(z);
        z = z.up();
    }
    return z;
}

session = zipper::value_mode(session, process_subtree);
```

## When to Use Batch Helpers

### Use batch helpers when:
- Performing multiple operations in a loop
- Making several modifications to the same area
- Navigating deep into the tree with modifications
- Performance profiling shows SharedState contention

### Don't use batch helpers when:
- Making a single modification
- Operations need to be observable individually
- You need to check conditions between operations
- Working with concurrent modifications from other threads

## Implementation Details

The batch helpers work by:

1. **Reducing mutex contention**: Operations on immutable values don't need locks
2. **Minimizing rebuilds**: One tree rebuild instead of many
3. **Avoiding version bumps**: Single version increment for batch
4. **Leveraging structural sharing**: Immutable values share structure

## Complete Example

```cpp
#include <zipper/zipper.hpp>

// Process a complex document structure
auto process_document(ImmerZipper<DocNode> doc) {
    // Navigate to content section
    doc = zipper::navigate_to_path(doc, {0, 1, 2});
    
    // Batch modify the header
    doc = zipper::batch_modify(doc,
        [](auto& n) { n.title = process_title(n.title); },
        [](auto& n) { n.timestamp = now(); },
        [](auto& n) { n.version++; }
    );
    
    // Process all paragraphs in value space
    doc = zipper::value_mode(doc, [](auto z) {
        z = z.down(0);  // Enter paragraphs section
        
        // Process each paragraph
        auto para_count = z.focus().children().size();
        for (size_t i = 0; i < para_count; ++i) {
            z = z.down(i)
                 .modify_focus(format_paragraph)
                 .up();
        }
        
        return z.up();  // Back to content
    });
    
    // Batch child operations
    std::vector<ChildOp<DocNode>> ops = {
        {ChildOp<DocNode>::Insert, 0, make_header()},
        {ChildOp<DocNode>::Insert, doc.focus_value().children().size(), make_footer()}
    };
    doc = zipper::batch_child_ops(doc, ops);
    
    return doc;
}
```

## Performance Tips

1. **Measure first**: Use profiling to identify bottlenecks
2. **Batch aggressively**: Combine related operations
3. **Think in values**: Work with `fork_value()` when possible
4. **Minimize commits**: Each commit triggers rebuilds
5. **Use appropriate granularity**: Balance batch size with responsiveness

## Integration with ImmerZipper

All batch helpers are designed to work seamlessly with ImmerZipper's session semantics:

- They respect the shared state model
- Version tracking works correctly
- History is maintained properly
- Thread safety is preserved

## See Also

- [ImmerZipper API Reference](api/core/zipper.md)
- [Performance Benchmarks](PERFORMANCE.md)
- [Facade Usage Guide](facade_usage.md)
- [Session Handle Architecture](session-handle.md)