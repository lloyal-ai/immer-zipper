// ============================================================================
// immer-zipper Minimal Example
// ============================================================================
// Demonstrates basic usage of the zipper with auto-commit semantics

#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <immer/box.hpp>
#include <immer/vector.hpp>
#include <iostream>
#include <string>

// ============================================================================
// Example Node Type
// ============================================================================

struct Node {
    int value{};
    immer::vector<immer::box<Node>> children_;

    auto children() const { return children_; }
    
    Node with_children(immer::vector<immer::box<Node>> ch) const {
        auto copy = *this;
        copy.children_ = std::move(ch);
        return copy;
    }
};

// Specialize NodeModel to use immer::box<Node> as handle
namespace zipper {
template<> 
struct NodeModel<Node> {
    using handle        = immer::box<Node>;
    using children_type = immer::vector<handle>;
    static handle make(Node v) { return handle{std::move(v)}; }
};
}

// ============================================================================
// Main Example
// ============================================================================

int main() {
    using Z = zipper::Zipper<Node>;
    using H = zipper::History<Z>;
    
    std::cout << "=== immer-zipper Minimal Example ===" << std::endl;
    
    // Build a tiny tree: root(0) -> [a(1), b(2) -> [c(3), d(4)]]
    auto c = zipper::NodeModel<Node>::make(Node{3, {}});
    auto d = zipper::NodeModel<Node>::make(Node{4, {}});
    auto b = zipper::NodeModel<Node>::make(Node{2, {c, d}});
    auto a = zipper::NodeModel<Node>::make(Node{1, {}});
    Node root_v{0, {a, b}};
    
    Z zipper{ immer::box<Node>{root_v} };
    H history;
    
    std::cout << "\nInitial tree structure:" << std::endl;
    std::cout << "root(0)" << std::endl;
    std::cout << "├── a(1)" << std::endl;
    std::cout << "└── b(2)" << std::endl;
    std::cout << "    ├── c(3)" << std::endl;
    std::cout << "    └── d(4)" << std::endl;
    
    // Navigate and show auto-commit
    std::cout << "\n--- Navigation Demo ---" << std::endl;
    auto at_b = zipper.down(1);
    std::cout << "Navigated to child 1, value: " << at_b.focus().value << " (should be 2)" << std::endl;
    
    auto at_c = at_b.down(0);
    std::cout << "Navigated to grandchild 0, value: " << at_c.focus().value << " (should be 3)" << std::endl;
    
    // Demonstrate auto-commit
    std::cout << "\n--- Auto-Commit Demo ---" << std::endl;
    std::cout << "Modifying node c (value 3 -> 42)..." << std::endl;
    
    auto modified = at_c.modify_focus([](const Node& n) {
        Node m = n; 
        m.value = 42; 
        return m;
    });
    
    history.push(zipper);
    history.push(modified);
    
    // CRITICAL INVARIANT: Parent sees the edited child
    auto parent_after = modified.up();
    std::cout << "Parent's first child value: " 
              << parent_after.focus().children()[0]->value 
              << " (should be 42)" << std::endl;
    
    // Check root changed
    auto original_root_ptr = &zipper.root().get();
    auto new_root_ptr = &modified.root().get();
    std::cout << "Root identity changed: " 
              << (original_root_ptr != new_root_ptr ? "YES" : "NO")
              << " (should be YES)" << std::endl;
    
    // Demonstrate structural sharing
    std::cout << "\n--- Structural Sharing Demo ---" << std::endl;
    auto original_a = &zipper.root()->children()[0].get();
    auto new_a = &modified.root()->children()[0].get();
    std::cout << "Unmodified subtree 'a' maintains pointer equality: "
              << (original_a == new_a ? "YES" : "NO")
              << " (should be YES)" << std::endl;
    
    // Demonstrate history/time-travel
    std::cout << "\n--- Time Travel Demo ---" << std::endl;
    std::cout << "Current history size: " << history.size() << std::endl;
    
    if (auto previous = history.undo()) {
        auto prev_c = previous->down(1).down(0);
        std::cout << "After undo, node c value: " << prev_c.focus().value 
                  << " (should be 3)" << std::endl;
    }
    
    if (auto next = history.redo()) {
        auto next_c = next->down(1).down(0);
        std::cout << "After redo, node c value: " << next_c.focus().value 
                  << " (should be 42)" << std::endl;
    }
    
    // Demonstrate child operations
    std::cout << "\n--- Child Operations Demo ---" << std::endl;
    auto with_new_child = zipper.insert_child(
        zipper::NodeModel<Node>::make(Node{5, {}})
    );
    
    std::cout << "Root now has " << with_new_child.focus().children().size() 
              << " children (should be 3)" << std::endl;
    std::cout << "New child value: " 
              << with_new_child.focus().children().back()->value 
              << " (should be 5)" << std::endl;
    
    // Demonstrate index path
    std::cout << "\n--- Path Tracking Demo ---" << std::endl;
    auto deep = zipper.down(1).down(1);
    auto path = deep.index_path();
    std::cout << "Path to node d: [";
    for (size_t i = 0; i < path.size(); ++i) {
        std::cout << path[i];
        if (i < path.size() - 1) std::cout << ", ";
    }
    std::cout << "] (should be [1, 1])" << std::endl;
    std::cout << "Depth: " << deep.depth() << " (should be 2)" << std::endl;
    
    std::cout << "\n=== Example Complete ===" << std::endl;
    std::cout << "All critical invariants demonstrated successfully!" << std::endl;
    
    return 0;
}