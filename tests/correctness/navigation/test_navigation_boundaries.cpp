/**
 * Navigation Boundary Tests
 * 
 * Tests that navigation operations are total functions (safe at boundaries).
 * Invalid operations should be no-ops rather than crashes or undefined behavior.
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

void test_navigation_boundaries() {
    auto root = create_tree_with_n_children(3);
    TestZipper z(root);
    
    // Test down with invalid index - should be no-op
    auto z2 = z.down(999);
    assert(z2.depth() == z.depth());
    
    // Test up at root - should be no-op
    auto z3 = z.up();
    assert(z3.depth() == 0);
    
    // Test left at leftmost - should be no-op
    auto z4 = z.down(0).left();
    assert(z4.depth() == 1);
    
    // Test right at rightmost - should be no-op
    auto z5 = z.down(2).right();
    assert(z5.depth() == 1);
    
    std::cout << "✅ Navigation boundaries test passed\n";
}

int main() {
    test_navigation_boundaries();
    return 0;
}