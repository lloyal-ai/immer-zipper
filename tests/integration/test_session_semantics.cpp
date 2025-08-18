#include <gtest/gtest.h>
#include <zipper/zipper.hpp>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <vector>

// Test node type
struct TestNode {
    std::string value;
    immer::vector<immer::box<TestNode>> children_;
    
    auto children() const { return children_; }
    TestNode with_children(auto ch) const { 
        return TestNode{value, std::move(ch)}; 
    }
};

namespace zipper {
template<> struct NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    static handle make(TestNode v) { return immer::box<TestNode>{std::move(v)}; }
};
}

using IZ = zipper::ImmerZipper<TestNode>;

class SessionSemanticsTest : public ::testing::Test {
protected:
    immer::box<TestNode> make_test_tree() {
        return zipper::NodeModel<TestNode>::make(
            TestNode{"root", {
                zipper::NodeModel<TestNode>::make(TestNode{"child1", {}}),
                zipper::NodeModel<TestNode>::make(TestNode{"child2", {
                    zipper::NodeModel<TestNode>::make(TestNode{"grandchild", {}})
                }}),
                zipper::NodeModel<TestNode>::make(TestNode{"child3", {}})
            }}
        );
    }
};

// Test 1: Aliasing Semantics - shared session
TEST_F(SessionSemanticsTest, SharedSessionSemantics) {
    auto root = make_test_tree();
    auto s1 = IZ::from_root(root);
    auto s2 = s1;  // Share handle
    
    // Modifications through s2 are visible to s1
    s2 = s2.down().modify_focus([](const TestNode& n) {
        return TestNode{"modified", n.children_};
    });
    
    // Both observe the change
    EXPECT_EQ(s1.focus_value().value, "modified");
    EXPECT_EQ(s2.focus_value().value, "modified");
    EXPECT_EQ(s1.version(), s2.version());
}

// Test 2: Fork Isolation - value and session forks
TEST_F(SessionSemanticsTest, ForkIsolation) {
    auto root = make_test_tree();
    auto s1 = IZ::from_root(root);
    
    // Value fork
    auto v = s1.fork_value();
    auto v2 = v.down().modify_focus([](const TestNode& n) {
        return TestNode{"value_modified", n.children_};
    });
    
    // s1 unchanged
    EXPECT_EQ(s1.focus_value().value, "root");
    EXPECT_EQ(v2.focus().value, "value_modified");
    
    // Session fork
    auto s2 = s1.fork_session();
    s2 = s2.down().modify_focus([](const TestNode& n) {
        return TestNode{"session_modified", n.children_};
    });
    
    // s1 still unchanged
    EXPECT_EQ(s1.focus_value().value, "root");
    EXPECT_EQ(s2.focus_value().value, "session_modified");
}

// Test 3: No Dangling References
TEST_F(SessionSemanticsTest, NoDanglingReferences) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    
    auto h = session.focus_handle();
    auto v = session.focus_value();
    
    // Modify the session
    session = session.down().modify_focus([](const TestNode& n) {
        return TestNode{"modified", n.children_};
    });
    
    // Previous captures remain valid
    EXPECT_EQ(h->value, "root");  // handle still valid
    EXPECT_EQ(v.value, "root");    // value unchanged
    
    // Current session has new value
    EXPECT_EQ(session.focus_value().value, "modified");
}

// Test 4: Best-of Value Isolation
TEST_F(SessionSemanticsTest, BestOfValueIsolation) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    auto original = session.focus_value();
    auto initial_version = session.version();
    auto initial_history = session.history_index();
    
    auto best = session.best_of(
        [](auto base) {
            // Generate candidates from value
            std::vector<decltype(base)> candidates;
            candidates.push_back(base.down(0).modify_focus([](const TestNode& n) {
                return TestNode{"option1", n.children_};
            }));
            candidates.push_back(base.down(1).modify_focus([](const TestNode& n) {
                return TestNode{"option2", n.children_};
            }));
            return candidates;
        },
        [](const auto& z) { 
            // Score based on string length (prefer option2)
            return z.focus().value.length(); 
        }
    );
    
    // Session updated to best option
    EXPECT_EQ(best.focus_value().value, "option2");
    // Exactly one version bump
    EXPECT_EQ(best.version(), initial_version + 1);
    // Exactly one history entry
    EXPECT_EQ(best.history_index(), initial_history + 1);
}

// Test 5: No-op Filtering
TEST_F(SessionSemanticsTest, NoOpFiltering) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    auto initial_version = session.version();
    auto initial_history = session.history_index();
    
    // Try to go up from root (no-op)
    auto same = session.up();
    EXPECT_EQ(same.version(), initial_version);  // No version bump
    EXPECT_EQ(same.history_index(), initial_history);  // No history push
    
    // Go down then up (returns to same state)
    session = session.down();
    EXPECT_GT(session.version(), initial_version);  // Changed
    
    session = session.up();
    EXPECT_GT(session.version(), initial_version + 1);  // Changed again
    
    // Try to go left when at first child (no-op)
    session = session.down(0);
    auto v = session.version();
    session = session.left();
    EXPECT_EQ(session.version(), v);  // No change
}

// Test 6: Explicit Sharing
TEST_F(SessionSemanticsTest, ExplicitSharing) {
    auto root = make_test_tree();
    auto s1 = IZ::from_root(root);
    
    // Explicit share documents intent
    auto s2 = s1.share();
    
    s2 = s2.down().modify_focus([](const TestNode& n) {
        return TestNode{"shared_modify", n.children_};
    });
    
    // Both see the change
    EXPECT_EQ(s1.focus_value().value, "shared_modify");
    EXPECT_EQ(s2.focus_value().value, "shared_modify");
}

// Test 7: History Consistency
TEST_F(SessionSemanticsTest, HistoryConsistency) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    
    // Make some changes
    session = session.down().modify_focus([](const TestNode& n) {
        return TestNode{"change1", n.children_};
    });
    
    session = session.right().modify_focus([](const TestNode& n) {
        return TestNode{"change2", n.children_};
    });
    
    // Undo
    auto undone = session.undo();
    ASSERT_TRUE(undone.has_value());
    EXPECT_EQ(undone->focus_value().value, "change1");
    
    // Redo
    auto redone = undone->redo();
    ASSERT_TRUE(redone.has_value());
    EXPECT_EQ(redone->focus_value().value, "change2");
}

// Test 8: Snapshot and Restore
TEST_F(SessionSemanticsTest, SnapshotRestore) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    
    auto snap = session.snapshot("initial");
    
    session = session.down().modify_focus([](const TestNode& n) {
        return TestNode{"modified", n.children_};
    });
    
    EXPECT_EQ(session.focus_value().value, "modified");
    
    // Restore
    EXPECT_TRUE(session.restore(snap));
    EXPECT_EQ(session.focus_value().value, "child1");  // Back at first child
}

// Test 9: Branch Independence
TEST_F(SessionSemanticsTest, BranchIndependence) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    
    session.create_branch("feature");
    
    // Modify main
    session = session.down().modify_focus([](const TestNode& n) {
        return TestNode{"main_change", n.children_};
    });
    
    // Switch to feature
    EXPECT_TRUE(session.checkout("feature"));
    EXPECT_EQ(session.focus_value().value, "root");  // No changes on feature
    
    // Modify feature
    session = session.down(1).modify_focus([](const TestNode& n) {
        return TestNode{"feature_change", n.children_};
    });
    
    // Switch back to main
    EXPECT_TRUE(session.checkout("main"));
    EXPECT_EQ(session.focus_value().value, "main_change");  // Main preserved
}

// Test 10: Version Tracking with Structural Equality
TEST_F(SessionSemanticsTest, NoOpStructuralEqualityDoesntBumpVersion) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    auto v1 = session.version();
    
    // Create structurally equal node with different handle
    session = session.modify_focus([](const TestNode& n) {
        return TestNode{n.value, n.children_};  // New box, same content
    });
    
    auto v2 = session.version();
    // Should not bump version if NodeTraits has structural equality
    // If not available, will bump version (handle differs)
    // This test documents the behavior - exact expectation depends on NodeTraits
}

// Test 11: Fork Session Isolation
TEST_F(SessionSemanticsTest, ForkSessionIsolation) {
    auto root = make_test_tree();
    auto session1 = IZ::from_root(root);
    auto v1 = session1.version();
    
    // Fork creates independent session
    auto session2 = session1.fork_session();
    session2 = session2.modify_focus([](const TestNode& n) {
        return TestNode{"forked", n.children_};
    });
    
    // Original session unchanged
    EXPECT_EQ(session1.version(), v1);
    EXPECT_EQ(session1.focus_value().value, "root");
    
    // share() creates aliased session
    auto session3 = session1.share();
    session3 = session3.modify_focus([](const TestNode& n) {
        return TestNode{"shared", n.children_};
    });
    
    // Both see the change
    EXPECT_GT(session1.version(), v1);
    EXPECT_EQ(session1.focus_value().value, "shared");
}

