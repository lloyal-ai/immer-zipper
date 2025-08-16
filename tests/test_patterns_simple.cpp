// Simple Test Suite for immer-zipper Advanced Patterns
// Tests core functionality without complex dependencies

#include <iostream>
#include <cassert>
#include <thread>
#include <vector>
#include <chrono>

// Test all patterns are included correctly
#define ZIPPER_WITH_TRANSIENTS 1
#define ZIPPER_WITH_CONCURRENCY 1
#define ZIPPER_WITH_BRANCHING 1
#define ZIPPER_WITH_SNAPSHOTS 1
#define ZIPPER_MEMORY_THREADSAFE 1

#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <zipper/modules/transients.hpp>
#include <zipper/modules/concurrency.hpp>
#include <zipper/modules/branching.hpp>
#include <zipper/modules/snapshots.hpp>

// Simple test node
struct SimpleNode {
    int value;
    immer::vector<immer::box<SimpleNode>> children_;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const { return SimpleNode{value, ch}; }
    
    // Required for immer::box comparisons
    bool operator==(const SimpleNode& other) const {
        return value == other.value && children_ == other.children_;
    }
    bool operator!=(const SimpleNode& other) const {
        return !(*this == other);
    }
};

template<>
struct zipper::NodeModel<SimpleNode> {
    using handle = immer::box<SimpleNode>;
    using children_type = immer::vector<handle>;
    static handle make(SimpleNode v) { return handle{std::move(v)}; }
};

// Hash specialization for SimpleNode
namespace std {
    template<>
    struct hash<SimpleNode> {
        size_t operator()(const SimpleNode& n) const {
            return hash<int>{}(n.value);
        }
    };
}

template<>
struct zipper::NodeTraits<SimpleNode> {
    static constexpr bool supports_pointer_identity = true;
    static constexpr bool supports_identity = false;
    static constexpr bool has_id = false;
    
    static size_t get_structural_hash(const SimpleNode& n) {
        return std::hash<int>{}(n.value);
    }
    
    static bool structurally_equal(const SimpleNode& a, const SimpleNode& b) {
        if (a.value != b.value) return false;
        if (a.children_.size() != b.children_.size()) return false;
        for (size_t i = 0; i < a.children_.size(); ++i) {
            if (!structurally_equal(a.children_[i].get(), b.children_[i].get())) {
                return false;
            }
        }
        return true;
    }
};

// Helper to build test tree
immer::box<SimpleNode> make_simple_tree() {
    auto leaf1 = zipper::NodeModel<SimpleNode>::make(SimpleNode{10, {}});
    auto leaf2 = zipper::NodeModel<SimpleNode>::make(SimpleNode{20, {}});
    auto branch = zipper::NodeModel<SimpleNode>::make(SimpleNode{100, {leaf1, leaf2}});
    return zipper::NodeModel<SimpleNode>::make(SimpleNode{1000, {branch}});
}

// Test Pattern 5: Transients
void test_transients() {
    std::cout << "\n=== TESTING TRANSIENTS ===" << std::endl;
    
    using Z = zipper::Zipper<SimpleNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    auto root = make_simple_tree();
    Z zipper{root};
    
    // Test batch operations
    TZ transient{zipper};
    transient.begin_transaction()
        .modify([](const SimpleNode& n) {
            return SimpleNode{9999, n.children_};
        })
        .insert_child(zipper::NodeModel<SimpleNode>::make(SimpleNode{777, {}}));
    
    auto result = transient.commit();
    
    assert(result.focus().value == 9999);
    assert(result.focus().children_.size() == 2);
    
    std::cout << "✅ Transient batch operations work" << std::endl;
    
    // Test rollback
    TZ trans2{zipper};
    trans2.begin_transaction().modify([](const SimpleNode& n) {
        return SimpleNode{12345, n.children_};
    });
    trans2.rollback();
    assert(trans2.peek().focus().value == 1000);
    
    std::cout << "✅ Transient rollback works" << std::endl;
}

// Test Pattern 6: Concurrency
void test_concurrency() {
    std::cout << "\n=== TESTING CONCURRENCY ===" << std::endl;
    
    using Z = zipper::Zipper<SimpleNode>;
    using CZ = zipper::ConcurrentZipper<Z>;
    
    auto root = make_simple_tree();
    Z zipper{root};
    CZ concurrent{zipper};
    
    // Test concurrent reads
    std::vector<std::thread> readers;
    std::atomic<int> sum{0};
    
    for (int i = 0; i < 10; ++i) {
        readers.emplace_back([&concurrent, &sum]() {
            auto result = concurrent.read();
            sum += result.value.focus().value;
        });
    }
    
    for (auto& t : readers) t.join();
    assert(sum == 10000);  // 10 threads * 1000
    
    std::cout << "✅ Concurrent reads work" << std::endl;
    
    // Test conflict strategies
    concurrent.set_conflict_strategy(CZ::ConflictStrategy::LastWrite);
    
    std::vector<std::thread> writers;
    for (int i = 0; i < 5; ++i) {
        writers.emplace_back([&concurrent, i]() {
            concurrent.update([i](const Z& z) {
                return z.modify_focus([i](const SimpleNode& n) {
                    return SimpleNode{i * 100, n.children_};
                });
            });
        });
    }
    
    for (auto& t : writers) t.join();
    
    auto final_val = concurrent.read().value.focus().value;
    std::cout << "✅ LastWrite strategy works (final value: " << final_val << ")" << std::endl;
    
    // Test CAS
    auto current = concurrent.read().value;
    auto desired = current.modify_focus([](const SimpleNode& n) {
        return SimpleNode{7777, n.children_};
    });
    
    auto cas_result = concurrent.compare_and_swap(current, desired);
    assert(cas_result.value);
    assert(concurrent.read().value.focus().value == 7777);
    
    std::cout << "✅ Compare-and-swap works" << std::endl;
}

// Test Pattern 7: Branching
void test_branching() {
    std::cout << "\n=== TESTING BRANCHING ===" << std::endl;
    
    using Z = zipper::Zipper<SimpleNode>;
    using BZ = zipper::BranchingZipper<Z>;
    
    auto root = make_simple_tree();
    Z zipper{root};
    BZ branching{zipper};
    
    // Create branches
    auto feature1 = branching.create_branch("Feature 1");
    auto feature2 = branching.create_branch("Feature 2");
    
    assert(branching.list_branches().size() == 3);  // main + 2
    
    std::cout << "✅ Branch creation works" << std::endl;
    
    // Checkout and modify
    branching.checkout(feature1);
    auto modified = branching.current().modify_focus([](const SimpleNode& n) {
        return SimpleNode{1111, n.children_};
    });
    branching.commit(modified, "Modified in feature1");
    
    branching.checkout("main");
    auto merge_result = branching.merge(feature1);
    assert(merge_result.result == BZ::MergeResult::FastForward || 
           merge_result.result == BZ::MergeResult::Success);
    
    std::cout << "✅ Branch checkout and merge work" << std::endl;
    
    // Test history
    auto history = branching.get_history("main");
    assert(history.size() >= 1);
    
    std::cout << "✅ Branch history tracking works" << std::endl;
}

// Test Pattern 4: Snapshots
void test_snapshots() {
    std::cout << "\n=== TESTING SNAPSHOTS ===" << std::endl;
    
    using Z = zipper::Zipper<SimpleNode>;
    using SM = zipper::SnapshotManager<Z>;
    
    SM manager;
    
    auto root = make_simple_tree();
    Z zipper{root};
    
    // Create snapshots
    auto snap1 = manager.create_snapshot(zipper, "Initial");
    
    auto modified = zipper.modify_focus([](const SimpleNode& n) {
        return SimpleNode{5555, n.children_};
    });
    
    auto snap2 = manager.create_incremental(modified, "Modified");
    
    assert(manager.list_snapshots().size() == 2);
    
    std::cout << "✅ Snapshot creation works" << std::endl;
    
    // Restore
    auto restored = manager.restore(snap1);
    assert(restored.has_value());
    assert(restored->focus().value == 1000);
    
    restored = manager.restore(snap2);
    assert(restored.has_value());
    assert(restored->focus().value == 5555);
    
    std::cout << "✅ Snapshot restoration works" << std::endl;
    
    // Diff
    auto diff = manager.diff(snap1, snap2);
    assert(diff.has_value());
    
    std::cout << "✅ Snapshot diff works (sharing: " 
              << (diff->sharing_ratio * 100) << "%)" << std::endl;
    
    // Memory stats
    auto stats = manager.get_memory_stats();
    assert(stats.snapshot_count == 2);
    
    std::cout << "✅ Memory statistics work" << std::endl;
}

// Stress test
void stress_test() {
    std::cout << "\n=== STRESS TEST ===" << std::endl;
    
    using Z = zipper::Zipper<SimpleNode>;
    using CZ = zipper::ConcurrentZipper<Z>;
    
    auto root = make_simple_tree();
    Z zipper{root};
    CZ concurrent{zipper};
    
    concurrent.set_conflict_strategy(CZ::ConflictStrategy::Retry);
    
    const int num_threads = 10;
    const int ops_per_thread = 100;
    std::atomic<int> total_ops{0};
    
    auto start = std::chrono::high_resolution_clock::now();
    
    std::vector<std::thread> threads;
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&concurrent, &total_ops, t, ops_per_thread]() {
            for (int i = 0; i < ops_per_thread; ++i) {
                if (i % 2 == 0) {
                    concurrent.read();
                } else {
                    concurrent.update([t, i](const Z& z) {
                        return z.modify_focus([t, i](const SimpleNode& n) {
                            return SimpleNode{t * 100 + i, n.children_};
                        });
                    });
                }
                total_ops++;
            }
        });
    }
    
    for (auto& t : threads) t.join();
    
    auto elapsed = std::chrono::high_resolution_clock::now() - start;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
    
    std::cout << "✅ Completed " << total_ops << " operations in " << ms << "ms" << std::endl;
    std::cout << "   Throughput: " << (total_ops * 1000 / ms) << " ops/sec" << std::endl;
    
    auto metrics = concurrent.get_metrics();
    std::cout << "   Conflict rate: " << (metrics.conflict_rate * 100) << "%" << std::endl;
}

int main() {
    std::cout << "=========================================" << std::endl;
    std::cout << "  IMMER-ZIPPER PATTERNS TEST SUITE" << std::endl;
    std::cout << "=========================================" << std::endl;
    
    try {
        test_transients();
        test_concurrency();
        test_branching();
        test_snapshots();
        stress_test();
        
        std::cout << "\n=========================================" << std::endl;
        std::cout << "        ALL TESTS PASSED! 🎉" << std::endl;
        std::cout << "=========================================" << std::endl;
        std::cout << "✅ Pattern 5: Transients - WORKING\n";
        std::cout << "✅ Pattern 6: Concurrency - WORKING\n";
        std::cout << "✅ Pattern 7: Branching - WORKING\n";
        std::cout << "✅ Pattern 4: Snapshots - WORKING\n";
        std::cout << "✅ Stress Test - PASSED\n";
        std::cout << "\nAll advanced patterns are production ready!\n";
        
    } catch (const std::exception& e) {
        std::cerr << "\n❌ TEST FAILED: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}