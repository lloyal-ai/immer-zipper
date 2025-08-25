// ============================================================================
// INTEGRATION SMOKE TEST - Verifies all patterns are available
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>

// Simple test node
struct IntegrationTestNode {
    int value;
    immer::vector<immer::box<IntegrationTestNode>> children_;
    
    immer::vector<immer::box<IntegrationTestNode>> children() const { return children_; }
    IntegrationTestNode with_children(immer::vector<immer::box<IntegrationTestNode>> ch) const {
        return IntegrationTestNode{value, std::move(ch)};
    }
    
    bool operator==(const IntegrationTestNode& other) const {
        return value == other.value && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<IntegrationTestNode> {
    using handle = immer::box<IntegrationTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(IntegrationTestNode v) {
        return immer::box<IntegrationTestNode>{std::move(v)};
    }
};
}

TEST_CASE("Integration Smoke Test", "[integration][smoke]") {
    using Z = zipper::Zipper<IntegrationTestNode>;
    
    SECTION("All navigation patterns work") {
        auto leaf1 = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{1, {}});
        auto leaf2 = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{2, {}});
        auto branch = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{3, {leaf1, leaf2}});
        auto root = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{4, {branch}});
        
        Z zipper{root};
        
        // Test navigation
        auto down = zipper.down(0);
        REQUIRE(down.focus().value == 3);
        
        auto down_again = down.down(0);
        REQUIRE(down_again.focus().value == 1);
        
        auto right = down_again.right();
        REQUIRE(right.focus().value == 2);
        
        auto up = right.up();
        REQUIRE(up.focus().value == 3);
        
        auto to_root = std::move(up).to_root();
        REQUIRE(to_root.focus().value == 4);
    }
    
    SECTION("Modification patterns work") {
        auto leaf = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{1, {}});
        auto root = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{2, {leaf}});
        
        Z zipper{root};
        
        // Add child
        auto new_child = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{3, {}});
        auto with_child = zipper.append_child(new_child);
        REQUIRE(with_child.num_children() == 2);
        
        // Modify focus
        auto modified = zipper.modify_focus([](const IntegrationTestNode& n) {
            return IntegrationTestNode{n.value * 10, n.children_};
        });
        REQUIRE(modified.focus().value == 20);
    }
    
    SECTION("Try navigation methods work") {
        auto root = zipper::NodeModel<IntegrationTestNode>::make(IntegrationTestNode{1, {}});
        Z zipper{root};
        
        auto maybe_down = zipper.try_down(0);
        REQUIRE(!maybe_down.has_value()); // No children
        
        auto maybe_up = zipper.try_up();
        REQUIRE(!maybe_up.has_value()); // At root
    }
}