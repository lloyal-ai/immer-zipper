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

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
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
        // Use operator== which compares everything including children
        return a == b;
    }
};
}

// Use SharedImmerZipper since these tests expect shared semantics
using IZ = zipper::SharedImmerZipper<FacadeTestNode>;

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

TEST_CASE("ImmerZipper Facade - Session Semantics", "[facade][session]") {
    auto tree = make_test_tree();
    auto session1 = IZ::from_root(tree);
    auto session2 = session1;  // Share session (same SharedState)
    
    SECTION("Shared sessions point to same state") {
        auto v1 = session1.version();
        auto v2 = session2.version();
        CHECK(v1 == v2);
    }
    
    SECTION("Modifications are visible across shared sessions") {
        session1 = session1.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "modified_root", n.children_};
        });
        
        CHECK(session2.focus_value().value == "modified_root");
        CHECK(session2.version() == session1.version());
    }
}

TEST_CASE("ImmerZipper Facade - Fork Operations", "[facade][fork]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("fork_value returns immutable Zipper") {
        auto immutable_zipper = session.fork_value();
        auto modified_zipper = immutable_zipper.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "modified_via_fork", n.children_};
        });
        
        // Original session should be unchanged
        CHECK(session.focus_value().value == "root");
    }
    
    SECTION("fork_session creates independent session") {
        auto forked_session = session.fork_session();
        forked_session = forked_session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "modified_forked_session", n.children_};
        });
        
        CHECK(session.focus_value().value == "root");
        CHECK(forked_session.focus_value().value == "modified_forked_session");
    }
}

TEST_CASE("ImmerZipper Facade - Version Tracking", "[facade][version]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    auto initial_version = session.version();
    
    SECTION("Modifications increment version") {
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "v2", n.children_};
        });
        
        auto v2 = session.version();
        CHECK(v2 > initial_version);
        
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "v3", n.children_};
        });
        
        auto v3 = session.version();
        CHECK(v3 > v2);
    }
    
    SECTION("Navigation doesn't change version") {
        session = session.down(0);
        CHECK(session.version() == initial_version);
        
        session = session.up();
        CHECK(session.version() == initial_version);
    }
}

TEST_CASE("ImmerZipper Facade - Structural Equality", "[facade][equality]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    auto initial_version = session.version();
    
    SECTION("No-op modifications don't change version") {
        // Modify to same structural value - properly construct with all fields
        session = session.modify_focus([](const FacadeTestNode& n) {
            // Return exact same node by copy-constructing all fields
            return n;  // This should trigger the equality check
        });
        
        // No-op modifications don't increment version (structural equality optimization)
        CHECK(session.version() == initial_version);
    }
    
    SECTION("Real modifications change version") {
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "actually_different", n.children_};
        });
        
        CHECK(session.version() > initial_version);
    }
}

TEST_CASE("ImmerZipper Facade - History Operations", "[facade][history]") {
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
    
    SECTION("Undo works") {
        CHECK(session.focus_value().value == "v3");
        
        auto undone = session.undo();
        REQUIRE(undone.has_value());
        session = *undone;
        CHECK(session.focus_value().value == "v2");
        
        undone = session.undo();
        REQUIRE(undone.has_value());
        session = *undone;
        CHECK(session.focus_value().value == "v1");
    }
    
    SECTION("Redo works") {
        auto undone = session.undo();
        REQUIRE(undone.has_value());
        session = *undone;
        
        auto redone = session.redo();
        REQUIRE(redone.has_value());
        session = *redone;
        CHECK(session.focus_value().value == "v3");
    }
    
    SECTION("can_undo and can_redo work") {
        CHECK(session.can_undo());
        
        auto undone = session.undo();
        REQUIRE(undone.has_value());
        session = *undone;
        
        CHECK(session.can_undo());
        CHECK(session.can_redo());
    }
}

TEST_CASE("ImmerZipper Facade - Wait for Change", "[facade][wait]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    auto shared_session = session.share();
    
    auto initial_version = session.version();
    
    SECTION("Immediate timeout returns nullopt") {
        auto result = session.wait_for_change(
            initial_version, 
            std::chrono::milliseconds(0)
        );
        CHECK(!result.has_value());
    }
    
    SECTION("Wait detects changes from another thread") {
        std::atomic<bool> change_made{false};
        std::thread changer([shared_session, &change_made]() mutable {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            shared_session = shared_session.modify_focus([](const FacadeTestNode& n) {
                return FacadeTestNode{n.id, "changed_async", n.children_};
            });
            change_made = true;
        });
        
        auto result = session.wait_for_change(
            initial_version,
            std::chrono::milliseconds(200)
        );
        
        changer.join();
        
        CHECK(change_made);
        REQUIRE(result.has_value());
        CHECK(result->focus().value == "changed_async");
    }
}

TEST_CASE("ImmerZipper Facade - Concurrent Sessions", "[facade][concurrent]") {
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
    
    for (auto& t : threads) {
        t.join();
    }
    
    CHECK(total_mods == num_threads * mods_per_thread);
    
    // Verify final state is from one of the threads
    auto final_value = session.focus_value().value;
    CHECK(final_value.find("thread_") == 0);
    CHECK(final_value.find("_mod_") != std::string::npos);
}

TEST_CASE("ImmerZipper Facade - Snapshots", "[facade][snapshots]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("Create and restore snapshots") {
        auto snap1 = session.snapshot("initial");
        
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "modified", n.children_};
        });
        
        auto snap2 = session.snapshot("after_modification");
        
        session = session.down(0).modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "child_modified", n.children_};
        });
        
        // Restore first snapshot
        CHECK(session.restore(snap1));
        CHECK(session.focus_value().value == "root");
        
        // Restore second snapshot
        CHECK(session.restore(snap2));
        CHECK(session.focus_value().value == "modified");
    }
    
    SECTION("List snapshots") {
        session.snapshot("snap1");
        session.snapshot("snap2");
        
        auto snapshots = session.list_snapshots();
        CHECK(snapshots.size() >= 2);
    }
}

TEST_CASE("ImmerZipper Facade - Branching", "[facade][branching]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("Create and switch branches") {
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "main_branch", n.children_};
        });
        
        session.create_branch("feature");
        CHECK(session.checkout("feature"));
        
        session = session.modify_focus([](const FacadeTestNode& n) {
            return FacadeTestNode{n.id, "feature_branch", n.children_};
        });
        
        CHECK(session.focus_value().value == "feature_branch");
        
        CHECK(session.checkout("main"));
        CHECK(session.focus_value().value == "main_branch");
    }
    
    SECTION("List branches") {
        session.create_branch("feature");
        
        auto branches = session.list_branches();
        CHECK(branches.size() >= 2);
        
        bool has_main = false, has_feature = false;
        for (const auto& branch : branches) {
            if (branch == "main") has_main = true;
            if (branch == "feature") has_feature = true;
        }
        CHECK(has_main);
        CHECK(has_feature);
    }
}

TEST_CASE("ImmerZipper Facade - Focus Access", "[facade][focus]") {
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    SECTION("focus_handle returns handle") {
        auto handle = session.focus_handle();
        CHECK(handle->value == "root");
        
        session = session.down(0);
        handle = session.focus_handle();
        CHECK(handle->value == "child1");
    }
    
    SECTION("focus_value returns copy") {
        auto value = session.focus_value();
        CHECK(value.value == "root");
        
        session = session.down(0);
        value = session.focus_value();
        CHECK(value.value == "child1");
    }
    
    SECTION("root accessor works") {
        session = session.down(0).down(1);
        auto root_handle = session.root();
        CHECK(root_handle->value == "root");
    }
}