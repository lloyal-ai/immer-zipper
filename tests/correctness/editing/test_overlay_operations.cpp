/**
 * Overlay Operations Tests
 * 
 * Tests correctness of overlay operations including:
 * - Overlay idempotence
 * - Insert, remove, append operations
 * - Commit correctness
 * - Structural sharing preservation
 */

#include <zipper/zipper.hpp>
#include <cassert>
#include <iostream>

// Test node structure
struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

// Helper to create tree with N children at root
TestHandle create_tree_with_n_children(size_t n) {
    TestNode root{0, {}};
    for (size_t i = 0; i < n; ++i) {
        TestNode child{static_cast<int>(i + 1), {}};
        root.children = root.children.push_back(TestHandle{child});
    }
    return TestHandle{root};
}

void test_overlay_idempotent() {
    auto root = create_tree_with_n_children(5);
    TestZipper z(root);
    
    z.begin_overlay();
    assert(z.has_overlay());
    
    z.begin_overlay();  // Second call
    assert(z.has_overlay());  // Still true, idempotent
    
    std::cout << "✅ Overlay idempotence test passed\n";
}

void test_commit_correctness() {
    auto root = create_tree_with_n_children(3);
    TestZipper z(root);
    
    auto new_child = TestHandle{TestNode{42, {}}};
    z.begin_overlay().insert_child(1, new_child).commit();
    
    // Verify tree has 4 children now
    assert(z.root().get().children.size() == 4);
    assert(z.root().get().children[1].get().value == 42);
    
    std::cout << "✅ Commit correctness test passed\n";
}

void test_structural_sharing() {
    auto root = create_tree_with_n_children(10);
    TestZipper z1(root);
    
    auto new_child = TestHandle{TestNode{99, {}}};
    TestZipper z2 = z1;
    z2.begin_overlay().insert_child(0, new_child).commit();
    
    // Unchanged children should share identity
    for (size_t i = 1; i < 10; ++i) {
        assert(&z1.root().get().children[i-1].get() == 
               &z2.root().get().children[i].get());
    }
    
    std::cout << "✅ Structural sharing test passed\n";
}

void test_overlay_discard() {
    auto root = create_tree_with_n_children(5);
    TestZipper z(root);
    
    z.begin_overlay();
    assert(z.has_overlay());
    
    auto new_child = TestHandle{TestNode{99, {}}};
    z.insert_child(0, new_child);
    z.discard_overlay();
    
    assert(!z.has_overlay());
    // Tree should be unchanged after discard
    assert(z.root().get().children.size() == 5);
    
    std::cout << "✅ Overlay discard test passed\n";
}

// TDD Tests - Expected to FAIL with current fast-path implementation
void test_depth_focus_only_edit_root_visibility() {
    std::cout << "--- Testing depth>0 focus-only edit root visibility (EXPECTED TO FAIL) ---\n";
    
    // Create tree: root(0) -> child(100) -> grandchild(200) 
    TestHandle grandchild{TestNode{200, {}}};
    TestNode child{100, {}};
    child.children = child.children.push_back(grandchild);
    TestNode root{0, {}};
    root.children = root.children.push_back(TestHandle{child});
    
    TestZipper z(TestHandle{root});
    z = z.down(0).down(0);  // Focus on grandchild (depth=2, value=200)
    
    // Focus-only edit: change grandchild value 200 -> 999
    z.begin_overlay().with_focus(TestNode{999}).commit();
    
    // CRITICAL: Change must be visible from root
    // This WILL FAIL with current fast-path - ancestors still point to old value
    int actual_value = z.root().get().children[0].get().children[0].get().value;
    std::cout << "Expected grandchild value: 999, Actual: " << actual_value << "\n";
    assert(actual_value == 999 && "Focus-only edit at depth>0 must be visible from root");
    
    std::cout << "✅ Depth focus-only edit root visibility test passed\n";
}

void test_branch_metadata_after_focus_edit() {
    std::cout << "--- Testing branch metadata consistency after focus edit (EXPECTED TO FAIL) ---\n";
    
    TestHandle root{TestNode{100, {}}};
    TestZipper z(root);
    
    // Create branch and modify focus
    auto branch_z = z.branch("test_branch");
    branch_z.begin_overlay().with_focus(TestNode{200}).commit();
    
    // Branch metadata should reflect the new root
    assert(branch_z.has_branch("test_branch"));
    
    // Try to checkout and verify the branch has the updated root
    auto checkout_success = branch_z.checkout("test_branch");
    std::cout << "Checkout success: " << checkout_success << ", Focus value: " << branch_z.focus().value << "\n";
    assert(checkout_success && "Branch checkout should succeed with updated metadata");
    assert(branch_z.focus().value == 200 && "Branch should have updated root after focus edit");
    
    std::cout << "✅ Branch metadata after focus edit test passed\n";
}

void test_focus_edit_telemetry_accuracy() {
    std::cout << "--- Testing telemetry accuracy for focus-only edits (EXPECTED TO FAIL) ---\n";
    
    TestHandle root{TestNode{0, {TestHandle{TestNode{100, {}}}}}};
    TestZipper z(root);
    z = z.down(0);  // Focus on child at depth=1
    
    z.begin_overlay().with_focus(TestNode{200}).commit();
    
    const auto& telemetry = z.last_commit_telemetry();
    std::cout << "Telemetry - depth: " << telemetry.depth_d 
              << ", commit_time: " << telemetry.t_commit_us 
              << ", epoch: " << telemetry.root_epoch << "\n";
              
    assert(telemetry.depth_d == 1 && "Should track depth correctly");
    assert(telemetry.t_commit_us > 0 && "Should have timing measurement"); 
    assert(telemetry.root_epoch > 0 && "Should increment epoch");
    
    std::cout << "✅ Focus edit telemetry accuracy test passed\n";
}

int main() {
    test_overlay_idempotent();
    test_commit_correctness();
    test_structural_sharing();
    test_overlay_discard();
    
    // TDD Tests - Expected to fail with current implementation
    std::cout << "\n=== TDD Tests (Expected to fail initially) ===\n";
    test_depth_focus_only_edit_root_visibility();
    test_branch_metadata_after_focus_edit();
    test_focus_edit_telemetry_accuracy();
    
    std::cout << "\nAll overlay operation tests passed!\n";
    return 0;
}