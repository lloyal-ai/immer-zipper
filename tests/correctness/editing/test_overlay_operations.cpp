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

int main() {
    test_overlay_idempotent();
    test_commit_correctness();
    test_structural_sharing();
    test_overlay_discard();
    
    std::cout << "\nAll overlay operation tests passed!\n";
    return 0;
}