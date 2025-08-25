# Node Contract for Zero-Allocation Navigation

## Phase 1 Update: const& children() Requirement

To achieve zero-allocation navigation, the node type must return children by const reference, not by value.

### Required Node Interface

```cpp
struct MyNode {
    // REQUIRED: Return children by const reference for zero allocations
    const immer::vector<immer::box<MyNode>>& children() const { 
        return children_; 
    }
    
    // REQUIRED: Create new node with different children
    MyNode with_children(immer::vector<immer::box<MyNode>> ch) const {
        return MyNode{value, std::move(ch)};
    }
    
    // OPTIONAL but recommended: Equality for optimization
    bool operator==(const MyNode& other) const {
        return value == other.value && children_ == other.children_;
    }
    
private:
    int value;
    immer::vector<immer::box<MyNode>> children_;
};
```

### Key Requirements

1. **`children()` must return `const&`** - This avoids copying the vector on every access
2. **`with_children()` creates new node** - Maintains immutability
3. **Equality operator** - Required for TransientZipper, recommended for optimizations

### NodeModel Specialization

```cpp
namespace zipper {
template<>
struct NodeModel<MyNode> {
    using handle = immer::box<MyNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(MyNode v) {
        return immer::box<MyNode>{std::move(v)};
    }
};
}
```

### Why const& matters

Without const& return:
- Every `children()` call copies the vector
- Navigation allocates on every down() operation
- L1 validators with 10μs budget fail

With const& return:
- Zero allocations for navigation
- Only InlinedVector stack operations
- Meet Calibrate's performance requirements

### Migration Guide

If your existing nodes return by value:

```cpp
// OLD - returns by value (allocates)
immer::vector<handle> children() const { return children_; }

// NEW - returns by const& (zero allocations)  
const immer::vector<handle>& children() const { return children_; }
```

This simple change enables zero-allocation navigation when combined with the Phase 1 InlinedVector implementation.