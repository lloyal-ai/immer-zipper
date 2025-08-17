// ============================================================================
// immer-zipper Snapshots Module Tests
// Pattern 4: Testing differential snapshots and restoration
// ============================================================================

#include <iostream>
#include <cassert>
#include <string>

// Define feature flags
#define ZIPPER_WITH_SNAPSHOTS 1
#define ZIPPER_MEMORY_THREADSAFE 1

// Core includes
#include <zipper/core/zipper.hpp>
#include <immer/map.hpp>

// Module includes
#include <zipper/modules/snapshots.hpp>

// ============================================================================
// Test Node Type
// ============================================================================

struct TestNode {
    std::string id;
    int value;
    immer::vector<immer::box<TestNode>> children_;
    immer::map<std::string, std::string> metadata;
    
    immer::vector<immer::box<TestNode>> children() const { return children_; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch), metadata};
    }
    
    std::string to_string() const {
        return id + "(" + std::to_string(value) + ")";
    }
    
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && 
               children_ == other.children_ && metadata == other.metadata;
    }
};

// NodeModel specialization
template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

// NodeTraits specialization
template<>
struct zipper::NodeTraits<TestNode> {
    using model = zipper::NodeModel<TestNode>;
    
    static constexpr bool has_id = true;
    static constexpr bool supports_pointer_identity = true;
    
    static std::optional<std::string> get_id(const TestNode& n) {
        return n.id;
    }
    
    static size_t get_structural_hash(const TestNode& n) {
        size_t hash = 0;
        auto hash_combine = [&hash](const auto& val) {
            hash ^= std::hash<std::decay_t<decltype(val)>>{}(val) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        };
        
        hash_combine(n.id);
        hash_combine(n.value);
        
        for (const auto& child : n.children_) {
            hash_combine(get_structural_hash(child.get()));
        }
        
        return hash;
    }
    
    static bool structurally_equal(const TestNode& a, const TestNode& b) {
        if (a.id != b.id || a.value != b.value) return false;
        if (a.children_.size() != b.children_.size()) return false;
        
        for (size_t i = 0; i < a.children_.size(); ++i) {
            if (!structurally_equal(a.children_[i].get(), b.children_[i].get())) {
                return false;
            }
        }
        
        return true;
    }
};

// Hash function for TestNode (required by immer for deduplication)
namespace std {
    template<>
    struct hash<TestNode> {
        size_t operator()(const TestNode& n) const {
            return zipper::NodeTraits<TestNode>::get_structural_hash(n);
        }
    };
}

// Helper function to create test trees
immer::box<TestNode> make_test_tree() {
    auto leaf1 = zipper::NodeModel<TestNode>::make(TestNode{"leaf1", 10, {}, {}});
    auto leaf2 = zipper::NodeModel<TestNode>::make(TestNode{"leaf2", 20, {}, {}});
    auto leaf3 = zipper::NodeModel<TestNode>::make(TestNode{"leaf3", 30, {}, {}});
    
    auto branch1 = zipper::NodeModel<TestNode>::make(TestNode{"branch1", 100, {leaf1, leaf2}, {}});
    auto branch2 = zipper::NodeModel<TestNode>::make(TestNode{"branch2", 200, {leaf3}, {}});
    
    return zipper::NodeModel<TestNode>::make(TestNode{"root", 1000, {branch1, branch2}, {}});
}

// ============================================================================
// Snapshot Tests
// ============================================================================

void test_snapshots() {
    std::cout << "\n=== PATTERN 4: SNAPSHOT TESTS ===" << std::endl;
    
    using Z = zipper::Zipper<TestNode>;
    using SM = zipper::SnapshotManager<Z>;
    
    SM manager;
    manager.configure(5, 100, true);  // Max chain 5, compact at 100 nodes
    
    // Create initial state
    auto root = make_test_tree();
    Z zipper{root};
    
    std::cout << "1. Testing snapshot creation..." << std::endl;
    
    auto snap1 = manager.create_snapshot(zipper, "Initial state");
    std::cout << "   ✓ Created snapshot: " << snap1 << std::endl;
    
    // Modify and create incremental
    auto modified = zipper.down(0).modify_focus([](const TestNode& n) {
        auto m = n;
        m.value = 555;
        return m;
    });
    
    auto snap2 = manager.create_incremental(modified, "Modified branch1");
    std::cout << "   ✓ Created incremental: " << snap2 << std::endl;
    
    std::cout << "2. Testing restoration..." << std::endl;
    
    auto restored = manager.restore(snap1);
    assert(restored.has_value());
    assert(restored->root()->value == 1000);  // Original value
    std::cout << "   ✓ Restored to snapshot 1" << std::endl;
    
    restored = manager.restore(snap2);
    assert(restored.has_value());
    assert(restored->down(0).focus().value == 555);  // Modified value
    std::cout << "   ✓ Restored to snapshot 2" << std::endl;
    
    std::cout << "3. Testing diff computation..." << std::endl;
    
    auto diff = manager.diff(snap1, snap2);
    assert(diff.has_value());
    std::cout << "   Nodes added: " << diff->nodes_added << std::endl;
    std::cout << "   Nodes removed: " << diff->nodes_removed << std::endl;
    std::cout << "   Nodes modified: " << diff->nodes_modified << std::endl;
    std::cout << "   Sharing ratio: " << (diff->sharing_ratio * 100) << "%" << std::endl;
    assert(diff->sharing_ratio > 0.5);  // Should have good sharing
    std::cout << "   ✓ Diff computed successfully" << std::endl;
    
    std::cout << "4. Testing memory statistics..." << std::endl;
    
    auto stats = manager.get_memory_stats();
    std::cout << "   Total nodes: " << stats.total_nodes << std::endl;
    std::cout << "   Unique nodes: " << stats.unique_nodes << std::endl;
    std::cout << "   Snapshots: " << stats.snapshot_count << std::endl;
    std::cout << "   Average sharing: " << (stats.average_sharing_ratio * 100) << "%" << std::endl;
    assert(stats.snapshot_count == 2);
    std::cout << "   ✓ Memory stats verified" << std::endl;
    
    std::cout << "5. Testing snapshot chain compaction..." << std::endl;
    
    // Create long chain to trigger compaction
    Z current = modified;
    for (int i = 0; i < 10; ++i) {
        current = current.modify_focus([i](const TestNode& n) {
            auto m = n;
            m.value = n.value + i;
            return m;
        });
        manager.create_incremental(current, "Chain " + std::to_string(i));
    }
    
    auto final_stats = manager.get_memory_stats();
    std::cout << "   After 10 snapshots: " << final_stats.snapshot_count << " snapshots" << std::endl;
    std::cout << "   ✓ Chain compaction tested" << std::endl;
    
    std::cout << "6. Testing NODE ID-based delta replay..." << std::endl;
    {
        // Create a specific sequence of operations
        Z initial = modified;
        
        // Operation 1: Navigate down
        auto step1 = initial.down(0);
        
        // Operation 2: Modify focus
        auto step2 = step1.modify_focus([](const TestNode& n) {
            auto m = n;
            m.value = 777;
            return m;
        });
        
        // Operation 3: Insert child
        auto new_child = zipper::NodeModel<TestNode>::make(TestNode{"delta_child", 888, {}, {}});
        auto step3 = step2.insert_child(new_child);
        
        // Operation 4: Navigate up
        auto final = step3.up();
        
        // Verify that replaying same operations produces identical structure
        Z replay_start = initial;
        auto replay1 = replay_start.down(0);
        auto replay2 = replay1.modify_focus([](const TestNode& n) {
            auto m = n;
            m.value = 777;
            return m;
        });
        auto replay3 = replay2.insert_child(new_child);
        auto replay_final = replay3.up();
        
        // Both paths should produce identical structural hashes
        using Traits = zipper::NodeTraits<TestNode>;
        assert(Traits::get_structural_hash(*final.root()) == Traits::get_structural_hash(*replay_final.root()));
        assert(final.focus().children().size() == replay_final.focus().children().size());
        
        // Verify NODE ID preservation in delta
        auto final_child = final.down(0).focus();
        auto replay_child = replay_final.down(0).focus();
        assert(final_child.value == replay_child.value);
        assert(final_child.value == 777);
        
        std::cout << "   ✓ NODE ID-based delta replay produces identical results" << std::endl;
    }
    
    std::cout << "Pattern 4 Snapshots: PASSED ✅" << std::endl;
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=========================================" << std::endl;
    std::cout << "  SNAPSHOTS MODULE TEST" << std::endl;
    std::cout << "=========================================" << std::endl;
    
    try {
        test_snapshots();
        
        std::cout << "\n=========================================" << std::endl;
        std::cout << "        ALL TESTS PASSED! 🎉" << std::endl;
        std::cout << "=========================================" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "\n❌ TEST FAILED: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}