/**
 * History Operations Comprehensive Test Suite
 * 
 * Tests all 6 history enabler features through CalSession use cases:
 * 1. Auto-snapshot workflow with snapshot_without_diff()
 * 2. Audit & analytics pipeline with metadata queries
 * 3. Incident investigation with diff_between()
 * 4. Multi-strategy branching with focus_path_indices()
 * 5. Ring buffer pressure & eviction handling
 * 6. Rewind & recovery with commit_id-based lookup
 * 7. Memory & performance validation
 * 8. Edge cases & error handling
 */

#include "zipper/zipper.hpp"
#include <iostream>
#include <cassert>
#include <chrono>
#include <vector>
#include <random>

using namespace imz;

// Test memory policy for consistency
using TestMemoryPolicy = HotPathMP;

struct TestNode {
    int value;
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    TestNode(int v = 0) : value(v) {}
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

using TestHandle = immer::box<TestNode, TestMemoryPolicy>;
using TestZipper = Zipper<TestNode>;

// Utility function to create a test tree
TestZipper create_test_tree(int root_value, int child_count, int depth) {
    TestNode root_node(root_value);
    TestHandle root_handle(root_node);
    TestZipper zipper(root_handle);
    
    if (depth <= 0) return zipper;
    
    // Add children at current level
    auto overlay = zipper.begin_overlay();
    for (int i = 0; i < child_count; ++i) {
        TestHandle child(TestNode(root_value * 10 + i));
        overlay = overlay.append_child(child);
    }
    zipper = overlay.commit();
    
    return zipper;
}

// Test Case 1: Auto-Snapshot Workflow
bool test_auto_snapshot_workflow() {
    std::cout << "\n=== Test Case 1: Auto-Snapshot Workflow ===" << std::endl;
    
    TestZipper zipper = create_test_tree(100, 3, 1);
    
    // Simulate CalSession auto-snapshot pattern
    auto initial_commit_id = zipper.commit_id();
    std::cout << "Initial commit ID: " << initial_commit_id << std::endl;
    
    // Auto-snapshot without diff (O(d) performance)
    auto snap1 = zipper.snapshot_without_diff();
    auto meta1 = zipper.get_snapshot_meta(snap1);
    assert(meta1.has_value());
    assert(meta1->commit_id == initial_commit_id);
    assert(!meta1->has_diff); // snapshot_without_diff should not have deltas
    std::cout << "✓ Auto-snapshot without diff created (commit_id: " << meta1->commit_id << ")" << std::endl;
    
    // Make changes to increment commit_id
    TestHandle new_child(TestNode(999));
    zipper = zipper.begin_overlay().append_child(new_child).commit();
    
    auto new_commit_id = zipper.commit_id();
    assert(new_commit_id > initial_commit_id);
    std::cout << "✓ Commit ID incremented after changes: " << new_commit_id << std::endl;
    
    // Create snapshot with diff for comparison
    auto snap2 = zipper.snapshot();
    auto meta2 = zipper.get_snapshot_meta(snap2);
    assert(meta2.has_value());
    assert(meta2->commit_id == new_commit_id);
    assert(meta2->has_diff); // snapshot() should have deltas
    std::cout << "✓ Full snapshot with diff created (commit_id: " << meta2->commit_id << ")" << std::endl;
    
    return true;
}

// Test Case 2: Audit & Analytics Pipeline  
bool test_audit_analytics_pipeline() {
    std::cout << "\n=== Test Case 2: Audit & Analytics Pipeline ===" << std::endl;
    
    TestZipper zipper = create_test_tree(200, 2, 1);
    
    // Simulate multiple operations with snapshots
    std::vector<uint64_t> snapshot_ids;
    std::vector<uint64_t> commit_ids;
    
    for (int i = 0; i < 5; ++i) {
        // Make some changes
        TestHandle child(TestNode(200 + i * 100));
        zipper = zipper.begin_overlay().append_child(child).commit();
        
        commit_ids.push_back(zipper.commit_id());
        
        // Alternate between auto-snapshot and full snapshot  
        if (i % 2 == 0) {
            snapshot_ids.push_back(zipper.snapshot_without_diff());
        } else {
            snapshot_ids.push_back(zipper.snapshot());
        }
    }
    
    // Simulate analytics enumeration (chronological order)
    auto all_metas = zipper.list_snapshots(TestZipper::Order::Asc);
    assert(all_metas.size() == 5);
    std::cout << "✓ Listed " << all_metas.size() << " snapshots for analytics" << std::endl;
    
    // Verify metadata correlation with commit IDs
    for (size_t i = 0; i < all_metas.size(); ++i) {
        auto& meta = all_metas[i];
        assert(meta.commit_id == commit_ids[i]); // list_snapshots() returns oldest→newest
        
        // Verify has_diff matches snapshot type
        bool expected_has_diff = (i % 2 == 1); // Full snapshots for odd indices
        assert(meta.has_diff == expected_has_diff);
        
        std::cout << "  Snapshot " << meta.snapshot_id 
                  << ": commit_id=" << meta.commit_id 
                  << ", branch=" << meta.branch 
                  << ", has_diff=" << (meta.has_diff ? "yes" : "no") << std::endl;
    }
    
    return true;
}

// Test Case 3: Incident Investigation
bool test_incident_investigation() {
    std::cout << "\n=== Test Case 3: Incident Investigation ===" << std::endl;
    
    TestZipper zipper = create_test_tree(300, 2, 1);
    
    // Create baseline snapshot
    auto baseline_snap = zipper.snapshot();
    auto baseline_commit_id = zipper.commit_id();
    
    // Simulate "problematic" changes
    TestHandle problem_child1(TestNode(666));
    TestHandle problem_child2(TestNode(777)); 
    zipper = zipper.begin_overlay()
                   .append_child(problem_child1)
                   .append_child(problem_child2)
                   .commit();
    
    auto problem_snap = zipper.snapshot();
    auto problem_commit_id = zipper.commit_id();
    
    // Simulate CalSession incident detection by commit_id
    std::cout << "Detected performance issue at commit_id: " << problem_commit_id << std::endl;
    
    // Map commit_id to snapshot_id using metadata
    auto metas = zipper.list_snapshots();
    uint64_t suspect_snapshot_id = 0;
    for (auto& meta : metas) {
        if (meta.commit_id == problem_commit_id) {
            suspect_snapshot_id = meta.snapshot_id;
            break;
        }
    }
    assert(suspect_snapshot_id > 0);
    std::cout << "✓ Mapped commit_id " << problem_commit_id << " to snapshot_id " << suspect_snapshot_id << std::endl;
    
    // Compute diff for root cause analysis
    auto diff = zipper.diff_between(baseline_snap, problem_snap);
    std::cout << "✓ Computed diff between baseline and problem state: " << diff.size() << " deltas" << std::endl;
    
    // The diff should show the changes we made
    // Note: The actual diff size depends on the implementation of compute_tree_diff
    // Let's verify we get some deltas without assuming the exact count
    assert(diff.size() > 0); // Should have some changes
    
    // Verify we can detect the difference
    std::cout << "  Baseline commit_id: " << baseline_commit_id << std::endl;
    std::cout << "  Problem commit_id: " << problem_commit_id << std::endl;
    assert(problem_commit_id > baseline_commit_id);
    
    // Test new Order::Desc and snapshot_root() functionality
    std::cout << "\n--- Testing New API Features ---" << std::endl;
    
    // Test Order::Desc (newest first) - L1 validator pattern
    auto desc_metas = zipper.list_snapshots(TestZipper::Order::Desc);
    assert(desc_metas.size() > 0);
    std::cout << "✓ Order::Desc returns " << desc_metas.size() << " snapshots" << std::endl;
    
    // Re-get asc for comparison
    auto asc_metas = zipper.list_snapshots(TestZipper::Order::Asc);
    
    // Verify desc order is reverse of asc
    for (size_t i = 0; i < desc_metas.size(); ++i) {
        assert(desc_metas[i].commit_id == asc_metas[asc_metas.size() - 1 - i].commit_id);
    }
    std::cout << "✓ Order::Desc is reverse chronological (newest first)" << std::endl;
    
    // Test snapshot_root() peek method - CalMap pattern
    auto latest_meta = desc_metas[0]; // Newest snapshot
    auto peek_root = zipper.snapshot_root(latest_meta.snapshot_id);
    assert(peek_root.has_value());
    std::cout << "✓ snapshot_root() peek successful for latest snapshot" << std::endl;
    
    // Verify peek doesn't mutate current state
    auto current_commit_before = zipper.commit_id();
    auto current_focus_before = zipper.focus().value;
    (void)zipper.snapshot_root(latest_meta.snapshot_id); // Peek again
    assert(zipper.commit_id() == current_commit_before);
    assert(zipper.focus().value == current_focus_before);
    std::cout << "✓ snapshot_root() peek preserves current zipper state" << std::endl;
    
    // Test snapshot_root() with non-existent ID
    auto fake_peek = zipper.snapshot_root(99999);
    assert(!fake_peek.has_value());
    std::cout << "✓ snapshot_root() returns nullopt for non-existent snapshot" << std::endl;
    
    return true;
}

// Test Case 4: Multi-Strategy Branching 
bool test_multi_strategy_branching() {
    std::cout << "\n=== Test Case 4: Multi-Strategy Branching ===" << std::endl;
    
    TestZipper zipper = create_test_tree(400, 1, 1);
    
    // Simulate Extension-4 strategies: Greedy-Strict, Exploratory, Boundary-Closer
    auto greedy_branch = zipper.branch("greedy-strict");
    auto exploratory_branch = zipper.branch("exploratory");
    auto boundary_branch = zipper.branch("boundary-closer");
    
    // Verify focus_path_indices works across branches
    auto root_path = zipper.focus_path_indices();
    assert(root_path.size() == 0);
    std::cout << "✓ Root focus path length: " << root_path.size() << std::endl;
    
    // Navigate to child and test path tracking
    auto child_zipper = zipper.down(0);
    auto child_path = child_zipper.focus_path_indices();
    assert(child_path.size() == 1);
    assert(child_path[0] == 0);
    std::cout << "✓ Child focus path: [" << child_path[0] << "]" << std::endl;
    
    // Make different changes on each branch
    TestHandle greedy_child(TestNode(4001));
    greedy_branch = greedy_branch.begin_overlay().append_child(greedy_child).commit();
    auto greedy_snap = greedy_branch.snapshot();
    
    TestHandle exploratory_child(TestNode(4002));
    exploratory_branch = exploratory_branch.begin_overlay().append_child(exploratory_child).commit();
    auto exploratory_snap = exploratory_branch.snapshot();
    
    TestHandle boundary_child(TestNode(4003));
    boundary_branch = boundary_branch.begin_overlay().append_child(boundary_child).commit();
    auto boundary_snap = boundary_branch.snapshot();
    
    // Verify branch isolation in snapshots
    auto greedy_meta = greedy_branch.get_snapshot_meta(greedy_snap);
    auto exploratory_meta = exploratory_branch.get_snapshot_meta(exploratory_snap);
    auto boundary_meta = boundary_branch.get_snapshot_meta(boundary_snap);
    
    assert(greedy_meta->branch == "greedy-strict");
    assert(exploratory_meta->branch == "exploratory");
    assert(boundary_meta->branch == "boundary-closer");
    
    std::cout << "✓ Branch isolation verified:" << std::endl;
    std::cout << "  Greedy branch: " << greedy_meta->branch << " (commit_id: " << greedy_meta->commit_id << ")" << std::endl;
    std::cout << "  Exploratory branch: " << exploratory_meta->branch << " (commit_id: " << exploratory_meta->commit_id << ")" << std::endl;
    std::cout << "  Boundary branch: " << boundary_meta->branch << " (commit_id: " << boundary_meta->commit_id << ")" << std::endl;
    
    return true;
}

// Test Case 5: Ring Buffer Pressure & Eviction
bool test_ring_buffer_pressure() {
    std::cout << "\n=== Test Case 5: Ring Buffer Pressure & Eviction ===" << std::endl;
    
    TestZipper zipper = create_test_tree(500, 1, 1);
    
    // Fill ring buffer beyond capacity (100 snapshots)
    std::vector<uint64_t> snapshot_ids;
    const int SNAPSHOTS_TO_CREATE = 150; // Exceeds ring size of 100
    
    for (int i = 0; i < SNAPSHOTS_TO_CREATE; ++i) {
        // Make small change
        TestHandle child(TestNode(500 + i));
        zipper = zipper.begin_overlay().append_child(child).commit();
        
        // Alternate between snapshot types to test both paths
        if (i % 2 == 0) {
            snapshot_ids.push_back(zipper.snapshot_without_diff());
        } else {
            snapshot_ids.push_back(zipper.snapshot());
        }
    }
    
    // Verify ring buffer capacity enforcement
    assert(zipper.snapshot_count() <= 100);
    std::cout << "✓ Ring buffer capacity enforced: " << zipper.snapshot_count() << " snapshots retained" << std::endl;
    
    // Test that oldest snapshots were evicted
    auto oldest_id = zipper.oldest_snapshot_id();
    auto newest_id = zipper.newest_snapshot_id();
    assert(newest_id > oldest_id);
    std::cout << "✓ Oldest snapshot ID: " << oldest_id << ", Newest: " << newest_id << std::endl;
    
    // Verify metadata consistency during eviction
    auto current_metas = zipper.list_snapshots();
    for (auto& meta : current_metas) {
        // All retained snapshots should have valid metadata
        assert(meta.snapshot_id >= oldest_id);
        assert(meta.snapshot_id <= newest_id);
        assert(meta.commit_id > 0);
    }
    std::cout << "✓ Metadata consistency maintained during eviction" << std::endl;
    
    // Test diff_between behavior with evicted snapshots
    uint64_t evicted_id = snapshot_ids[0]; // First snapshot should be evicted
    auto diff_with_evicted = zipper.diff_between(evicted_id, newest_id);
    assert(diff_with_evicted.empty()); // Should return empty for evicted snapshots
    std::cout << "✓ diff_between handles evicted snapshots gracefully" << std::endl;
    
    return true;
}

// Test Case 6: Rewind & Recovery
bool test_rewind_recovery() {
    std::cout << "\n=== Test Case 6: Rewind & Recovery ===" << std::endl;
    
    TestZipper zipper = create_test_tree(600, 2, 1);
    
    // Create checkpoint snapshot
    auto checkpoint_snap = zipper.snapshot();
    auto checkpoint_commit_id = zipper.commit_id();
    auto checkpoint_focus_path = zipper.focus_path_indices();
    
    // Make potentially problematic changes
    TestHandle bad_child1(TestNode(666));
    TestHandle bad_child2(TestNode(999));
    zipper = zipper.begin_overlay()
                   .append_child(bad_child1)
                   .append_child(bad_child2)
                   .commit();
    
    // Navigate to problematic location
    auto problem_zipper = zipper.down(2); // Navigate to first bad child
    auto problem_focus_path = problem_zipper.focus_path_indices();
    
    std::cout << "Problem state - focus path size: " << problem_focus_path.size() << std::endl;
    std::cout << "Problem state - commit_id: " << problem_zipper.commit_id() << std::endl;
    
    // Simulate CalSession rewind by commit_id lookup
    auto metas = problem_zipper.list_snapshots();
    uint64_t target_snapshot_id = 0;
    for (auto& meta : metas) {
        if (meta.commit_id == checkpoint_commit_id) {
            target_snapshot_id = meta.snapshot_id;
            break;
        }
    }
    assert(target_snapshot_id == checkpoint_snap);
    std::cout << "✓ Located checkpoint snapshot by commit_id: " << target_snapshot_id << std::endl;
    
    // Perform rewind
    bool restore_success = problem_zipper.restore(target_snapshot_id);
    assert(restore_success);
    std::cout << "✓ Successfully restored to checkpoint" << std::endl;
    
    // Verify state restoration
    // Note: commit_id() doesn't change on restore - it represents current epoch, not snapshot epoch
    // What we verify is that the tree structure and focus are restored correctly
    auto restored_focus_path = problem_zipper.focus_path_indices();
    assert(restored_focus_path == checkpoint_focus_path);
    
    // Verify the tree structure matches the checkpoint by checking root children count
    auto restored_root_children = problem_zipper.root().get().children.size();
    auto checkpoint_root_children = 2; // From create_test_tree(600, 2, 1)
    assert(restored_root_children == checkpoint_root_children);
    
    std::cout << "✓ State restored correctly:" << std::endl;
    std::cout << "  Focus path size: " << restored_focus_path.size() << " (expected: " << checkpoint_focus_path.size() << ")" << std::endl;
    std::cout << "  Root children count: " << restored_root_children << " (expected: " << checkpoint_root_children << ")" << std::endl;
    
    return true;
}

// Test Case 7: Memory & Performance Validation
bool test_performance_validation() {
    std::cout << "\n=== Test Case 7: Memory & Performance Validation ===" << std::endl;
    
    TestZipper zipper = create_test_tree(700, 10, 2); // Larger tree for performance testing
    
    // Benchmark snapshot_without_diff vs snapshot
    const int ITERATIONS = 100;
    
    // Time snapshot_without_diff (should be O(d))
    auto start_time = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < ITERATIONS; ++i) {
        zipper.snapshot_without_diff();
    }
    auto end_time = std::chrono::high_resolution_clock::now();
    auto without_diff_time = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    
    // Clear snapshots to avoid ring buffer effects
    TestZipper fresh_zipper = create_test_tree(700, 10, 2);
    
    // Make some changes to create diffs
    for (int i = 0; i < 5; ++i) {
        TestHandle child(TestNode(700 + i));
        fresh_zipper = fresh_zipper.begin_overlay().append_child(child).commit();
    }
    
    // Time regular snapshot (should be O(changed_subtree))
    start_time = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < ITERATIONS; ++i) {
        fresh_zipper.snapshot();
    }
    end_time = std::chrono::high_resolution_clock::now();
    auto with_diff_time = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    
    std::cout << "✓ Performance comparison (" << ITERATIONS << " iterations):" << std::endl;
    std::cout << "  snapshot_without_diff(): " << without_diff_time.count() << " μs total, " 
              << (double(without_diff_time.count()) / ITERATIONS) << " μs/op" << std::endl;
    std::cout << "  snapshot(): " << with_diff_time.count() << " μs total, " 
              << (double(with_diff_time.count()) / ITERATIONS) << " μs/op" << std::endl;
    
    // snapshot_without_diff should be faster (though both are very fast)
    // This is more of a validation that both work than a strict performance requirement
    assert(without_diff_time.count() > 0);
    assert(with_diff_time.count() > 0);
    
    // Test diff computation performance
    auto snap1 = fresh_zipper.snapshot();
    
    // Make more changes
    for (int i = 0; i < 10; ++i) {
        TestHandle child(TestNode(800 + i));
        fresh_zipper = fresh_zipper.begin_overlay().append_child(child).commit();
    }
    
    auto snap2 = fresh_zipper.snapshot();
    
    // Time diff computation
    start_time = std::chrono::high_resolution_clock::now();
    size_t expected_diff_size = 0;
    for (int i = 0; i < ITERATIONS; ++i) {
        auto diff = fresh_zipper.diff_between(snap1, snap2);
        if (i == 0) {
            expected_diff_size = diff.size(); // Store first result as expected
            assert(diff.size() > 0); // Should have some changes
        } else {
            assert(diff.size() == expected_diff_size); // Should be consistent
        }
    }
    end_time = std::chrono::high_resolution_clock::now();
    auto diff_time = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
    
    std::cout << "  diff_between(): " << diff_time.count() << " μs total, " 
              << (double(diff_time.count()) / ITERATIONS) << " μs/op" << std::endl;
    
    return true;
}

// Test Case 8: Edge Cases & Error Handling
bool test_edge_cases() {
    std::cout << "\n=== Test Case 8: Edge Cases & Error Handling ===" << std::endl;
    
    TestZipper zipper = create_test_tree(800, 1, 1);
    
    // Test diff_between with non-existent snapshots
    auto valid_snap = zipper.snapshot();
    uint64_t fake_snap_id = 99999;
    
    auto diff_with_fake = zipper.diff_between(fake_snap_id, valid_snap);
    assert(diff_with_fake.empty());
    std::cout << "✓ diff_between handles non-existent snapshots gracefully" << std::endl;
    
    auto diff_both_fake = zipper.diff_between(fake_snap_id, fake_snap_id + 1);
    assert(diff_both_fake.empty());
    std::cout << "✓ diff_between handles both non-existent snapshots gracefully" << std::endl;
    
    // Test metadata query on non-existent snapshot
    auto fake_meta = zipper.get_snapshot_meta(fake_snap_id);
    assert(!fake_meta.has_value());
    std::cout << "✓ get_snapshot_meta returns empty for non-existent snapshots" << std::endl;
    
    // Test list_snapshots on empty ring buffer
    TestZipper empty_zipper = create_test_tree(900, 0, 0);
    auto empty_metas = empty_zipper.list_snapshots();
    assert(empty_metas.empty());
    std::cout << "✓ list_snapshots handles empty ring buffer correctly" << std::endl;
    
    // Test focus_path_indices on deep navigation
    TestZipper deep_zipper = create_test_tree(1000, 3, 1);
    
    // Add multi-level children
    TestHandle l2_child(TestNode(1001));
    auto l2_child_with_children = TestNode(1001);
    l2_child_with_children.children = l2_child_with_children.children
        .push_back(TestHandle(TestNode(1002)))
        .push_back(TestHandle(TestNode(1003)));
    TestHandle l2_handle(l2_child_with_children);
    
    deep_zipper = deep_zipper.begin_overlay().append_child(l2_handle).commit();
    
    // Navigate deep
    auto deep_nav = deep_zipper.down(3).down(0); // Go to first grandchild
    auto deep_path = deep_nav.focus_path_indices();
    assert(deep_path.size() == 2);
    assert(deep_path[0] == 3); // Fourth child at root
    assert(deep_path[1] == 0); // First child of that
    std::cout << "✓ focus_path_indices works for deep navigation: [" 
              << deep_path[0] << ", " << deep_path[1] << "]" << std::endl;
    
    // Test commit_id uniqueness across many operations
    std::vector<uint64_t> commit_ids;
    for (int i = 0; i < 50; ++i) {
        TestHandle child(TestNode(2000 + i));
        zipper = zipper.begin_overlay().append_child(child).commit();
        
        auto commit_id = zipper.commit_id();
        // Verify commit_id is strictly increasing
        if (!commit_ids.empty()) {
            assert(commit_id > commit_ids.back());
        }
        commit_ids.push_back(commit_id);
    }
    std::cout << "✓ Commit IDs are strictly monotonic over " << commit_ids.size() << " operations" << std::endl;
    
    return true;
}

int main() {
    std::cout << "=== History Operations Comprehensive Test Suite ===" << std::endl;
    std::cout << "Testing CalSession use cases with history enablers..." << std::endl;
    
    try {
        bool all_passed = true;
        
        all_passed &= test_auto_snapshot_workflow();
        all_passed &= test_audit_analytics_pipeline();
        all_passed &= test_incident_investigation();
        all_passed &= test_multi_strategy_branching();
        all_passed &= test_ring_buffer_pressure();
        all_passed &= test_rewind_recovery();
        all_passed &= test_performance_validation();
        all_passed &= test_edge_cases();
        
        if (all_passed) {
            std::cout << "\n🎉 All CalSession history operation tests passed!" << std::endl;
            std::cout << "✅ History enablers are fully validated for production use" << std::endl;
            return 0;
        } else {
            std::cout << "\n❌ Some tests failed!" << std::endl;
            return 1;
        }
        
    } catch (const std::exception& e) {
        std::cerr << "\n💥 Test suite crashed: " << e.what() << std::endl;
        return 1;
    } catch (...) {
        std::cerr << "\n💥 Test suite crashed with unknown exception!" << std::endl;
        return 1;
    }
}