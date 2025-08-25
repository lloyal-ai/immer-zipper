// ============================================================================
// Critical Bug Test: SpineTxn Focus Preservation
// ============================================================================
// This test demonstrates the bug where SpineTxn loses focus position when
// siblings are inserted or removed. This is a CRITICAL bug for Calibrate's
// micro-beam speculation pattern.
//
// Expected: Focus should remain on the same logical node after sibling changes
// Actual: Focus ends up at wrong position (uses stale indices)

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/modules/transients.hpp>

// Simple test node
struct FocusTestNode {
    int id;
    immer::vector<immer::box<FocusTestNode>> children_;
    
    // Phase 1: Return by const& for zero allocations
    const immer::vector<immer::box<FocusTestNode>>& children() const { return children_; }
    FocusTestNode with_children(immer::vector<immer::box<FocusTestNode>> ch) const {
        return FocusTestNode{id, std::move(ch)};
    }
    
    bool operator==(const FocusTestNode& other) const {
        return id == other.id && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<FocusTestNode> {
    using handle = immer::box<FocusTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FocusTestNode v) {
        return immer::box<FocusTestNode>{std::move(v)};
    }
};
}

TEST_CASE("SpineTxn focus lost on sibling insertion", "[critical][bug][focus]") {
    using Z = zipper::Zipper<FocusTestNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    // Create tree: root with 3 children
    auto child0 = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{100, {}});
    auto child1 = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{200, {}});
    auto child2 = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{300, {}});
    auto root = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{1, {child0, child1, child2}});
    
    Z zipper{root};
    
    SECTION("Insert before focused node") {
        // Navigate to child[1] (id=200)
        auto z = zipper.down(1);
        REQUIRE(z.focus().id == 200);
        
        // Start transaction and navigate to child[1]
        TZ tz{zipper};
        tz.begin_transaction();
        tz.down(1);
        REQUIRE(tz.focus().id == 200);
        
        // Go back up and insert new child at position 0
        tz.up();
        auto new_child = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{50, {}});
        tz.insert_child(new_child, 0);
        
        // Navigate to what WAS at index 1 (id=200)
        // After insertion, it should now be at index 2
        tz.down(2);  // THIS IS THE BUG: We need to use adjusted index
        
        // Commit and check focus
        auto result = tz.commit();
        
        // BUG: Focus is NOT on the node we navigated to (id=200)
        // The current implementation loses track of the focus position
        // when siblings are modified
        REQUIRE(result.focus().id == 200);  // EXPECTED TO FAIL
    }
    
    SECTION("Remove before focused node") {
        // Navigate to child[2] (id=300)
        auto z = zipper.down(2);
        REQUIRE(z.focus().id == 300);
        
        // Start transaction and navigate to child[2]
        TZ tz{zipper};
        tz.begin_transaction();
        tz.down(2);
        REQUIRE(tz.focus().id == 300);
        
        // Go back up and remove child at position 0
        tz.up();
        tz.remove_child(0);
        
        // Navigate to what WAS at index 2 (id=300)
        // After removal, it should now be at index 1
        tz.down(1);  // THIS IS THE BUG: We need to use adjusted index
        
        // Commit and check focus
        auto result = tz.commit();
        
        // BUG: Focus is NOT on the node we navigated to (id=300)
        REQUIRE(result.focus().id == 300);  // EXPECTED TO FAIL
    }
    
    SECTION("Multiple operations with navigation") {
        // This demonstrates the bug in a more complex scenario
        TZ tz{zipper};
        tz.begin_transaction();
        
        // Navigate to child[1] and modify it
        tz.down(1);
        REQUIRE(tz.focus().id == 200);
        tz.modify([](const FocusTestNode& n) {
            return FocusTestNode{201, n.children_};  // Change id to 201
        });
        
        // Go to parent, add a sibling before
        tz.up();
        auto new_child = zipper::NodeModel<FocusTestNode>::make(FocusTestNode{99, {}});
        tz.insert_child(new_child, 0);
        
        // Try to navigate back to the modified node
        // It WAS at index 1, but after insertion should be at index 2
        tz.down(2);  // BUG: Need anchor remapping
        
        auto result = tz.commit();
        
        // The focused node should be the one we modified (id=201)
        REQUIRE(result.focus().id == 201);  // EXPECTED TO FAIL
    }
}

TEST_CASE("SpineTxn anchor remapping needed", "[critical][bug][focus]") {
    INFO("This test documents the need for anchor remapping in SpineTxn::commit()");
    INFO("The spec provides a complete solution with ~65 lines of anchor remapping logic");
    INFO("Without this, Calibrate's micro-beam speculation will break");
    
    // This test intentionally fails to document the bug
    REQUIRE(false);
}