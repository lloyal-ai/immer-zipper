# Concepts and NodeModel Reference

## Core Concepts

### ZipperNode Concept

```cpp
template<typename T>
concept ZipperNode = requires(T t, typename NodeModel<T>::children_type children) {
    // Must provide access to children
    { t.children() } -> std::convertible_to<typename NodeModel<T>::children_type>;
    
    // Must provide way to create node with new children
    { t.with_children(children) } -> std::same_as<T>;
};
```

Any type that satisfies `ZipperNode` can be used with the zipper.

#### Requirements

1. **`children()` method**: Returns the node's children
2. **`with_children()` method**: Creates a new node with different children

#### Example Implementation

```cpp
struct MyNode {
    int value;
    immer::vector<immer::box<MyNode>> children_;
    
    // Required: Return children
    auto children() const { 
        return children_; 
    }
    
    // Required: Create node with new children
    MyNode with_children(immer::vector<immer::box<MyNode>> ch) const {
        return MyNode{value, std::move(ch)};
    }
};

static_assert(zipper::ZipperNode<MyNode>);  // Verify it satisfies concept
```

## NodeModel Template

```cpp
template<typename Node>
struct NodeModel {
    using handle = Node;                          // How nodes are stored
    using children_type = /* container type */;   // Container for children
    
    static handle make(Node node);                // Create handle from node
};
```

NodeModel defines how nodes are stored and handled in the tree.

### Purpose

NodeModel provides:
- **Handle semantics**: Define whether nodes use value or reference semantics
- **Children container**: Specify the container type for children
- **Factory method**: Create handles from nodes

### Default Implementation

```cpp
// Default: Value semantics
template<typename Node>
struct NodeModel {
    using handle = Node;  // Store by value
    using children_type = std::vector<Node>;
    
    static handle make(Node n) { 
        return n;  // Just return the value
    }
};
```

### Specialization for immer::box

```cpp
template<typename T>
struct NodeModel<immer::box<T>> {
    using handle = immer::box<T>;  // Store as box (reference)
    using children_type = immer::vector<handle>;
    
    static handle make(T value) {
        return immer::box<T>(std::move(value));
    }
};
```

## Handle vs Value Semantics

### Value Semantics

Nodes are stored directly by value:

```cpp
struct ValueNode {
    int data;
    std::vector<ValueNode> children_;  // Children by value
    
    auto children() const { return children_; }
    auto with_children(std::vector<ValueNode> ch) const {
        return ValueNode{data, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<ValueNode> {
    using handle = ValueNode;  // No indirection
    using children_type = std::vector<ValueNode>;
    
    static handle make(ValueNode n) { return n; }
};
```

**Pros:**
- Simple, no indirection
- Good cache locality for small nodes

**Cons:**
- Expensive copies for large nodes
- No structural sharing
- Stack usage for deep recursion

### Handle Semantics (Recommended)

Nodes are stored via handles (pointers/references):

```cpp
struct HandleNode {
    int data;
    immer::vector<immer::box<HandleNode>> children_;  // Children by handle
    
    auto children() const { return children_; }
    auto with_children(immer::vector<immer::box<HandleNode>> ch) const {
        return HandleNode{data, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<HandleNode> {
    using handle = immer::box<HandleNode>;  // Indirect via box
    using children_type = immer::vector<handle>;
    
    static handle make(HandleNode n) {
        return immer::box<HandleNode>(std::move(n));
    }
};
```

**Pros:**
- Efficient structural sharing
- Constant-time copies
- Better for large nodes
- Enables pointer identity optimizations

**Cons:**
- Extra indirection
- Slightly more complex

## HandleAccess Helper

The library provides `HandleAccess` to abstract over handle types:

```cpp
template<typename T>
struct HandleAccess {
    // For value types
    static const T& deref(const T& value) { 
        return value; 
    }
    
    // For immer::box
    static const T& deref(const immer::box<T>& handle) { 
        return handle.get(); 
    }
    
    // For shared_ptr
    static const T& deref(const std::shared_ptr<T>& handle) { 
        return *handle; 
    }
};
```

Used internally to work with both value and handle types uniformly.

## Complete Examples

### Example 1: File System Node

```cpp
// Node definition
struct FileNode {
    std::string name;
    bool is_directory;
    size_t size;
    immer::vector<immer::box<FileNode>> children_;
    
    auto children() const { return children_; }
    
    FileNode with_children(immer::vector<immer::box<FileNode>> ch) const {
        return FileNode{name, is_directory, size, std::move(ch)};
    }
};

// NodeModel specialization
template<>
struct zipper::NodeModel<FileNode> {
    using handle = immer::box<FileNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FileNode node) {
        return immer::box<FileNode>(std::move(node));
    }
};

// Usage
auto root = zipper::NodeModel<FileNode>::make(
    FileNode{"root", true, 0, {}}
);
auto zipper = zipper::make_zipper(root);
```

### Example 2: AST Node with Variants

```cpp
// Forward declaration
struct AstNode;

// Node variants
using AstVariant = std::variant<
    struct NumberNode,
    struct StringNode,
    struct BinaryOpNode
>;

struct NumberNode {
    double value;
    immer::vector<immer::box<AstNode>> children() const { return {}; }
    auto with_children(auto) const { return *this; }
};

struct StringNode {
    std::string value;
    immer::vector<immer::box<AstNode>> children() const { return {}; }
    auto with_children(auto) const { return *this; }
};

struct BinaryOpNode {
    std::string op;
    immer::box<AstNode> left;
    immer::box<AstNode> right;
    
    immer::vector<immer::box<AstNode>> children() const {
        return {left, right};
    }
    
    auto with_children(immer::vector<immer::box<AstNode>> ch) const {
        return BinaryOpNode{op, ch[0], ch[1]};
    }
};

// Unified node type
struct AstNode {
    AstVariant variant;
    
    auto children() const {
        return std::visit([](const auto& v) { 
            return v.children(); 
        }, variant);
    }
    
    auto with_children(immer::vector<immer::box<AstNode>> ch) const {
        return AstNode{
            std::visit([&ch](const auto& v) -> AstVariant { 
                return v.with_children(ch); 
            }, variant)
        };
    }
};

// NodeModel specialization
template<>
struct zipper::NodeModel<AstNode> {
    using handle = immer::box<AstNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(AstNode n) {
        return immer::box<AstNode>(std::move(n));
    }
};
```

### Example 3: Generic Tree Template

```cpp
template<typename T>
struct Tree {
    T value;
    immer::vector<immer::box<Tree<T>>> children_;
    
    auto children() const { return children_; }
    
    Tree<T> with_children(immer::vector<immer::box<Tree<T>>> ch) const {
        return Tree<T>{value, std::move(ch)};
    }
};

// Generic NodeModel specialization
template<typename T>
struct zipper::NodeModel<Tree<T>> {
    using handle = immer::box<Tree<T>>;
    using children_type = immer::vector<handle>;
    
    static handle make(Tree<T> node) {
        return immer::box<Tree<T>>(std::move(node));
    }
};

// Usage with different types
using IntTree = Tree<int>;
using StringTree = Tree<std::string>;

auto int_zipper = zipper::make_zipper(
    zipper::NodeModel<IntTree>::make(IntTree{42, {}})
);
```

## Best Practices

### 1. Prefer Handle Semantics
Use `immer::box` or similar for better performance:
```cpp
// Good
immer::vector<immer::box<Node>> children_;

// Less efficient
std::vector<Node> children_;
```

### 2. Make Nodes Immutable
Design nodes as immutable value types:
```cpp
struct Node {
    const int value;  // Make fields const when possible
    const immer::vector<immer::box<Node>> children_;
};
```

### 3. Keep Nodes Small
Large nodes are expensive to copy. Consider:
- Moving large data to separate storage
- Using handles/IDs to reference external data
- Splitting complex nodes into smaller pieces

### 4. Consistent Children Type
Use the same container type throughout:
```cpp
// Consistent
using ChildrenType = immer::vector<immer::box<Node>>;

struct Node {
    ChildrenType children_;
    Node with_children(ChildrenType ch) const;
};
```

## See Also

- [Quick Start](../../getting-started/quick-start.md) - First zipper program
- [NodeTraits](traits.md) - Customizing node behavior
- [Zipper API](zipper.md) - Complete API reference