// ============================================================================
// immer-zipper Core Invariants Test Suite
// ============================================================================
// Tests all critical invariants identified during production use of RemuxCPP

#include <catch2/catch_test_macros.hpp>
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <immer/box.hpp>
#include <immer/vector.hpp>
#include <string>
#include <map>

// ============================================================================
// Test Node Type
// ============================================================================

struct TestNode {
    std::string id;
    int value;
    immer::vector<immer::box<TestNode>> children_;

    auto children() const { return children_; }
    
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch)};
    }
    
    // Equality operators required for Catch2 assertions
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
    
    bool operator!=(const TestNode& other) const {
        return !(*this == other);
    }
    
    // For testing structural hash
    size_t structural_hash() const {
        size_t h = std::hash<std::string>{}(id);
        h ^= std::hash<int>{}(value) + 0x9e3779b9 + (h << 6) + (h >> 2);
        for (const auto& child : children_) {
            h ^= child->structural_hash() + 0x9e3779b9 + (h << 6) + (h >> 2);
        }
        return h;
    }
};

// Specialize NodeModel for immer::box handles
namespace zipper {
template<> 
struct NodeModel<TestNode> {
    using handle        = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    static handle make(TestNode v) { return handle{std::move(v)}; }
};

template<>
struct NodeTraits<TestNode> {
    using model = NodeModel<TestNode>;
    static constexpr bool supports_pointer_identity = true;
    
    static std::optional<std::string> get_id(const TestNode& n) { 
        return n.id; 
    }
    
    static size_t get_structural_hash(const TestNode& n) {
        return n.structural_hash();
    }
    
    static bool structurally_equal(const TestNode& a, const TestNode& b) {
        return a.id == b.id && a.value == b.value && 
               a.children_.size() == b.children_.size();
    }
};
}

using TestZipper = zipper::Zipper<TestNode>;

// ============================================================================
// Helper Functions
// ============================================================================

TestNode make_node(const std::string& id, int value = 0) {
    return TestNode{id, value, {}};
}

TestZipper make_test_tree() {
    // Build tree: root -> [a, b -> [c, d]]
    auto c = zipper::NodeModel<TestNode>::make(make_node("c", 3));
    auto d = zipper::NodeModel<TestNode>::make(make_node("d", 4));
    auto b = zipper::NodeModel<TestNode>::make(TestNode{"b", 2, {c, d}});
    auto a = zipper::NodeModel<TestNode>::make(make_node("a", 1));
    TestNode root{"root", 0, {a, b}};
    
    return TestZipper{zipper::NodeModel<TestNode>::make(root)};
}

// ============================================================================
// CRITICAL INVARIANT 1: Auto-Commit Consistency
// ============================================================================

TEST_CASE("Auto-commit maintains consistency", "[invariants][auto-commit]") {
    auto zipper = make_test_tree();
    auto child = zipper::NodeModel<TestNode>::make(make_node("new_child", 42));
    
    SECTION("Parent sees edited child after insert") {
        // Insert child and navigate back up
        auto edited = zipper.insert_child(child);
        auto parent = edited.up();
        
        // CRITICAL: Parent must see the new child
        REQUIRE(parent.focus().children().size() == 3);
        auto last_child = parent.focus().children().back();
        REQUIRE(last_child->id == "new_child");
        REQUIRE(last_child->value == 42);
    }
    
    SECTION("Root identity changes after edit") {
        auto original_root = zipper.root();
        auto original_hash = original_root->structural_hash();
        
        // Make an edit
        auto edited = zipper.down(0).modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children()};
        });
        
        auto new_root = edited.root();
        auto new_hash = new_root->structural_hash();
        
        // Root box must be different after modification
        REQUIRE(original_root != new_root);
        
        // Root structural hash must change (content different)
        REQUIRE(original_hash != new_hash);
    }
    
    SECTION("Navigation consistency after rebuild") {
        // Navigate deep, edit, navigate back
        auto deep = zipper.down(1).down(0);  // At node 'c'
        REQUIRE(deep.focus().id == "c");
        
        auto edited = deep.modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children()};
        });
        
        // Navigate back up
        auto parent = edited.up();
        REQUIRE(parent.focus().id == "b");
        
        auto grandparent = parent.up();
        REQUIRE(grandparent.focus().id == "root");
        
        // The edited value is preserved
        auto back_down = grandparent.down(1).down(0);
        REQUIRE(back_down.focus().value == 999);
    }
}

// ============================================================================
// CRITICAL INVARIANT 2: Structural Sharing Preservation
// ============================================================================

TEST_CASE("Structural sharing is preserved", "[invariants][sharing]") {
    auto zipper = make_test_tree();
    
    SECTION("Unmodified subtrees maintain pointer equality") {
        auto original_root = zipper.root();
        
        // Edit left child (index 0)
        auto edited = zipper.down(0).modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children()};
        });
        
        auto new_root = edited.root();
        
        // Left child (0) is different
        REQUIRE(original_root->children()[0] != new_root->children()[0]);
        
        // Right child (1) maintains box equality (structural sharing!)
        REQUIRE(original_root->children()[1] == new_root->children()[1]);
    }
    
    SECTION("Deep edits only affect path to edited node") {
        auto original_root = zipper.root();
        
        // Edit deeply nested node
        auto edited = zipper.down(1).down(0).modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children()};
        });
        
        auto new_root = edited.root();
        
        // First child maintains box equality
        REQUIRE(original_root->children()[0] == new_root->children()[0]);
        
        // Second child is different (on path to edit)
        REQUIRE(original_root->children()[1] != new_root->children()[1]);
        
        // But second child's second grandchild maintains equality (not on path)
        auto old_b = original_root->children()[1];
        auto new_b = new_root->children()[1];
        REQUIRE(old_b->children()[1] == new_b->children()[1]);
    }
}

// ============================================================================
// CRITICAL INVARIANT 3: State Preservation Through Rebuilds
// ============================================================================

TEST_CASE("State is preserved through rebuilds", "[invariants][state]") {
    using StatefulZipper = zipper::Zipper<TestNode, std::map<std::string, int>>;
    
    auto root = zipper::NodeModel<TestNode>::make(make_node("root"));
    std::map<std::string, int> initial_state{{"key", 42}};
    StatefulZipper zipper{root, {}, initial_state};
    
    SECTION("State preserved after edit") {
        auto child = zipper::NodeModel<TestNode>::make(make_node("child"));
        auto edited = zipper.insert_child(child);
        
        // State must be preserved
        REQUIRE(edited.state().at("key") == 42);
    }
    
    SECTION("State preserved through navigation") {
        auto child = zipper::NodeModel<TestNode>::make(make_node("child"));
        auto edited = zipper.insert_child(child);
        auto down = edited.down(0);
        auto up = down.up();
        
        // State preserved through entire journey
        REQUIRE(up.state().at("key") == 42);
    }
    
    SECTION("with_state doesn't trigger rebuild") {
        auto original_root = zipper.root();
        
        std::map<std::string, int> new_state{{"key", 999}};
        auto updated = zipper.with_state(new_state);
        
        // Root box must NOT change (no rebuild)
        REQUIRE(original_root == updated.root());
        
        // But state is updated
        REQUIRE(updated.state().at("key") == 999);
    }
}

// ============================================================================
// CRITICAL INVARIANT 4: Navigation Round-Trips
// ============================================================================

TEST_CASE("Navigation round-trips work correctly", "[invariants][navigation]") {
    auto zipper = make_test_tree();
    
    SECTION("up(down(x)) == x when valid") {
        auto start = make_test_tree();  // Create new instead of copy
        auto start_id = start.focus().id;
        auto start_depth = start.depth();
        
        auto down = start.down(0);
        auto back = down.up();
        
        REQUIRE(start_id == back.focus().id);
        REQUIRE(start_depth == back.depth());
    }
    
    SECTION("left(right(x)) == x when valid") {
        auto start = zipper.down(1);  // At second child
        auto left = start.left();
        auto back = left.right();
        
        REQUIRE(start.focus().id == back.focus().id);
        REQUIRE(start.depth() == back.depth());
    }
    
    SECTION("Out-of-bounds navigation is no-op") {
        auto start = make_test_tree();  // Create new instead of copy
        auto start_id = start.focus().id;
        
        // These should all be no-ops
        auto still_here = start.up();  // Already at root
        REQUIRE(still_here.focus().id == start_id);
        
        still_here = std::move(start).left();  // No siblings
        REQUIRE(still_here.focus().id == start_id);
        
        still_here = start.down(999);  // Out of bounds
        REQUIRE(still_here.focus().id == start.focus().id);
    }
}

// ============================================================================
// CRITICAL INVARIANT 5: Breadcrumb Consistency
// ============================================================================

TEST_CASE("Breadcrumbs maintain consistency", "[invariants][breadcrumbs]") {
    auto zipper = make_test_tree();
    
    SECTION("Breadcrumbs track correct path") {
        auto deep = zipper.down(1).down(0);
        auto path = deep.index_path();
        
        REQUIRE(path.size() == 2);
        REQUIRE(path[0] == 1);
        REQUIRE(path[1] == 0);
    }
    
    SECTION("Breadcrumbs rebuilt correctly after edit") {
        auto deep = zipper.down(1).down(0);
        auto original_crumbs = deep.breadcrumbs();
        
        auto edited = deep.modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children()};
        });
        
        auto new_crumbs = edited.breadcrumbs();
        
        // Same number of breadcrumbs
        REQUIRE(original_crumbs.size() == new_crumbs.size());
        
        // Same indices
        for (size_t i = 0; i < original_crumbs.size(); ++i) {
            REQUIRE(original_crumbs[i].idx == new_crumbs[i].idx);
        }
        
        // But different parent boxes (rebuilt)
        for (size_t i = 0; i < original_crumbs.size(); ++i) {
            REQUIRE(original_crumbs[i].parent != new_crumbs[i].parent);
        }
    }
}

// ============================================================================
// CRITICAL INVARIANT 6: History Sliding Window
// ============================================================================

TEST_CASE("History sliding window works correctly", "[invariants][history]") {
    using zipper::History;
    History<int> history(5);  // Max 5 states
    
    SECTION("Basic undo/redo functionality") {
        // Push some states
        for (int i = 0; i < 5; ++i) {
            history.push(i);
        }
        
        // Can undo (history has 5 items)
        REQUIRE(history.can_undo());
        auto prev = history.undo();
        REQUIRE(prev.has_value());
        REQUIRE(prev.value() == 3);
        
        // Can redo
        REQUIRE(history.can_redo());
        auto next = history.redo();
        REQUIRE(next.has_value());
        REQUIRE(next.value() == 4);
    }
    
    SECTION("Undo/redo work after many pushes") {
        // Push many items to test that history still functions
        for (int i = 0; i < 100; ++i) {
            history.push(i);
        }
        
        // Can undo (at least some history is preserved)
        REQUIRE(history.can_undo());
        auto prev = history.undo();
        REQUIRE(prev.has_value());
        REQUIRE(prev.value() == 98);
        
        // Can redo back
        REQUIRE(history.can_redo());
        auto next = history.redo();
        REQUIRE(next.has_value());
        REQUIRE(next.value() == 99);
    }
}

// ============================================================================
// CRITICAL INVARIANT 7: Child Operations
// ============================================================================

TEST_CASE("Child operations maintain invariants", "[invariants][children]") {
    auto zipper = make_test_tree();
    
    SECTION("Insert child at index") {
        auto child = zipper::NodeModel<TestNode>::make(make_node("inserted", 42));
        auto edited = zipper.insert_child(1, child);
        
        REQUIRE(edited.focus().children().size() == 3);
        REQUIRE(edited.focus().children()[1]->id == "inserted");
        
        // Navigate to verify consistency
        auto at_child = edited.down(1);
        REQUIRE(at_child.focus().id == "inserted");
        REQUIRE(at_child.focus().value == 42);
    }
    
    SECTION("Replace child") {
        auto replacement = zipper::NodeModel<TestNode>::make(make_node("replaced", 99));
        auto edited = zipper.replace_child(0, replacement);
        
        REQUIRE(edited.focus().children().size() == 2);
        REQUIRE(edited.focus().children()[0]->id == "replaced");
        REQUIRE(edited.focus().children()[0]->value == 99);
    }
    
    SECTION("Remove child") {
        auto edited = zipper.remove_child(0);
        
        REQUIRE(edited.focus().children().size() == 1);
        REQUIRE(edited.focus().children()[0]->id == "b");
    }
    
    SECTION("modify_focus helper") {
        auto edited = zipper.modify_focus([](const TestNode& n) {
            return TestNode{"modified", 999, n.children()};
        });
        
        REQUIRE(edited.focus().id == "modified");
        REQUIRE(edited.focus().value == 999);
        
        // Children preserved
        REQUIRE(edited.focus().children().size() == 2);
    }
}

// ============================================================================
// Performance Characteristics (not strictly invariants but important)
// ============================================================================

TEST_CASE("Performance characteristics", "[performance]") {
    auto zipper = make_test_tree();
    
    SECTION("Navigation is O(1)") {
        // These should all be constant time
        auto down = zipper.down(0);
        auto up = down.up();
        auto left = zipper.down(1).left();
        auto right = zipper.down(0).right();
        
        // Just verify they work (timing would need benchmarks)
        REQUIRE(down.depth() == 1);
        REQUIRE(up.depth() == 0);
        REQUIRE(left.focus().id == "a");
        REQUIRE(right.focus().id == "b");
    }
    
    SECTION("Depth tracking is accurate") {
        auto z = make_test_tree();  // Create new instead of copy
        REQUIRE(z.depth() == 0);
        
        z = z.down(0);
        REQUIRE(z.depth() == 1);
        
        z = z.down(0);  // No children, should be no-op
        REQUIRE(z.depth() == 1);
        
        z = z.up();
        REQUIRE(z.depth() == 0);
    }
}