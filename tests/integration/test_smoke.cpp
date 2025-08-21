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

TEST_CASE("Integration Smoke Test - ImmerZipper Facade", "[integration][smoke][facade]") {
    auto tree = make_test_tree();
    using IZ = zipper::ImmerZipper<TestNode>;
    
    SECTION("Navigation preserves immutability") {
        auto session = IZ::from_root(tree);
        auto session2 = session.down(0);
        
        CHECK(session.depth() == 0);
        CHECK(session2.depth() == 1);
        CHECK(session.focus_value().id == 1);
        CHECK(session2.focus_value().id == 2);
    }
    
    SECTION("Modifications update version") {
        auto session = IZ::from_root(tree);
        auto v1 = session.version();
        
        session = session.down(0).modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children_};
        });
        
        auto v2 = session.version();
        CHECK(v2 > v1);
        CHECK(session.focus_value().value == 999);
    }
    
    SECTION("History operations work") {
        auto session = IZ::from_root(tree);
        
        session = session.modify_focus([](const TestNode& n) {
            return TestNode{n.id, 100, n.children_};
        });
        
        CHECK(session.can_undo());
        
        auto prev = session.undo();
        REQUIRE(prev.has_value());
        CHECK(prev->focus_value().value == 10);
        
        CHECK(prev->can_redo());
        auto next = prev->redo();
        REQUIRE(next.has_value());
        CHECK(next->focus_value().value == 100);
    }
    
    SECTION("Branching works") {
        auto session = IZ::from_root(tree);
        
        session.create_branch("feature");
        CHECK(session.checkout("feature"));
        
        auto branches = session.list_branches();
        CHECK(branches.size() >= 2);
        
        bool has_main = std::find(branches.begin(), branches.end(), "main") != branches.end();
        bool has_feature = std::find(branches.begin(), branches.end(), "feature") != branches.end();
        CHECK(has_main);
        CHECK(has_feature);
    }
    
    SECTION("Snapshots work") {
        auto session = IZ::from_root(tree);
        
        auto snap_id = session.snapshot("initial");
        CHECK(!snap_id.empty());
        
        session = session.modify_focus([](const TestNode& n) {
            return TestNode{n.id, 999, n.children_};
        });
        
        CHECK(session.focus_value().value == 999);
        
        // Restore affects the shared state, but we need to refresh our view
        CHECK(session.restore(snap_id));
        
        // The current_zipper_ still points to the modified tree
        // We need to get the current state from the shared atomic
        auto restored_z = session.current();
        CHECK(restored_z.focus().value == 10);
    }
}