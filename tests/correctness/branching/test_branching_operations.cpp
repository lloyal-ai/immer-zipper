/**
 * Sprint 3A: Branching Operations Correctness Test
 * 
 * Tests basic branching functionality using immer-zipper's structural sharing:
 * - branch() - O(1) branch creation via structural sharing
 * - checkout() - O(1) branch switching 
 * - merge() - Basic branch merging
 * - Branch metadata tracking and validation
 */

#include "zipper/zipper.hpp"
#include <iostream>
#include <cassert>

using namespace imz;

// Test memory policy for consistency
using TestMemoryPolicy = HotPathMP;

struct TestNode {
    int value;
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    TestNode(int v = 0) : value(v) {}
    
    TestNode with_value(int v) const {
        TestNode result = *this;
        result.value = v;
        return result;
    }
    
    TestNode with_children(immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> c) const {
        TestNode result = *this;
        result.children = std::move(c);
        return result;
    }
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

int main() {
    std::cout << "Testing Sprint 3A: Branching Operations..." << std::endl;
    
    try {
        // Create initial zipper with test root
        TestNode root_node(42);
        auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
        Zipper<TestNode> zipper(root_handle);
        
        std::cout << "✓ Created initial zipper on 'main' branch" << std::endl;
        assert(zipper.current_branch() == "main");
        
        // Test branch creation
        auto feature_branch = zipper.branch("feature");
        assert(feature_branch.current_branch() == "feature");
        assert(feature_branch.has_branch("feature"));
        assert(feature_branch.branch_count() >= 1);
        std::cout << "✓ Created 'feature' branch via structural sharing" << std::endl;
        
        // Test that original zipper is unchanged (structural sharing)
        assert(zipper.current_branch() == "main");
        assert(!zipper.has_branch("feature")); // Original doesn't have the new branch
        std::cout << "✓ Original zipper unchanged after branching (structural sharing)" << std::endl;
        
        // Test that both zippers have same root structure (shared)
        assert(zipper.focus().value == feature_branch.focus().value);
        assert(zipper.focus().value == 42);
        std::cout << "✓ Root structure shared between branches" << std::endl;
        
        // Test branch checkout
        auto checkout_zipper = feature_branch;
        bool checkout_success = checkout_zipper.checkout("main");
        assert(checkout_success);
        assert(checkout_zipper.current_branch() == "main");
        std::cout << "✓ Checkout to 'main' branch successful" << std::endl;
        
        // Test checkout to non-existent branch
        bool bad_checkout = checkout_zipper.checkout("nonexistent");
        assert(!bad_checkout);
        assert(checkout_zipper.current_branch() == "main"); // Should remain unchanged
        std::cout << "✓ Checkout to non-existent branch fails gracefully" << std::endl;
        
        // Test making edits on a branch to test true isolation
        auto dev_branch = zipper.branch("dev");
        dev_branch.begin_overlay();
        
        TestNode child_node(100);
        auto child_handle = immer::box<TestNode, TestMemoryPolicy>(child_node);
        dev_branch.append_child(child_handle);
        dev_branch.commit();
        
        std::cout << "✓ Made edit on 'dev' branch" << std::endl;
        
        // Verify dev branch has the child, but original doesn't (proper isolation)
        assert(dev_branch.focus().children.size() == 1);
        assert(dev_branch.focus().children[0].get().value == 100);
        assert(zipper.focus().children.size() == 0); // Original unchanged
        std::cout << "✓ Branch isolation verified - edits don't affect other branches" << std::endl;
        
        // Test merge operation - merge from dev_branch's perspective (it knows about dev)
        auto merged = dev_branch.merge("dev");
        // After merge, should have the dev branch's root (which is itself, so unchanged)
        assert(merged.focus().children.size() == 1);
        assert(merged.focus().children[0].get().value == 100);
        std::cout << "✓ Merged 'dev' branch (self-merge test)" << std::endl;
        
        // Test duplicate branch creation (should return unchanged)
        auto duplicate = feature_branch.branch("feature");
        assert(duplicate.current_branch() == "feature");
        assert(duplicate.branch_count() == feature_branch.branch_count());
        std::cout << "✓ Duplicate branch creation handled gracefully" << std::endl;
        
        // Test branch metadata
        auto multi_branch = zipper.branch("branch1").branch("branch2").branch("branch3");
        assert(multi_branch.current_branch() == "branch3");
        assert(multi_branch.branch_count() >= 3);
        assert(multi_branch.has_branch("branch1"));
        assert(multi_branch.has_branch("branch2"));
        assert(multi_branch.has_branch("branch3"));
        std::cout << "✓ Multiple branch creation and metadata tracking" << std::endl;
        
        std::cout << "🎉 Sprint 3A: Branching Operations tests passed!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "❌ Error: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}