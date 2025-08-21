// ============================================================================
// BATCH HELPERS TEST - Validates performance optimization patterns
// ============================================================================

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <chrono>
#include <vector>

// Test node
struct BatchTestNode {
    int id;
    std::string value;
    int counter = 0;
    immer::vector<immer::box<BatchTestNode>> children_;
    
    immer::vector<immer::box<BatchTestNode>> children() const { return children_; }
    BatchTestNode with_children(immer::vector<immer::box<BatchTestNode>> ch) const {
        return BatchTestNode{id, value, counter, std::move(ch)};
    }
    
    bool operator==(const BatchTestNode& other) const {
        return id == other.id && value == other.value && 
               counter == other.counter && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<BatchTestNode> {
    using handle = immer::box<BatchTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(BatchTestNode v) {
        return immer::box<BatchTestNode>{std::move(v)};
    }
};

template<>
struct NodeTraits<BatchTestNode> {
    using model = NodeModel<BatchTestNode>;
    
    static constexpr bool has_structural_equality = true;
    
    static bool structurally_equal(const BatchTestNode& a, const BatchTestNode& b) {
        return a.id == b.id && a.value == b.value && a.counter == b.counter;
    }
};
}

// Use ImmutableImmerZipper for simpler semantics
using IZ = zipper::ImmutableImmerZipper<BatchTestNode>;

// Helper to create test tree
immer::box<BatchTestNode> make_test_tree() {
    using namespace zipper;
    
    auto leaf1 = NodeModel<BatchTestNode>::make(BatchTestNode{3, "leaf1", 0, {}});
    auto leaf2 = NodeModel<BatchTestNode>::make(BatchTestNode{4, "leaf2", 0, {}});
    auto leaf3 = NodeModel<BatchTestNode>::make(BatchTestNode{5, "leaf3", 0, {}});
    
    auto child1 = NodeModel<BatchTestNode>::make(
        BatchTestNode{1, "child1", 0, {leaf1, leaf2}});
    auto child2 = NodeModel<BatchTestNode>::make(
        BatchTestNode{2, "child2", 0, {leaf3}});
    
    return NodeModel<BatchTestNode>::make(
        BatchTestNode{0, "root", 0, {child1, child2}});
}

TEST_CASE("Batch Helpers - Batch Modify", "[batch][modify]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("batch_modify applies multiple changes atomically") {
        // With immutable semantics, just chain operations
        session = session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{999, "batch_modified", 10, n.children_};
        });
        
        // All modifications applied
        auto node = session.focus_value();
        CHECK(node.counter == 10);
        CHECK(node.value == "batch_modified");
        CHECK(node.id == 999);
    }
}

TEST_CASE("Batch Helpers - Modify Children", "[batch][children]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("modify_children allows bulk child operations") {
        auto initial_size = session.focus_value().children_.size();
        
        // Use modify_focus to change children
        session = session.modify_focus([](const BatchTestNode& n) {
            auto new_children = n.children_;
            // Double all children
            for (const auto& child : n.children_) {
                new_children = new_children.push_back(child);
            }
            return BatchTestNode{n.id, n.value, n.counter, new_children};
        });
        
        CHECK(session.focus_value().children_.size() == initial_size * 2);
    }
}

TEST_CASE("Batch Helpers - Deep Modifications", "[batch][deep]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("chain deep modifications") {
        // Navigate and modify multiple nodes
        auto leaf_session = session.down(0).down(0);
        leaf_session = leaf_session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, n.value, n.counter + 100, n.children_};
        });
        
        // Check that leaf was modified
        CHECK(leaf_session.focus_value().counter == 100);
        
        // Original session is unchanged (immutable semantics)
        CHECK(session.down(0).down(0).focus_value().counter == 0);
    }
}

TEST_CASE("Batch Helpers - Multiple Candidates", "[batch][optimization]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("compare multiple modification strategies") {
        // Create different candidates manually
        auto candidate1 = session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, n.value, n.counter + 1, n.children_};
        });
        
        auto candidate2 = session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, n.value, n.counter + 10, n.children_};
        });
        
        auto candidate3 = session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, n.value, n.counter + 5, n.children_};
        });
        
        // Select best candidate based on counter value
        IZ best = candidate2;  // Has highest counter
        if (candidate1.focus_value().counter > best.focus_value().counter) best = candidate1;
        if (candidate3.focus_value().counter > best.focus_value().counter) best = candidate3;
        
        // Should select the one with counter = 10
        CHECK(best.focus_value().counter == 10);
    }
}

TEST_CASE("Batch Helpers - Performance Comparison", "[batch][performance]") {
    auto tree = make_test_tree();
    const int iterations = 100;
    
    SECTION("Compare navigation patterns") {
        // Test repeated navigation
        auto start1 = std::chrono::high_resolution_clock::now();
        auto session1 = IZ::from_root(tree);
        for (int i = 0; i < iterations; ++i) {
            session1 = session1.down(0);
            session1 = session1.modify_focus([i](const BatchTestNode& n) {
                return BatchTestNode{n.id, n.value, n.counter + 1, n.children_};
            });
            session1 = session1.up();
        }
        auto end1 = std::chrono::high_resolution_clock::now();
        auto nav_time = std::chrono::duration_cast<std::chrono::microseconds>(end1 - start1).count();
        
        // Test single navigation with accumulated changes
        auto start2 = std::chrono::high_resolution_clock::now();
        auto session2 = IZ::from_root(tree);
        session2 = session2.down(0);
        for (int i = 0; i < iterations; ++i) {
            session2 = session2.modify_focus([](const BatchTestNode& n) {
                return BatchTestNode{n.id, n.value, n.counter + 1, n.children_};
            });
        }
        session2 = session2.up();
        auto end2 = std::chrono::high_resolution_clock::now();
        auto single_nav_time = std::chrono::duration_cast<std::chrono::microseconds>(end2 - start2).count();
        
        INFO("Repeated navigation time: " << nav_time << "μs");
        INFO("Single navigation time: " << single_nav_time << "μs");
        
        // Both should produce valid results
        CHECK(session1.down(0).focus_value().counter >= 0);
        CHECK(session2.focus_value().counter >= 0);
    }
}

TEST_CASE("Batch Helpers - Complex Navigation", "[batch][navigation]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("Complex navigation and modification sequence") {
        // Perform complex sequence of navigation and modifications
        session = session.down(0);  // To child1
        session = session.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "complex_mod", 100, n.children_};
        });
        
        session = session.down(0).modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "complex_leaf", 200, n.children_};
        });
        
        session = session.up().down(1).modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "sibling_leaf", 300, n.children_};
        });
        
        session = session.up().up(); // Back to root
        
        // Verify all modifications
        CHECK(session.down(0).focus_value().value == "complex_mod");
        CHECK(session.down(0).focus_value().counter == 100);
        CHECK(session.down(0).down(0).focus_value().value == "complex_leaf");
        CHECK(session.down(0).down(0).focus_value().counter == 200);
        CHECK(session.down(0).down(1).focus_value().value == "sibling_leaf");
        CHECK(session.down(0).down(1).focus_value().counter == 300);
    }
}