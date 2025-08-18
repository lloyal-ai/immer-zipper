// ============================================================================
// IMMERZIPPER FACADE COMPREHENSIVE TEST
// ============================================================================
// Tests all features of the ImmerZipper unified facade including:
// - Session semantics (shared mutable handles)
// - Fork operations (fork_value vs fork_session)
// - Version tracking and change detection
// - Structural equality optimization
// - History operations (undo/redo)
// - Concurrent session handling
// - Snapshots and branching

#include <zipper/zipper.hpp>
#include <iostream>
#include <cassert>
#include <thread>
#include <chrono>
#include <vector>
#include <atomic>
#include <mutex>

// Test node with structural equality support
struct FacadeTestNode {
    int id;
    std::string value;
    immer::vector<immer::box<FacadeTestNode>> children_;
    
    immer::vector<immer::box<FacadeTestNode>> children() const { return children_; }
    FacadeTestNode with_children(immer::vector<immer::box<FacadeTestNode>> ch) const {
        return FacadeTestNode{id, value, std::move(ch)};
    }
    
    bool operator==(const FacadeTestNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<FacadeTestNode> {
    using handle = immer::box<FacadeTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FacadeTestNode v) {
        return immer::box<FacadeTestNode>{std::move(v)};
    }
};

// NodeTraits for structural equality
template<>
struct NodeTraits<FacadeTestNode> {
    using model = NodeModel<FacadeTestNode>;
    
    static constexpr bool has_structural_equality = true;
    static constexpr bool supports_pointer_identity = true;
    static constexpr bool has_id = true;
    
    static std::optional<std::string> get_id(const FacadeTestNode& n) {
        return std::to_string(n.id);
    }
    
    static size_t get_structural_hash(const FacadeTestNode& n) {
        size_t hash = 0;
        hash ^= std::hash<int>{}(n.id) + 0x9e3779b9;
        hash ^= std::hash<std::string>{}(n.value) + 0x9e3779b9;
        return hash;
    }
    
    static bool structurally_equal(const FacadeTestNode& a, const FacadeTestNode& b) {
        return a.id == b.id && a.value == b.value;
    }
};
}

using IZ = zipper::ImmerZipper<FacadeTestNode>;

// Helper to create test tree
immer::box<FacadeTestNode> make_test_tree() {
    using namespace zipper;
    
    auto leaf1 = NodeModel<FacadeTestNode>::make(FacadeTestNode{3, "leaf1", {}});
    auto leaf2 = NodeModel<FacadeTestNode>::make(FacadeTestNode{4, "leaf2", {}});
    auto leaf3 = NodeModel<FacadeTestNode>::make(FacadeTestNode{5, "leaf3", {}});
    
    auto child1 = NodeModel<FacadeTestNode>::make(
        FacadeTestNode{1, "child1", {leaf1, leaf2}});
    auto child2 = NodeModel<FacadeTestNode>::make(
        FacadeTestNode{2, "child2", {leaf3}});
    
    return NodeModel<FacadeTestNode>::make(
        FacadeTestNode{0, "root", {child1, child2}});
}

// Test 1: Session Semantics
void test_session_semantics() {
    std::cout << "\n1. Testing Session Semantics..." << std::endl;
    
    auto tree = make_test_tree();
    auto session1 = IZ::from_root(tree);
    auto session2 = session1;  // Share session (same SharedState)
    
    // Verify both point to same state
    auto v1 = session1.version();
    auto v2 = session2.version();
    assert(v1 == v2);
    
    // Modify through session1
    session1 = session1.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "modified_root", n.children_};
    });
    
    // Session2 should see the change (shared state)
    assert(session2.focus_value().value == "modified_root");
    assert(session2.version() == session1.version());
    
    std::cout << "  ✓ Shared session semantics work correctly" << std::endl;
}

// Test 2: Fork Operations
void test_fork_operations() {
    std::cout << "\n2. Testing Fork Operations..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Test fork_value (returns immutable Zipper)
    auto immutable_zipper = session.fork_value();
    // Verify it's a different type (Zipper not ImmerZipper)
    auto modified_zipper = immutable_zipper.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "modified_via_fork", n.children_};
    });
    
    // Original session should be unchanged
    assert(session.focus_value().value == "root");
    
    // Test fork_session (returns new ImmerZipper with independent SharedState)
    auto forked_session = session.fork_session();
    forked_session = forked_session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "modified_forked_session", n.children_};
    });
    
    // Original session should still be unchanged
    assert(session.focus_value().value == "root");
    // Forked session has its own state
    assert(forked_session.focus_value().value == "modified_forked_session");
    
    std::cout << "  ✓ fork_value and fork_session work correctly" << std::endl;
}

// Test 3: Version Tracking
void test_version_tracking() {
    std::cout << "\n3. Testing Version Tracking..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    auto initial_version = session.version();
    
    // Modification should increment version
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "v2", n.children_};
    });
    
    auto v2 = session.version();
    assert(v2 > initial_version);
    
    // Navigation shouldn't change version
    session = session.down(0);
    assert(session.version() == v2);
    
    // Another modification
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "child1_v2", n.children_};
    });
    
    auto v3 = session.version();
    assert(v3 > v2);
    
    std::cout << "  ✓ Version tracking works correctly" << std::endl;
}

// Test 4: Structural Equality Optimization (No-op detection)
void test_structural_equality() {
    std::cout << "\n4. Testing Structural Equality Optimization..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    auto initial_version = session.version();
    
    // Modify to same structural value (should be no-op)
    session = session.modify_focus([](const FacadeTestNode& n) {
        // Return same id and value (structurally equal)
        return FacadeTestNode{n.id, n.value, n.children_};
    });
    
    // Version should NOT change (no-op detected)
    assert(session.version() == initial_version);
    
    // Modify children but keep same structural value
    session = session.modify_focus([](const FacadeTestNode& n) {
        // Same id and value, even with same children
        return FacadeTestNode{n.id, n.value, n.children_};
    });
    
    // Still no version change
    assert(session.version() == initial_version);
    
    // Now make a real change
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "actually_different", n.children_};
    });
    
    // Version should change now
    assert(session.version() > initial_version);
    
    std::cout << "  ✓ Structural equality optimization works" << std::endl;
}

// Test 5: History Operations
void test_history_operations() {
    std::cout << "\n5. Testing History Operations..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Make several modifications
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "v1", n.children_};
    });
    
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "v2", n.children_};
    });
    
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "v3", n.children_};
    });
    
    assert(session.focus_value().value == "v3");
    
    // Test undo
    auto undone = session.undo();
    assert(undone.has_value());
    session = *undone;
    assert(session.focus_value().value == "v2");
    
    // Undo again
    undone = session.undo();
    assert(undone.has_value());
    session = *undone;
    assert(session.focus_value().value == "v1");
    
    // Test redo
    auto redone = session.redo();
    assert(redone.has_value());
    session = *redone;
    assert(session.focus_value().value == "v2");
    
    // Test can_undo/can_redo
    assert(session.can_undo());
    assert(session.can_redo());
    
    std::cout << "  ✓ History operations work correctly" << std::endl;
}

// Test 6: Wait for Change (with timeout)
void test_wait_for_change() {
    std::cout << "\n6. Testing Wait for Change..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    auto shared_session = session.share();  // Explicitly share
    
    auto initial_version = session.version();
    
    // Test immediate timeout (should return nullopt)
    auto result = session.wait_for_change(
        initial_version, 
        std::chrono::milliseconds(0)
    );
    assert(!result.has_value());
    
    // Test with actual change in another thread
    std::atomic<bool> change_made{false};
    std::thread changer([shared_session, &change_made]() mutable {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        shared_session = shared_session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "changed_async", n.children_};
        });
        change_made = true;
    });
    
    // Wait for change with sufficient timeout
    result = session.wait_for_change(
        initial_version,
        std::chrono::milliseconds(200)
    );
    
    changer.join();
    
    assert(change_made);
    assert(result.has_value());
    assert(result->focus().value == "changed_async");
    
    std::cout << "  ✓ Wait for change works correctly" << std::endl;
}

// Test 7: Concurrent Sessions
void test_concurrent_sessions() {
    std::cout << "\n7. Testing Concurrent Sessions..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    const int num_threads = 4;
    const int mods_per_thread = 10;
    std::vector<std::thread> threads;
    std::atomic<int> total_mods{0};
    
    // Multiple threads modifying shared session
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([session, t, mods_per_thread, &total_mods]() mutable {
            for (int i = 0; i < mods_per_thread; ++i) {
                session = session.modify_focus([t, i](const FacadeTestNode& n) {
                    return FacadeTestNode{
                        n.id, 
                        "thread_" + std::to_string(t) + "_mod_" + std::to_string(i),
                        n.children_
                    };
                });
                total_mods++;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        });
    }
    
    // Wait for all threads
    for (auto& t : threads) {
        t.join();
    }
    
    assert(total_mods == num_threads * mods_per_thread);
    
    // Verify final state is from one of the threads
    auto final_value = session.focus_value().value;
    assert(final_value.find("thread_") == 0);
    assert(final_value.find("_mod_") != std::string::npos);
    
    std::cout << "  ✓ Concurrent sessions work correctly" << std::endl;
}

// Test 8: Snapshots
void test_snapshots() {
    std::cout << "\n8. Testing Snapshots..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Create initial snapshot
    auto snap1 = session.snapshot("initial");
    
    // Modify
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "modified", n.children_};
    });
    
    // Create second snapshot
    auto snap2 = session.snapshot("after_modification");
    
    // More modifications
    session = session.down(0).modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "child_modified", n.children_};
    });
    
    // Restore first snapshot
    assert(session.restore(snap1));
    assert(session.focus_value().value == "root");
    
    // Restore second snapshot
    assert(session.restore(snap2));
    assert(session.focus_value().value == "modified");
    
    // List snapshots
    auto snapshots = session.list_snapshots();
    assert(snapshots.size() >= 2);
    
    std::cout << "  ✓ Snapshots work correctly" << std::endl;
}

// Test 9: Branching
void test_branching() {
    std::cout << "\n9. Testing Branching..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Modify main branch
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "main_branch", n.children_};
    });
    
    // Create new branch
    session.create_branch("feature");
    
    // Switch to feature branch
    assert(session.checkout("feature"));
    
    // Modify feature branch
    session = session.modify_focus([](const FacadeTestNode& n) {
        return FacadeTestNode{n.id, "feature_branch", n.children_};
    });
    
    assert(session.focus_value().value == "feature_branch");
    
    // Switch back to main
    assert(session.checkout("main"));
    assert(session.focus_value().value == "main_branch");
    
    // List branches
    auto branches = session.list_branches();
    assert(branches.size() >= 2);
    bool has_main = false, has_feature = false;
    for (const auto& branch : branches) {
        if (branch == "main") has_main = true;
        if (branch == "feature") has_feature = true;
    }
    assert(has_main && has_feature);
    
    std::cout << "  ✓ Branching works correctly" << std::endl;
}

// Test 10: Focus Access Methods
void test_focus_access() {
    std::cout << "\n10. Testing Focus Access Methods..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Test focus_handle (returns handle)
    auto handle = session.focus_handle();
    assert(handle->value == "root");
    
    // Test focus_value (returns copy)
    auto value = session.focus_value();
    assert(value.value == "root");
    
    // Navigate and test again
    session = session.down(0);
    handle = session.focus_handle();
    assert(handle->value == "child1");
    
    value = session.focus_value();
    assert(value.value == "child1");
    
    // Test root() accessor
    auto root_handle = session.root();
    assert(root_handle->value == "root");
    
    std::cout << "  ✓ Focus access methods work correctly" << std::endl;
}

int main() {
    std::cout << "=== IMMERZIPPER FACADE COMPREHENSIVE TEST ===" << std::endl;
    
    try {
        test_session_semantics();
        test_fork_operations();
        test_version_tracking();
        test_structural_equality();
        test_history_operations();
        test_wait_for_change();
        test_concurrent_sessions();
        test_snapshots();
        test_branching();
        test_focus_access();
        
        std::cout << "\n=== ALL TESTS PASSED ===" << std::endl;
        std::cout << "ImmerZipper facade is working correctly!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "Test failed with exception: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}