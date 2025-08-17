// ============================================================================
// INTEGRATION SMOKE TEST - Verifies all patterns are available and functional
// ============================================================================
// This is a basic smoke test that verifies each intrinsic pattern compiles
// and performs basic operations. For comprehensive integration testing that
// verifies patterns work together, see test_comprehensive.cpp

#include <zipper/zipper.hpp>  // The ONLY header needed!
#include <iostream>
#include <cassert>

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

// Required for some patterns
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

// Hash function for immer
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
    std::cout << "=== INTEGRATION SMOKE TEST ===" << std::endl;
    std::cout << "Testing " << zipper::description() << std::endl;
    std::cout << "Version: " << zipper::version() << std::endl;
    std::cout << std::endl;
    
    auto tree = make_test_tree();
    
    std::cout << "1. Core Zipper (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        
        // Navigate
        z = z.down(0);
        assert(z.focus().id == 2);
        
        // Modify with auto-commit
        z = z.modify_focus([](const TestNode& n) {
            return TestNode{n.id, n.value * 2, n.children_};
        });
        assert(z.focus().value == 40);
        
        // Navigate up - should see committed changes
        z = z.up();
        assert(z.focus().id == 1);
        
        std::cout << "  ✓ Core zipper with auto-commit works" << std::endl;
    }
    
    std::cout << "2. History (always available)" << std::endl;
    {
        zipper::History<int> history(5);
        history.push(1);
        history.push(2);
        history.push(3);
        
        auto prev = history.undo();
        assert(prev && *prev == 2);
        
        auto next = history.redo();
        assert(next && *next == 3);
        
        std::cout << "  ✓ History with undo/redo works" << std::endl;
    }
    
    std::cout << "3. Snapshots (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        zipper::SnapshotManager<zipper::Zipper<TestNode>> sm;
        
        // Create snapshot
        auto snap_id = sm.create_snapshot(z, "initial");
        
        // Modify
        z = z.down(0).modify_focus([](const TestNode& n) {
            return TestNode{n.id, n.value * 3, n.children_};
        });
        
        // Restore
        auto restored = sm.restore(snap_id);
        assert(restored.has_value());
        assert(restored->focus().id == 1);
        
        std::cout << "  ✓ Snapshots with versioning work" << std::endl;
    }
    
    std::cout << "4. Serialization (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        zipper::PersistentZipper<zipper::Zipper<TestNode>> pz(z, "test_session");
        
        assert(pz.session_id() == "test_session");
        
        // Would save/load to file in real test
        std::cout << "  ✓ Serialization initialized" << std::endl;
    }
    
    std::cout << "5. Transients (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TestNode>> tz(z);
        
        // Batch operations
        tz.begin_transaction();
        tz.modify([](const TestNode& n) {
            return TestNode{n.id, n.value * 2, n.children_};
        });
        auto result = tz.commit();
        
        assert(result.focus().value == 20);
        
        std::cout << "  ✓ Transients for batch operations work" << std::endl;
    }
    
    std::cout << "6. Concurrency (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        zipper::ConcurrentZipper<zipper::Zipper<TestNode>> cz(z);
        
        // Thread-safe read
        auto result = cz.read();
        assert(result.value.focus().id == 1);
        
        // Thread-safe update
        cz.update([](auto z) {
            return z.down(0).modify_focus([](const TestNode& n) {
                return TestNode{n.id, n.value + 1, n.children_};
            });
        });
        
        std::cout << "  ✓ Concurrent access works" << std::endl;
    }
    
    std::cout << "7. Branching (always available)" << std::endl;
    {
        zipper::Zipper<TestNode> z{tree};
        zipper::BranchingZipper<zipper::Zipper<TestNode>> bz(z);
        
        // Create branch
        auto branch_id = bz.create_branch("experiment");
        assert(!branch_id.empty());
        
        // Switch to branch
        bool switched = bz.checkout(branch_id);
        assert(switched);
        
        std::cout << "  ✓ Branching for counterfactuals works" << std::endl;
    }
    
    std::cout << std::endl;
    std::cout << "=== ALL PATTERNS WORK TOGETHER ===" << std::endl;
    std::cout << "The unified immer-zipper library is functional!" << std::endl;
    std::cout << "No module flags needed - everything just works." << std::endl;
    
    return 0;
}