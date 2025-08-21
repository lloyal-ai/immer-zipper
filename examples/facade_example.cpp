// ============================================================================
// Core Zipper Example
// ============================================================================
// Simple example demonstrating the core zipper with composable modules

#include <zipper/zipper.hpp>
#include <immer/atom.hpp>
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
    std::cout << "=== Core Zipper Example ===" << std::endl;
    
    // Create zipper from root (direct construction)
    using Z = zipper::Zipper<TreeNode>;
    auto z = Z{make_tree()};
    
    // 1. Navigation
    std::cout << "\n1. Navigation:" << std::endl;
    std::cout << "   Root: " << z.focus_value().value << std::endl;
    
    auto z1 = z.down(0);  // To first child (branch1)
    std::cout << "   Down: " << z1.focus_value().value << std::endl;
    
    auto z2 = z1.down(0);  // To first grandchild (leaf1)
    std::cout << "   Down again: " << z2.focus_value().value << std::endl;
    
    auto z3 = z2.up();  // Back to branch1
    std::cout << "   Up: " << z3.focus_value().value << std::endl;
    
    auto z4 = z.to_root();  // Navigate to root from anywhere
    std::cout << "   To root: " << z4.focus_value().value << std::endl;
    
    // 2. Modification (always immutable)
    std::cout << "\n2. Modification:" << std::endl;
    auto z5 = z.modify_focus([](const TreeNode& n) {
        return TreeNode{n.value + " [modified]", n.children_};
    });
    std::cout << "   Modified root: " << z5.focus_value().value << std::endl;
    std::cout << "   Original unchanged: " << z.focus_value().value << std::endl;
    
    // 3. Using History module for undo/redo
    std::cout << "\n3. History (Undo/Redo):" << std::endl;
    zipper::History<Z> history(100);  // Max 100 states
    
    history.push(z);
    auto z6 = z.modify_focus([](const TreeNode& n) {
        return TreeNode{"modified_v1", n.children_};
    });
    history.push(z6);
    
    auto z7 = z6.modify_focus([](const TreeNode& n) {
        return TreeNode{"modified_v2", n.children_};
    });
    history.push(z7);
    
    std::cout << "   Current: " << history.current()->focus_value().value << std::endl;
    
    auto prev = history.undo();
    if (prev) {
        std::cout << "   After undo: " << prev->focus_value().value << std::endl;
    }
    
    auto next = history.redo();
    if (next) {
        std::cout << "   After redo: " << next->focus_value().value << std::endl;
    }
    
    // 4. Using Branching module
    std::cout << "\n4. Branching:" << std::endl;
    zipper::BranchingZipper<Z> branches(z);
    
    branches.create_branch("feature");
    std::cout << "   Created branch: feature" << std::endl;
    
    // Modify on main
    auto main_modified = z.modify_focus([](const TreeNode& n) {
        return TreeNode{"main_root", n.children_};
    });
    // Note: BranchingZipper API may vary - check module documentation
    std::cout << "   Main: " << main_modified.focus_value().value << std::endl;
    
    // Switch to feature branch
    branches.checkout("feature");
    auto feature_modified = z.modify_focus([](const TreeNode& n) {
        return TreeNode{"feature_root", n.children_};
    });
    std::cout << "   Feature: " << feature_modified.focus_value().value << std::endl;
    
    // 5. Using Snapshots module
    std::cout << "\n5. Snapshots:" << std::endl;
    zipper::SnapshotManager<Z> snapshots;
    
    auto snap_id = snapshots.create_snapshot(z, "initial state");
    std::cout << "   Created snapshot: " << snap_id << std::endl;
    
    auto z8 = z.modify_focus([](const TreeNode& n) {
        return TreeNode{"heavily_modified", n.children_};
    });
    
    auto restored = snapshots.restore(snap_id);
    if (restored) {
        std::cout << "   Restored to: " << restored->focus_value().value << std::endl;
    }
    
    // 6. Navigation predicates (convenience methods)
    std::cout << "\n6. Navigation helpers:" << std::endl;
    std::cout << "   Can go up from root? " << (z.can_go_up() ? "yes" : "no") << std::endl;
    std::cout << "   Can go down from root? " << (z.can_go_down() ? "yes" : "no") << std::endl;
    std::cout << "   Number of children at root: " << z.num_children() << std::endl;
    
    // 7. Thread safety with immer::atom
    std::cout << "\n7. Thread safety (immer::atom):" << std::endl;
    immer::atom<immer::box<Z>> shared_zipper{immer::box<Z>(z)};
    
    // Thread-safe read
    auto current = *shared_zipper.load();
    std::cout << "   Thread-safe read: " << current->focus_value().value << std::endl;
    
    // Thread-safe update
    shared_zipper.update([](auto current) {
        return immer::box<Z>(current->modify_focus([](const TreeNode& n) {
            return TreeNode{"atomically_updated", n.children_};
        }));
    });
    
    auto updated = *shared_zipper.load();
    std::cout << "   After atomic update: " << updated->focus_value().value << std::endl;
    
    std::cout << "\n=== Core Zipper with composable modules ===" << std::endl;
    std::cout << "No facades needed - just pure functional zippers!" << std::endl;
    
    return 0;
}