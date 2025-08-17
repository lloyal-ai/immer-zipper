# NodeTraits Reference

## Synopsis

```cpp
template<typename T>
struct NodeTraits {
    // Type associations
    using model = NodeModel<T>;
    
    // Feature detection flags
    static constexpr bool has_id = false;
    static constexpr bool has_hash = false;
    static constexpr bool has_type = false;
    static constexpr bool has_structural_equality = false;
    static constexpr bool supports_pointer_identity = false;
    
    // Optional accessors
    static std::optional<std::string> get_id(const T&);
    static std::optional<size_t> get_hash(const T&);
    static std::optional<std::string> get_type(const T&);
    
    // Required for serialization
    static size_t get_structural_hash(const T&);
    static bool structurally_equal(const T&, const T&);
    
    // Pointer equality (when applicable)
    static bool pointer_equal(const T&, const T&);
};
```

NodeTraits provides a customization point for node types, enabling optional features and optimizations.

## Purpose

NodeTraits allows you to:
- Enable optional node features (IDs, types, metadata)
- Optimize operations based on node capabilities
- Support serialization and persistence
- Customize equality comparisons
- Enable pointer-based optimizations

## Feature Detection Flags

### `has_id`
```cpp
static constexpr bool has_id = false;
```
Set to `true` if nodes have unique identifiers accessible via `get_id()`.

### `has_type`
```cpp
static constexpr bool has_type = false;
```
Set to `true` if nodes have type information accessible via `get_type()`.

### `has_hash`
```cpp
static constexpr bool has_hash = false;
```
Set to `true` if nodes provide their own hash via `get_hash()`.

### `has_structural_equality`
```cpp
static constexpr bool has_structural_equality = false;
```
Set to `true` if you provide `structurally_equal()` for deep equality checks.

### `supports_pointer_identity`
```cpp
static constexpr bool supports_pointer_identity = false;
```
**CRITICAL**: Only set to `true` if using stable handles like `immer::box` or `shared_ptr`.

## Accessor Functions

### `get_id()`
```cpp
static std::optional<std::string> get_id(const T& node) {
    return std::nullopt;  // Default: no ID
}
```
Return node's unique identifier if available.

### `get_type()`
```cpp
static std::optional<std::string> get_type(const T& node) {
    return std::nullopt;  // Default: no type
}
```
Return node's type information if available.

### `get_hash()`
```cpp
static std::optional<size_t> get_hash(const T& node) {
    return std::nullopt;  // Default: no custom hash
}
```
Return node's precomputed hash if available.

## Required for Serialization

### `get_structural_hash()`
```cpp
static size_t get_structural_hash(const T& node);
```
Compute hash based on node's complete structure, including children.

**Important**: Must be consistent with `structurally_equal()`.

### `structurally_equal()`
```cpp
static bool structurally_equal(const T& a, const T& b);
```
Deep equality comparison of two nodes, including all children and metadata.

## Pointer Identity

### `pointer_equal()`
```cpp
static bool pointer_equal(const T& a, const T& b) {
    if constexpr (supports_pointer_identity) {
        return std::addressof(a) == std::addressof(b);
    } else {
        return false;  // Fall back to structural equality
    }
}
```
Fast pointer-based equality when using stable handles.

## Specialization Examples

### Basic Node with ID and Type

```cpp
struct MyNode {
    std::string id;
    std::string type;
    std::string data;
    immer::vector<immer::box<MyNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const {
        return MyNode{id, type, data, ch};
    }
};

template<>
struct zipper::NodeTraits<MyNode> {
    using model = NodeModel<MyNode>;
    
    // Enable features
    static constexpr bool has_id = true;
    static constexpr bool has_type = true;
    static constexpr bool supports_pointer_identity = false;
    
    // Implement accessors
    static std::optional<std::string> get_id(const MyNode& n) {
        return n.id;
    }
    
    static std::optional<std::string> get_type(const MyNode& n) {
        return n.type;
    }
    
    // Required for serialization
    static size_t get_structural_hash(const MyNode& n) {
        size_t hash = 0;
        hash_combine(hash, n.id);
        hash_combine(hash, n.type);
        hash_combine(hash, n.data);
        for (const auto& child : n.children_) {
            hash_combine(hash, get_structural_hash(child.get()));
        }
        return hash;
    }
    
    static bool structurally_equal(const MyNode& a, const MyNode& b) {
        if (a.id != b.id || a.type != b.type || a.data != b.data) {
            return false;
        }
        if (a.children_.size() != b.children_.size()) {
            return false;
        }
        for (size_t i = 0; i < a.children_.size(); ++i) {
            if (!structurally_equal(a.children_[i].get(), 
                                   b.children_[i].get())) {
                return false;
            }
        }
        return true;
    }
};
```

### Node with Pointer Identity

```cpp
// When using immer::box handles
template<>
struct zipper::NodeTraits<immer::box<MyNode>> {
    using model = NodeModel<immer::box<MyNode>>;
    
    // Can use fast pointer comparison
    static constexpr bool supports_pointer_identity = true;
    
    static std::optional<std::string> get_id(const immer::box<MyNode>& n) {
        return n->id;
    }
    
    // Structural hash for the contained node
    static size_t get_structural_hash(const immer::box<MyNode>& n) {
        return NodeTraits<MyNode>::get_structural_hash(n.get());
    }
    
    static bool structurally_equal(const immer::box<MyNode>& a,
                                  const immer::box<MyNode>& b) {
        // Fast path: same pointer
        if (a.get() == b.get()) return true;
        
        // Slow path: deep comparison
        return NodeTraits<MyNode>::structurally_equal(a.get(), b.get());
    }
};
```

### Minimal Traits (No Serialization)

```cpp
template<>
struct zipper::NodeTraits<SimpleNode> {
    using model = NodeModel<SimpleNode>;
    
    // All features disabled
    static constexpr bool has_id = false;
    static constexpr bool has_type = false;
    static constexpr bool has_hash = false;
    static constexpr bool has_structural_equality = false;
    static constexpr bool supports_pointer_identity = false;
    
    // No serialization support - will fail at compile time if attempted
};
```

## Usage in Zipper

The Zipper class uses NodeTraits to optimize operations:

```cpp
template<typename Node, typename Traits = NodeTraits<Node>>
class Zipper {
    // Use traits for optimizations
    void some_operation() {
        if constexpr (Traits::supports_pointer_identity) {
            // Fast pointer comparison
            if (Traits::pointer_equal(a, b)) {
                // Same node, skip work
            }
        } else {
            // Fall back to structural comparison
            if (Traits::structurally_equal(a, b)) {
                // Equal nodes
            }
        }
    }
};
```

## Best Practices

### 1. Enable Only What You Need
Don't enable features you don't use - it adds overhead.

### 2. Consistent Hash and Equality
Ensure `get_structural_hash()` and `structurally_equal()` are consistent:
- Equal nodes must have equal hashes
- Same hash doesn't guarantee equality (collisions allowed)

### 3. Use Pointer Identity Carefully
Only enable `supports_pointer_identity` when using stable handles:
- ✅ `immer::box<T>`
- ✅ `std::shared_ptr<T>`
- ❌ Raw values
- ❌ Unstable pointers

### 4. Provide Efficient Hashing
For large trees, cache hashes in nodes if possible:

```cpp
struct CachedHashNode {
    mutable std::optional<size_t> cached_hash;
    
    size_t compute_hash() const {
        if (!cached_hash) {
            cached_hash = expensive_hash_computation();
        }
        return *cached_hash;
    }
};
```

## Compile-Time Checks

The library performs compile-time validation:

```cpp
// For serialization
template<typename Node, typename Traits = NodeTraits<Node>>
constexpr void check_serialization_traits() {
    static_assert(
        requires(const Node& n) {
            { Traits::get_structural_hash(n) } -> std::convertible_to<std::size_t>;
            { Traits::structurally_equal(n, n) } -> std::same_as<bool>;
        },
        "Serialization requires proper NodeTraits specialization"
    );
}
```

## See Also

- [NodeModel](concepts.md#nodemodel) - Handle vs value semantics
- [Serialization](../../patterns/serialization.md) - Using traits for persistence
- [API Reference](../zipper.md) - Zipper class documentation