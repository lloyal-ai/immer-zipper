# Zipper Class Reference

## Synopsis

```cpp
template<ZipperNode Node, 
         typename State = std::monostate,
         typename Traits = NodeTraits<Node>,
         typename Context = std::monostate>
class Zipper;
```

The core zipper class for functional tree navigation and manipulation.

## Template Parameters

| Parameter | Description | Default |
|-----------|-------------|---------|
| `Node` | Tree node type, must satisfy `ZipperNode` concept | - |
| `State` | User-defined state carried with zipper | `std::monostate` |
| `Traits` | Node traits for customization | `NodeTraits<Node>` |
| `Context` | Navigation context type | `std::monostate` |

## Member Types

```cpp
using node_type = Node;
using handle = typename NodeModel<Node>::handle;
using children_type = typename NodeModel<Node>::children_type;
using state_type = State;
using traits_type = Traits;
using breadcrumb = Breadcrumb<Node, Context>;
```

## Construction

```cpp
// Default constructor - creates empty zipper
Zipper();

// Construct from root node
explicit Zipper(handle root);

// Construct with root and state
Zipper(handle root, State state);

// Internal constructor (implementation detail)
Zipper(handle focus, immer::vector<breadcrumb> crumbs, State state);
```

### Factory Functions

```cpp
template<typename Node>
auto make_zipper(handle root);

template<typename Node, typename State>
auto make_zipper(handle root, State state);
```

## Navigation Operations

### Basic Movement

```cpp
Zipper up() const noexcept;
```
Move focus to parent node. Returns unchanged if at root.

```cpp
Zipper down(size_t index = 0) const noexcept;
```
Move focus to child at `index`. Returns unchanged if no children or index out of bounds.

```cpp
Zipper left() const noexcept;
```
Move focus to previous sibling. Returns unchanged if at first child.

```cpp
Zipper right() const noexcept;
```
Move focus to next sibling. Returns unchanged if at last child.

### Example
```cpp
auto z = make_zipper(root);
auto child = z.down(0);      // Focus on first child
auto sibling = child.right(); // Move to second child
auto parent = sibling.up();   // Back to root
```

## Modification Operations

### Node Modification

```cpp
Zipper with_focus(const Node& new_focus) const;
```
Replace current focus with new node. Automatically rebuilds path to root.

```cpp
template<typename Fn>
Zipper modify_focus(Fn&& f) const;
```
Transform current focus using function `f`. Equivalent to `with_focus(f(focus()))`.

### Example
```cpp
auto modified = zipper.modify_focus([](auto node) {
    node.value *= 2;
    return node;
});
```

### Child Operations

```cpp
Zipper insert_child(const handle& child) const;
```
Append child to current node's children.

```cpp
Zipper insert_child(size_t index, const handle& child) const;
```
Insert child at specific position.

```cpp
Zipper remove_child(size_t index) const;
```
Remove child at index.

```cpp
Zipper replace_child(size_t index, const handle& child) const;
```
Replace child at index with new child.

### Example
```cpp
auto with_child = zipper.insert_child(make_node(42));
auto removed = zipper.remove_child(0);
auto replaced = zipper.replace_child(1, new_child);
```

## State Management

```cpp
Zipper with_state(State new_state) const noexcept;
```
Create zipper with new state. Does not trigger rebuilding.

```cpp
const State& state() const noexcept;
```
Get current state.

### Example
```cpp
struct ParserState {
    int line_number;
    std::string current_file;
};

auto z = make_zipper(root, ParserState{1, "main.cpp"});
auto z2 = z.with_state(ParserState{2, "main.cpp"});
```

## Accessors

```cpp
const Node& focus() const noexcept;
```
Get current focused node.

```cpp
handle focus_handle() const noexcept;
```
Get handle to current focused node.

```cpp
handle root() const noexcept;
```
Get root of the tree. Note: Returns handle, not zipper.

```cpp
size_t depth() const noexcept;
```
Get depth from root (0 at root).

```cpp
bool is_root() const noexcept;
```
Check if at root position.

```cpp
bool is_leaf() const noexcept;
```
Check if current node has no children.

```cpp
const immer::vector<breadcrumb>& breadcrumbs() const noexcept;
```
Get navigation history (path from root).

## Path Information

```cpp
std::vector<size_t> index_path() const;
```
Get sequence of child indices from root to current position.

### Example
```cpp
auto z = make_zipper(root).down(0).down(2).down(1);
auto path = z.index_path();  // [0, 2, 1]
```

## Advanced Operations

### Sibling Navigation

```cpp
std::optional<size_t> child_index() const noexcept;
```
Get current child index in parent, or nullopt if at root.

```cpp
size_t sibling_count() const noexcept;
```
Get number of siblings (including self).

### Tree Traversal

```cpp
template<typename Fn>
void traverse_subtree(Fn&& visitor) const;
```
Visit all nodes in subtree rooted at focus.

```cpp
template<typename Fn>
Zipper map_subtree(Fn&& transform) const;
```
Transform all nodes in subtree.

## Concepts and Constraints

### ZipperNode Concept

A type satisfies `ZipperNode` if it has:

```cpp
template<typename T>
concept ZipperNode = requires(T t, typename NodeModel<T>::children_type children) {
    { t.children() } -> std::convertible_to<typename NodeModel<T>::children_type>;
    { t.with_children(children) } -> std::same_as<T>;
};
```

### NodeModel Specialization

Users must specialize `NodeModel` for their node types:

```cpp
template<>
struct zipper::NodeModel<MyNode> {
    using handle = immer::box<MyNode>;  // or MyNode for value semantics
    using children_type = immer::vector<handle>;
    
    static handle make(MyNode node) {
        return immer::box<MyNode>(std::move(node));
    }
};
```

## Error Handling

By default, invalid operations (like navigating out of bounds) return unchanged zipper.

Configure error handling with compile flags:

```cpp
// Debug assertions
#define ZIPPER_DEBUG_ASSERTS

// Use std::expected (C++23)
#define ZIPPER_WITH_EXPECTED
```

## Performance Characteristics

| Operation | Complexity | Notes |
|-----------|------------|-------|
| Navigation | O(1) | All directions |
| Focus modification | O(depth) | Rebuilds to root |
| Child insertion | O(1) amortized | At end |
| Child removal | O(n) | n = children count |
| Root access | O(1) | Returns handle |
| Depth query | O(1) | Cached |

## Memory Management

- Uses immer's structural sharing
- ~95% memory shared between versions
- Reference counted by default
- Configurable memory policies

## Thread Safety

- Zipper itself is immutable and safe to share
- Multiple threads can read same zipper
- Each thread gets its own zipper for modifications
- Use `ConcurrentZipper` for shared mutable state

## Example: Complete Tree Editor

```cpp
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>

struct EditNode {
    std::string content;
    immer::vector<immer::box<EditNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { 
        return EditNode{content, ch}; 
    }
};

template<>
struct zipper::NodeModel<EditNode> {
    using handle = immer::box<EditNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(EditNode n) {
        return immer::box<EditNode>(std::move(n));
    }
};

class TreeEditor {
    using Zipper = zipper::Zipper<EditNode>;
    zipper::History<Zipper> history;
    Zipper current;
    
public:
    void insert_child(const std::string& content) {
        auto child = zipper::NodeModel<EditNode>::make(
            EditNode{content, {}}
        );
        current = current.insert_child(child);
        history.push(current);
    }
    
    void delete_current() {
        if (auto idx = current.child_index()) {
            current = current.up().remove_child(*idx);
            history.push(current);
        }
    }
    
    void undo() {
        if (auto prev = history.undo()) {
            current = *prev;
        }
    }
    
    void redo() {
        if (auto next = history.redo()) {
            current = *next;
        }
    }
};
```

## See Also

- [Core Concepts](../../getting-started/concepts.md) - Understanding the zipper pattern
- [NodeTraits](traits.md) - Customizing node behavior
- [History](history.md) - Time-travel functionality
- [ConcurrentZipper](../modules/concurrent-zipper.md) - Thread-safe operations