# Quick Start Guide

Let's build your first program using immer-zipper in 5 minutes!

## Your First Zipper Program

### Step 1: Define Your Tree Node

```cpp
#include <zipper/zipper.hpp>
#include <iostream>

// A simple tree node representing a file system
struct FileNode {
    std::string name;
    bool is_directory;
    immer::vector<immer::box<FileNode>> children_;
    
    // Required: getter for children
    auto children() const { return children_; }
    
    // Required: create node with new children
    FileNode with_children(immer::vector<immer::box<FileNode>> ch) const {
        return FileNode{name, is_directory, std::move(ch)};
    }
};

// Tell zipper how to handle your node type
namespace zipper {
template<>
struct NodeModel<FileNode> {
    using handle = immer::box<FileNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FileNode node) {
        return immer::box<FileNode>(std::move(node));
    }
};
}
```

### Step 2: Create a Tree

```cpp
// Helper function to create nodes
auto make_file(std::string name) {
    return zipper::NodeModel<FileNode>::make(FileNode{name, false, {}});
}

auto make_dir(std::string name, auto... children) {
    immer::vector<immer::box<FileNode>> ch;
    ((ch = ch.push_back(children)), ...);
    return zipper::NodeModel<FileNode>::make(FileNode{name, true, ch});
}

int main() {
    // Create a file system tree
    auto root = make_dir("home",
        make_dir("documents",
            make_file("report.pdf"),
            make_file("notes.txt")
        ),
        make_dir("pictures",
            make_file("photo1.jpg"),
            make_file("photo2.jpg")
        )
    );
```

### Step 3: Navigate the Tree

```cpp
    // Create a session starting at root
    auto session = zipper::ImmerZipper<FileNode>::from_root(root);
    
    // Navigate to documents folder
    session = session.down(0);  // Focus on first child (documents)
    
    // Check current focus
    std::cout << "Current folder: " 
              << session.focus_value().name << std::endl;  // "documents"
    
    // Navigate to a file
    session = session.down(0);  // Focus on report.pdf
    std::cout << "Current file: " 
              << session.focus_value().name << std::endl;   // "report.pdf"
    
    // Go back up
    session = session.up();
    assert(session.focus_value().name == "documents");
```

### Step 4: Modify the Tree

```cpp
    // Add a new file to documents
    auto new_file = make_file("presentation.pptx");
    session = session.insert_child(new_file);
    
    // Check the updated tree
    assert(session.focus_value().children().size() == 3); // Now 3 files
    
    // Navigate to report and modify it
    session = session.down(0).modify_focus([](auto node) {
        node.name = "annual_report.pdf";
        return node;
    });
    
    // Navigate up to see changes reflected in parent
    session = session.up().up();
    // The path from modified node to root is rebuilt automatically!
    
    // For isolation, use fork methods:
    auto isolated_value = session.fork_value();  // Get immutable value
    auto isolated_session = session.fork_session();  // Get independent session
```

### Step 5: Complete Example

Here's the complete working program:

```cpp
#include <zipper/zipper.hpp>
#include <iostream>
#include <cassert>

struct FileNode {
    std::string name;
    bool is_directory;
    immer::vector<immer::box<FileNode>> children_;
    
    auto children() const { return children_; }
    FileNode with_children(immer::vector<immer::box<FileNode>> ch) const {
        return FileNode{name, is_directory, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<FileNode> {
    using handle = immer::box<FileNode>;
    using children_type = immer::vector<handle>;
    static handle make(FileNode node) {
        return immer::box<FileNode>(std::move(node));
    }
};

auto make_file(std::string name) {
    return zipper::NodeModel<FileNode>::make(FileNode{name, false, {}});
}

auto make_dir(std::string name, auto... children) {
    immer::vector<immer::box<FileNode>> ch;
    ((ch = ch.push_back(children)), ...);
    return zipper::NodeModel<FileNode>::make(FileNode{name, true, ch});
}

void print_tree(const FileNode& node, int depth = 0) {
    for (int i = 0; i < depth; ++i) std::cout << "  ";
    std::cout << (node.is_directory ? "📁 " : "📄 ") << node.name << "\n";
    for (const auto& child : node.children()) {
        print_tree(child.get(), depth + 1);
    }
}

int main() {
    // Build tree
    auto root = make_dir("home",
        make_dir("documents",
            make_file("report.pdf"),
            make_file("notes.txt")
        ),
        make_dir("pictures",
            make_file("photo1.jpg")
        )
    );
    
    std::cout << "Original tree:\n";
    print_tree(root.get());
    
    // Create session and modify
    auto session = zipper::ImmerZipper<FileNode>::from_root(root);
    session = session
        .down(0)                              // Go to documents
        .insert_child(make_file("todo.txt")) // Add a file
        .up()                                 // Back to home
        .down(1)                              // Go to pictures
        .insert_child(make_file("photo3.jpg")); // Add another photo
    
    std::cout << "\nModified tree:\n";
    print_tree(session.root().get());
    
    // Original unchanged (we didn't modify root)
    std::cout << "\nOriginal still unchanged:\n";
    print_tree(root.get());
    
    // Use batch helpers for better performance in loops
    session = zipper::value_mode(session, [](auto z) {
        return z.down(0)
                .modify_focus([](auto n) { n.name += "_batch"; return n; })
                .up();
    });
    
    return 0;
}
```

## Key Concepts Demonstrated

1. **Session Semantics**: ImmerZipper is a shared mutable session handle
2. **Auto-commit**: Modifications automatically update the path to root
3. **Structural Sharing**: Modified tree shares most structure with original
4. **Navigation Context**: Session maintains position and can move up/down/left/right
5. **Fork Methods**: Use `fork_value()` or `fork_session()` for isolation
6. **Batch Helpers**: Use `value_mode()` for 3x performance in tight loops

## What's Next?

### Learn More Concepts
- [Understanding the Zipper Pattern](concepts.md)
- [Basic Navigation](../user-guide/basic-navigation.md)
- [Tree Modifications](../user-guide/tree-modification.md)

### Explore Advanced Features
- [Time Travel with History](../patterns/history-undo-redo.md)
- [Thread-Safe Operations](../patterns/concurrency.md)
- [Batch Operations](../patterns/batch-operations.md)

### Try the Examples
Check out more complete examples in the [examples directory](https://github.com/lloyal-ai/immer-zipper/tree/main/examples):
- `minimal.cpp` - Simplest possible example
- `complex_tree_test.cpp` - Working with larger trees
- `deep_recursion_test.cpp` - Handling very deep trees

## Common Patterns

### Finding a Node
```cpp
// Navigate to find a specific node
template<typename Session>
std::optional<Session> find_node(Session session, const std::string& name) {
    if (session.focus_value().name == name) return session;
    
    auto& children = session.focus_value().children();
    for (size_t i = 0; i < children.size(); ++i) {
        auto found = find_node(session.down(i), name);
        if (found) return found;
    }
    return std::nullopt;
}
```

### Collecting All Nodes
```cpp
// Collect all file names
std::vector<std::string> collect_files(const FileNode& node) {
    std::vector<std::string> files;
    if (!node.is_directory) {
        files.push_back(node.name);
    }
    for (const auto& child : node.children()) {
        auto child_files = collect_files(child.get());
        files.insert(files.end(), child_files.begin(), child_files.end());
    }
    return files;
}
```

### Transforming a Subtree
```cpp
// Convert all file names to uppercase using batch helpers
auto uppercase_files = zipper::batch_modify(session,
    [](auto& node) {
        if (!node.is_directory) {
            std::transform(node.name.begin(), node.name.end(), 
                          node.name.begin(), ::toupper);
        }
    }
);
```

Ready to dive deeper? Continue to [Core Concepts](concepts.md)!