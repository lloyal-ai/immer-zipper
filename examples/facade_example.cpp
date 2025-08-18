// ============================================================================
// ImmerZipper Facade Example
// ============================================================================
// Simple example demonstrating the unified facade interface

#include <zipper/zipper.hpp>
#include <iostream>
#include <cassert>

// Simple tree node for testing
struct TreeNode {
    std::string value;
    immer::vector<immer::box<TreeNode>> children_;
    
    immer::vector<immer::box<TreeNode>> children() const { return children_; }
    TreeNode with_children(immer::vector<immer::box<TreeNode>> ch) const {
        return TreeNode{value, std::move(ch)};
    }
};

namespace zipper {
template<>
struct NodeModel<TreeNode> {
    using handle = immer::box<TreeNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TreeNode v) {
        return immer::box<TreeNode>{std::move(v)};
    }
};

template<>
struct NodeTraits<TreeNode> {
    using model = NodeModel<TreeNode>;
    
    static size_t get_structural_hash(const TreeNode& n) {
        return std::hash<std::string>{}(n.value);
    }
    
    static bool structurally_equal(const TreeNode& a, const TreeNode& b) {
        return a.value == b.value;
    }
};
}

// Helper to create a simple tree
immer::box<TreeNode> make_tree() {
    using namespace zipper;
    
    auto leaf1 = NodeModel<TreeNode>::make(TreeNode{"leaf1", {}});
    auto leaf2 = NodeModel<TreeNode>::make(TreeNode{"leaf2", {}});
    auto leaf3 = NodeModel<TreeNode>::make(TreeNode{"leaf3", {}});
    
    auto branch1 = NodeModel<TreeNode>::make(TreeNode{"branch1", {leaf1, leaf2}});
    auto branch2 = NodeModel<TreeNode>::make(TreeNode{"branch2", {leaf3}});
    
    return NodeModel<TreeNode>::make(TreeNode{"root", {branch1, branch2}});
}

int main() {
    std::cout << "=== ImmerZipper Facade Example ===" << std::endl;
    
    // Create facade from root
    using Z = zipper::ImmerZipper<TreeNode>;
    auto z = Z::from_root(make_tree());
    
    // 1. Navigation
    std::cout << "\n1. Navigation:" << std::endl;
    std::cout << "   Root: " << z.focus_value().value << std::endl;
    
    auto z1 = z.down();  // To first child (branch1)
    std::cout << "   Down: " << z1.focus_value().value << std::endl;
    
    auto z2 = z1.down();  // To first grandchild (leaf1)
    std::cout << "   Down again: " << z2.focus_value().value << std::endl;
    
    auto z3 = z2.up();  // Back to branch1
    std::cout << "   Up: " << z3.focus_value().value << std::endl;
    
    // 2. Modification
    std::cout << "\n2. Modification:" << std::endl;
    auto z4 = z.modify_focus([](const TreeNode& n) {
        return TreeNode{n.value + " [modified]", n.children_};
    });
    std::cout << "   Modified root: " << z4.focus_value().value << std::endl;
    std::cout << "   Original unchanged: " << z.focus_value().value << std::endl;
    
    // 3. Branching
    std::cout << "\n3. Branching:" << std::endl;
    z.create_branch("experimental");
    
    auto z5 = z.modify_focus([](const TreeNode& n) {
        return TreeNode{"main_root", n.children_};
    });
    
    z5.checkout("experimental");
    auto z6 = z5.modify_focus([](const TreeNode& n) {
        return TreeNode{"exp_root", n.children_};
    });
    
    std::cout << "   Current branch: " << z6.current_branch() << std::endl;
    std::cout << "   Current value: " << z6.focus_value().value << std::endl;
    
    z6.checkout("main");
    std::cout << "   After checkout main: " << z6.focus_value().value << std::endl;
    
    // 4. Snapshots
    std::cout << "\n4. Snapshots:" << std::endl;
    auto snap1 = z.snapshot("initial");
    
    auto z7 = z.down().modify_focus([](const TreeNode& n) {
        return TreeNode{"modified_branch", n.children_};
    });
    
    auto snap2 = z7.snapshot("after modification");
    
    std::cout << "   Current: " << z7.focus_value().value << std::endl;
    
    z7.restore(snap1);
    std::cout << "   After restore: " << z7.down().focus_value().value << std::endl;
    
    // 5. Batch operations
    std::cout << "\n5. Batch operations:" << std::endl;
    auto z8 = z.batch_modify([](auto& tz) {
        tz.modify([](const TreeNode& n) {
            if (n.value.find("branch") != std::string::npos) {
                return TreeNode{n.value + " [batch]", n.children_};
            }
            return n;
        });
    });
    
    std::cout << "   Branch1 after batch: " << z8.down().focus_value().value << std::endl;
    std::cout << "   Branch2 after batch: " << z8.down(1).focus_value().value << std::endl;
    
    std::cout << "\n=== Example Complete ===" << std::endl;
    std::cout << "The ImmerZipper facade provides a simple, unified interface!" << std::endl;
    
    return 0;
}