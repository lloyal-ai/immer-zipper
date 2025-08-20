// ============================================================================
// SMOKE TEST - This MUST compile and run for the library to be functional
// ============================================================================
// This test includes ALL headers and verifies basic functionality works.
// If this doesn't compile, the library is broken.

#include <iostream>
#include <cassert>

// Core functionality (always included)
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>

// Optional modules (conditionally included based on build flags)
#ifdef ZIPPER_WITH_CONCURRENCY
#include <zipper/modules/concurrency.hpp>
#endif

#ifdef ZIPPER_WITH_SERIALIZATION
#include <zipper/modules/serialization.hpp>
#endif

#ifdef ZIPPER_WITH_SNAPSHOTS
#include <zipper/modules/snapshots.hpp>
#endif

#ifdef ZIPPER_WITH_TRANSIENTS
#include <zipper/modules/transients.hpp>
#endif

#ifdef ZIPPER_WITH_BRANCHING
#include <zipper/modules/branching.hpp>
#endif

// Test node type
struct TestNode {
    int id;
    int value;
    immer::vector<immer::box<TestNode>> children_;
    
    immer::vector<immer::box<TestNode>> children() const { return children_; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch)};
    }
    
    // Required for immer comparisons
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
    bool operator!=(const TestNode& other) const {
        return !(*this == other);
    }
};

// Required for zipper to work
template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

// Required for some modules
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

// Hash function required by immer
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

int main() {
    std::cout << "=== SMOKE TEST ===" << std::endl;
    std::cout << "Testing configuration:" << std::endl;
    
    // Report which modules are enabled
    std::cout << "  Core: YES" << std::endl;
#ifdef ZIPPER_WITH_CONCURRENCY
    std::cout << "  Concurrency: YES" << std::endl;
#else
    std::cout << "  Concurrency: NO" << std::endl;
#endif
#ifdef ZIPPER_WITH_SERIALIZATION
    std::cout << "  Serialization: YES" << std::endl;
#else
    std::cout << "  Serialization: NO" << std::endl;
#endif
#ifdef ZIPPER_WITH_SNAPSHOTS
    std::cout << "  Snapshots: YES" << std::endl;
#else
    std::cout << "  Snapshots: NO" << std::endl;
#endif
#ifdef ZIPPER_WITH_TRANSIENTS
    std::cout << "  Transients: YES" << std::endl;
#else
    std::cout << "  Transients: NO" << std::endl;
#endif
#ifdef ZIPPER_WITH_BRANCHING
    std::cout << "  Branching: YES" << std::endl;
#else
    std::cout << "  Branching: NO" << std::endl;
#endif
    
    std::cout << "\n1. Testing core zipper..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        
        // Test navigation
        auto down = z.down(0);
        assert(down.focus().id == 2);
        
        auto up = down.up();
        assert(up.focus().id == 1);
        
        // Test modification
        auto modified = z.modify_focus([](const TestNode& n) {
            return TestNode{n.id, n.value * 2, n.children_};
        });
        assert(modified.focus().value == 20);
        
        std::cout << "  ✓ Core zipper works" << std::endl;
    }
    
    std::cout << "\n2. Testing history..." << std::endl;
    {
        zipper::History<int> history(5);
        history.push(1);
        history.push(2);
        history.push(3);
        
        auto prev = history.undo();
        assert(prev && *prev == 2);
        
        auto next = history.redo();
        assert(next && *next == 3);
        
        std::cout << "  ✓ History works" << std::endl;
    }
    
#ifdef ZIPPER_WITH_CONCURRENCY
    std::cout << "\n3. Testing concurrency..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> initial{tree};
        zipper::ConcurrentZipper<zipper::Zipper<TestNode>> cz(initial);
        
        auto result = cz.read();
        assert(result.value.focus().id == 1);
        
        std::cout << "  ✓ Concurrency module works" << std::endl;
    }
#endif
    
#ifdef ZIPPER_WITH_SERIALIZATION
    std::cout << "\n4. Testing serialization..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::PersistentZipper<zipper::Zipper<TestNode>> pz(z, "test_session");
        
        // Test that we can create it (actual save/load needs file I/O)
        assert(pz.session_id() == "test_session");
        
        std::cout << "  ✓ Serialization module compiles" << std::endl;
    }
#endif
    
#ifdef ZIPPER_WITH_SNAPSHOTS
    std::cout << "\n5. Testing snapshots..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::SnapshotManager<zipper::Zipper<TestNode>> sm;
        
        auto snap_id = sm.create_snapshot(z, "test_snap");
        assert(!snap_id.empty());
        
        auto restored = sm.restore(snap_id);
        assert(restored.has_value());
        
        std::cout << "  ✓ Snapshots module works" << std::endl;
    }
#endif
    
#ifdef ZIPPER_WITH_TRANSIENTS
    std::cout << "\n6. Testing transients..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TestNode>> tz(z);
        
        tz.begin_transaction();
        tz.modify([](const TestNode& n) {
            return TestNode{n.id, n.value * 3, n.children_};
        });
        auto result = tz.commit();
        
        assert(result.focus().value == 30);
        
        std::cout << "  ✓ Transients module works" << std::endl;
    }
#endif
    
#ifdef ZIPPER_WITH_BRANCHING
    std::cout << "\n7. Testing branching..." << std::endl;
    {
        auto tree = make_test_tree();
        zipper::Zipper<TestNode> z{tree};
        zipper::BranchingZipper<zipper::Zipper<TestNode>> bz(z);
        
        auto branch_id = bz.create_branch("test_branch");
        assert(!branch_id.empty());
        
        bool switched = bz.checkout(branch_id);
        assert(switched);
        
        std::cout << "  ✓ Branching module works" << std::endl;
    }
#endif
    
    std::cout << "\n=== ALL SMOKE TESTS PASSED ===" << std::endl;
    return 0;
}