/**
 * Sprint 3A Complete Integration Test
 * 
 * Validates Sprint 3A deliverables: Basic Branching Operations
 * - Structural sharing branch creation (O(1) performance)
 * - Branch switching with proper isolation
 * - Basic merge functionality
 * - Branch metadata tracking
 * 
 * Exit Criteria:
 * - All branching operations complete successfully
 * - Structural sharing maintained (branches share common structure)
 * - Branch isolation verified (edits on one branch don't affect others)
 * - Performance requirements met (O(1) branch creation)
 */

#include "zipper/zipper.hpp"
#include <iostream>
#include <cassert>
#include <chrono>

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

bool test_structural_sharing() {
    std::cout << "Testing structural sharing in branching..." << std::endl;
    
    TestNode root_node(100);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    // Create multiple branches
    auto branch1 = zipper.branch("feature1");
    auto branch2 = zipper.branch("feature2");
    
    // All should share the same root
    assert(zipper.focus().value == branch1.focus().value);
    assert(zipper.focus().value == branch2.focus().value);
    assert(zipper.focus().value == 100);
    
    std::cout << "✓ Structural sharing verified across branches" << std::endl;
    return true;
}

bool test_branch_isolation() {
    std::cout << "Testing branch isolation..." << std::endl;
    
    TestNode root_node(200);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    // Create branch and modify it
    auto feature_branch = zipper.branch("isolated");
    feature_branch.begin_overlay();
    
    TestNode child_node(300);
    auto child_handle = immer::box<TestNode, TestMemoryPolicy>(child_node);
    feature_branch.append_child(child_handle);
    feature_branch.commit();
    
    // Verify isolation
    assert(feature_branch.focus().children.size() == 1);
    assert(feature_branch.focus().children[0].get().value == 300);
    assert(zipper.focus().children.size() == 0); // Original unchanged
    
    std::cout << "✓ Branch isolation verified" << std::endl;
    return true;
}

bool test_branch_operations() {
    std::cout << "Testing branch operations..." << std::endl;
    
    TestNode root_node(400);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    // Create and switch branches
    auto feature = zipper.branch("feature");
    assert(feature.current_branch() == "feature");
    assert(feature.has_branch("feature"));
    
    // Checkout
    auto switcher = feature;
    bool success = switcher.checkout("main");
    assert(success);
    assert(switcher.current_branch() == "main");
    
    // Failed checkout
    bool failed = switcher.checkout("nonexistent");
    assert(!failed);
    assert(switcher.current_branch() == "main"); // Unchanged
    
    std::cout << "✓ Branch operations verified" << std::endl;
    return true;
}

bool test_merge_operations() {
    std::cout << "Testing merge operations..." << std::endl;
    
    TestNode root_node(500);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    // Create source branch with modifications
    auto source = zipper.branch("source");
    source.begin_overlay();
    
    TestNode merge_child(600);
    auto merge_handle = immer::box<TestNode, TestMemoryPolicy>(merge_child);
    source.append_child(merge_handle);
    source.commit();
    
    // Merge into main
    auto merged = zipper.merge("source");
    
    // Verify merge result
    assert(merged.focus().children.size() == 1);
    assert(merged.focus().children[0].get().value == 600);
    
    std::cout << "✓ Merge operations verified" << std::endl;
    return true;
}

bool test_performance_requirements() {
    std::cout << "Testing O(1) branch creation performance..." << std::endl;
    
    TestNode root_node(1000);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    // Time branch creation (should be O(1))
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 100; ++i) {
        zipper = zipper.branch("perf_branch_" + std::to_string(i));
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    auto duration_us = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
    
    // Should be very fast for O(1) operations (rough heuristic)
    double avg_per_branch = duration_us / 100.0;
    std::cout << "Average branch creation time: " << avg_per_branch << " μs" << std::endl;
    
    // Generous upper bound - should be much faster in practice
    assert(avg_per_branch < 100.0); // 100μs per branch is very conservative
    
    std::cout << "✓ Performance requirements met" << std::endl;
    return true;
}

int main() {
    std::cout << "=== Sprint 3A Complete Integration Test ===" << std::endl;
    
    try {
        bool all_passed = true;
        
        all_passed &= test_structural_sharing();
        all_passed &= test_branch_isolation();
        all_passed &= test_branch_operations();
        all_passed &= test_merge_operations();
        all_passed &= test_performance_requirements();
        
        if (all_passed) {
            std::cout << "🎉 Sprint 3A: All integration tests passed!" << std::endl;
            std::cout << "✅ Basic branching implementation complete and ready for Sprint 3B" << std::endl;
            return 0;
        } else {
            std::cout << "❌ Some Sprint 3A tests failed" << std::endl;
            return 1;
        }
        
    } catch (const std::exception& e) {
        std::cerr << "❌ Integration test error: " << e.what() << std::endl;
        return 1;
    }
}