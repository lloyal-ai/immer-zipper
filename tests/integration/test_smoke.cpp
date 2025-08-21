// ============================================================================
// INTEGRATION SMOKE TEST - Verifies all patterns are available and functional
// ============================================================================

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>

// Test node type
struct TestNode {
    int id;
    int value;
    immer::vector<immer::box<TestNode>> children_;
    
    immer::vector<immer::box<TestNode>> children() const { return children_; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch)};
    }
    
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
};

// Required for zipper
template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

// Helper to create test tree
immer::box<TestNode> make_test_tree() {
    auto leaf1 = zipper::NodeModel<TestNode>::make(TestNode{3, 30, {}});
    auto leaf2 = zipper::NodeModel<TestNode>::make(TestNode{4, 40, {}});
    auto branch = zipper::NodeModel<TestNode>::make(TestNode{2, 20, {leaf1, leaf2}});
    return zipper::NodeModel<TestNode>::make(TestNode{1, 10, {branch}});
}

TEST_CASE("Integration Smoke Test - Core Zipper", "[integration][smoke]") {
    auto tree = make_test_tree();
    
    SECTION("Basic navigation works") {
        zipper::Zipper<TestNode> z{tree};
        
        CHECK(z.focus().id == 1);
        CHECK(z.focus().value == 10);
        
        // Navigate down
        z = z.down(0);
        CHECK(z.focus().id == 2);
        CHECK(z.focus().value == 20);
        
        // Navigate back up
        z = z.up();
        CHECK(z.focus().id == 1);
    }
    
    SECTION("Modification works") {
        zipper::Zipper<TestNode> z{tree};
        
        z = z.down(0);
        z = z.modify_focus([](const TestNode& n) {
            return TestNode{n.id, n.value * 2, n.children_};
        });
        
        CHECK(z.focus().value == 40);
        
        // Original tree unchanged (immutable)
        zipper::Zipper<TestNode> z2{tree};
        z2 = z2.down(0);
        CHECK(z2.focus().value == 20);
    }
    
    SECTION("Child operations work") {
        zipper::Zipper<TestNode> z{tree};
        
        auto new_child = zipper::NodeModel<TestNode>::make(TestNode{5, 50, {}});
        z = z.insert_child(new_child);
        
        CHECK(z.focus().children().size() == 2);
    }
}

TEST_CASE("Integration Smoke Test - History", "[integration][smoke]") {
    SECTION("Undo/redo works") {
        zipper::History<int> history(10);
        
        history.push(1);
        history.push(2);
        history.push(3);
        
        CHECK(history.can_undo());
        
        auto prev = history.undo();
        REQUIRE(prev.has_value());
        CHECK(prev.value() == 2);
        
        CHECK(history.can_redo());
        auto next = history.redo();
        REQUIRE(next.has_value());
        CHECK(next.value() == 3);
    }
}