#include <gtest/gtest.h>
#include <zipper/zipper.hpp>
#include <thread>
#include <chrono>
#include <atomic>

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

TEST(FixesTest, CanDownUsesFocusHandle) {
    // Test that can_down() doesn't create unnecessary copies
    auto root = zipper::NodeModel<TestNode>::make(
        TestNode{"root", {
            zipper::NodeModel<TestNode>::make(TestNode{"child", {}})
        }}
    );
    
    auto session = IZ::from_root(root);
    
    // This should use focus_handle internally, not focus()
    EXPECT_TRUE(session.can_down());
    
    session = session.down();
    EXPECT_FALSE(session.can_down());  // child has no children
}

TEST(FixesTest, SubscribeReceivesChanges) {
    auto root = zipper::NodeModel<TestNode>::make(TestNode{"root", {}});
    auto session = IZ::from_root(root);
    
    std::atomic<int> callback_count{0};
    std::atomic<bool> received_change{false};
    
    // Subscribe to changes
    auto subscription = session.subscribe([&](const auto& z) {
        callback_count++;
        if (z.focus().value == "modified") {
            received_change = true;
        }
    });
    
    // Make a change in another thread
    std::thread modifier([session]() mutable {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        session = session.modify_focus([](const TestNode& n) {
            return TestNode{"modified", n.children_};
        });
    });
    
    // Wait for callback
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    
    EXPECT_TRUE(received_change.load());
    EXPECT_GT(callback_count.load(), 0);
    
    modifier.join();
    // subscription destructor will stop the worker thread
}

TEST(FixesTest, ModifyFocusNoOpDoesntUpdateHistory) {
    auto root = zipper::NodeModel<TestNode>::make(TestNode{"root", {}});
    auto session = IZ::from_root(root);
    
    auto initial_version = session.version();
    auto initial_history = session.history_index();
    
    // Modify to same value (no-op)
    session = session.modify_focus([](const TestNode& n) {
        return n;  // Return unchanged
    });
    
    // Should not update version or history
    EXPECT_EQ(session.version(), initial_version);
    EXPECT_EQ(session.history_index(), initial_history);
    
    // Real modification should update
    session = session.modify_focus([](const TestNode& n) {
        return TestNode{"changed", n.children_};
    });
    
    EXPECT_GT(session.version(), initial_version);
    EXPECT_GT(session.history_index(), initial_history);
}

TEST(FixesTest, ReplaceFocusNoOpDoesntUpdateHistory) {
    auto root = zipper::NodeModel<TestNode>::make(TestNode{"root", {}});
    auto session = IZ::from_root(root);
    
    auto initial_version = session.version();
    auto initial_history = session.history_index();
    
    // Replace with effectively same node
    auto same_node = session.focus_value();
    session = session.replace_focus(same_node);
    
    // Should not update version or history (same focus_handle and depth)
    EXPECT_EQ(session.version(), initial_version);
    EXPECT_EQ(session.history_index(), initial_history);
}