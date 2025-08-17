# Quick Start Guide

Let's build your first program using immer-zipper in 5 minutes!

## Your First Zipper Program

### Step 1: Define Your Tree Node

```cpp
#include <zipper/core/zipper.hpp>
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
template<>
struct zipper::NodeModel<FileNode> {
    using handle = immer::box<FileNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FileNode node) {
        return immer::box<FileNode>(std::move(node));
    }
};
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
    // Create a zipper starting at root
    auto zipper = zipper::make_zipper(root);
    
    // Navigate to documents folder
    auto at_documents = zipper.down(0);  // Focus on first child (documents)
    
    // Check current focus
    std::cout << "Current folder: " 
              << at_documents.focus().name << std::endl;  // "documents"
    
    // Navigate to a file
    auto at_report = at_documents.down(0);  // Focus on report.pdf
    std::cout << "Current file: " 
              << at_report.focus().name << std::endl;   // "report.pdf"
    
    // Go back up
    auto back_to_docs = at_report.up();
    assert(back_to_docs.focus().name == "documents");
```

### Step 4: Modify the Tree

```cpp
    // Add a new file to documents
    auto new_file = make_file("presentation.pptx");
    auto with_new_file = at_documents.insert_child(new_file);
    
    // The original is unchanged!
    assert(at_documents.focus().children().size() == 2);  // Still 2 files
    assert(with_new_file.focus().children().size() == 3); // Now 3 files
    
    // Modify a node
    auto renamed = at_report.modify_focus([](auto node) {
        node.name = "annual_report.pdf";
        return node;
    });
    
    // Navigate up to see changes reflected in parent
    auto updated_root = renamed.up().up();
    // The path from modified node to root is rebuilt automatically!
```

### Step 5: Complete Example

Here's the complete working program:

```cpp
#include <zipper/core/zipper.hpp>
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
    
    // Navigate and modify
    auto zipper = zipper::make_zipper(root);
    auto modified = zipper
        .down(0)                              // Go to documents
        .insert_child(make_file("todo.txt")) // Add a file
        .up()                                 // Back to home
        .down(1)                              // Go to pictures
        .insert_child(make_file("photo3.jpg")); // Add another photo
    
    std::cout << "\nModified tree:\n";
    print_tree(modified.root().get());
    
    // Original unchanged
    std::cout << "\nOriginal still unchanged:\n";
    print_tree(root.get());
    
    return 0;
}
```

## Key Concepts Demonstrated

1. **Immutability**: Every operation returns a new zipper, original unchanged
2. **Auto-commit**: Modifications automatically update the path to root
3. **Structural Sharing**: Modified tree shares most structure with original
4. **Navigation Context**: Zipper maintains position and can move up/down/left/right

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
auto find_node(auto zipper, const std::string& name) {
    if (zipper.focus().name == name) return zipper;
    
    auto& children = zipper.focus().children();
    for (size_t i = 0; i < children.size(); ++i) {
        auto found = find_node(zipper.down(i), name);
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
// Convert all file names to uppercase
auto uppercase_files = zipper.modify_focus([](auto node) {
    if (!node.is_directory) {
        std::transform(node.name.begin(), node.name.end(), 
                      node.name.begin(), ::toupper);
    }
    return node;
});
```

Ready to dive deeper? Continue to [Core Concepts](concepts.md)!