// ============================================================================
// SMOKE TEST - This MUST compile and run for the library to be functional
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <zipper/modules/persistence.hpp>
#include <zipper/modules/snapshots.hpp>
#include <zipper/modules/transients.hpp>
#include <zipper/modules/branching.hpp>
#include <immer/atom.hpp>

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
    bool operator!=(const TestNode& other) const {
        return !(*this == other);
    }
};

template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

template<>
struct zipper::NodeTraits<TestNode> {
    using model = zipper::NodeModel<TestNode>;
    
    static constexpr bool has_id = true;
    static constexpr bool supports_pointer_identity = true;
    
    static std::optional<std::string> get_id(const TestNode& n) {
        return std::to_string(n.id);
    }
    
    static size_t get_structural_hash(const TestNode& n) {
        size_t hash = 0;
        hash ^= std::hash<int>{}(n.id) + 0x9e3779b9;
        hash ^= std::hash<int>{}(n.value) + 0x9e3779b9;
        return hash;
    }
    
    static bool structurally_equal(const TestNode& a, const TestNode& b) {
        return a.id == b.id && a.value == b.value;
    }
};

namespace std {
    template<>
    struct hash<TestNode> {
        size_t operator()(const TestNode& n) const {
            return zipper::NodeTraits<TestNode>::get_structural_hash(n);
        }
    };
}

// Helper to create test tree
immer::box<TestNode> make_test_tree() {
    auto leaf1 = zipper::NodeModel<TestNode>::make(TestNode{3, 30, {}});
    auto leaf2 = zipper::NodeModel<TestNode>::make(TestNode{4, 40, {}});
    auto branch = zipper::NodeModel<TestNode>::make(TestNode{2, 20, {leaf1, leaf2}});
    return zipper::NodeModel<TestNode>::make(TestNode{1, 10, {branch}});
}

TEST_CASE("Smoke Test - All modules compile and work", "[smoke]") {
    
    SECTION("Core zipper functionality") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        
        SECTION("Navigation works") {
            auto down = z.down(0);
            REQUIRE(down.focus().id == 2);
            
            auto up = down.up();
            REQUIRE(up.focus().id == 1);
        }
        
        SECTION("Modification works") {
            auto modified = z.modify_focus([](const TestNode& n) {
                return TestNode{n.id, n.value * 2, n.children_};
            });
            REQUIRE(modified.focus().value == 20);
        }
    }
    
    SECTION("History module") {
        zipper::History<int> history(5);
        history.push(1);
        history.push(2);
        history.push(3);
        
        auto prev = history.undo();
        REQUIRE(prev.has_value());
        REQUIRE(*prev == 2);
        
        auto next = history.redo();
        REQUIRE(next.has_value());
        REQUIRE(*next == 3);
    }
    
    SECTION("Thread-safety with immer::atom") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> initial{tree};
        immer::atom<immer::box<zipper::Zipper<TestNode>>> atomic_z{
            immer::box<zipper::Zipper<TestNode>>(initial)
        };
        
        auto current = atomic_z.load();
        REQUIRE((*current)->focus().id == 1);
    }
    
    SECTION("Persistence module") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::PersistentZipper<zipper::Zipper<TestNode>> pz(z, "test_session");
        
        REQUIRE(pz.session_id() == "test_session");
    }
    
    SECTION("Snapshots module") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::SnapshotManager<zipper::Zipper<TestNode>> sm;
        
        auto snap_id = sm.create_snapshot(z, "test_snap");
        REQUIRE(!snap_id.empty());
        
        auto restored = sm.restore(snap_id);
        REQUIRE(restored.has_value());
    }
    
    SECTION("Transients module") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TestNode>> tz(z);
        
        tz.begin_transaction();
        tz.modify([](const TestNode& n) {
            return TestNode{n.id, n.value * 3, n.children_};
        });
        auto result = tz.commit();
        
        REQUIRE(result.focus().value == 30);
    }
    
    SECTION("Branching module") {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::BranchingZipper<zipper::Zipper<TestNode>> bz(z);
        
        auto branch_id = bz.create_branch("test_branch");
        REQUIRE(!branch_id.empty());
        
        bool switched = bz.checkout(branch_id);
        REQUIRE(switched);
    }
}