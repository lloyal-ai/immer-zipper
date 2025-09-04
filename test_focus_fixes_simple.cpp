/**
 * Focus Preservation Fixes Test
 * 
 * Tests that the unsigned loop underflow fix and node-focus path rebuild 
 * logic are working correctly.
 */

#include "include/zipper/zipper.hpp"
#include <cassert>
#include <iostream>

struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    bool operator==(const TestNode& other) const { return value == other.value; }
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

void test_no_hanging_on_depth_operations() {
    std::cout << "--- TEST: No hanging on depth > 0 operations ---" << std::endl;
    
    // Create test tree: Root(0) -> Child(1) -> Leaf(2)
    TestNode leaf{2, {}};
    TestNode child{1, {}};
    child.children = child.children.push_back(TestHandle{leaf});
    TestNode root{0, {}};
    root.children = root.children.push_back(TestHandle{child});
    
    TestZipper z(TestHandle{root});
    z = z.down(0);  // Navigate to Child(1) at depth=1
    
    assert(z.depth() == 1);
    assert(z.focus().value == 1);
    
    // This used to hang due to unsigned loop underflow bug
    TestHandle new_child{TestNode{99, {}}};
    auto committed = z.begin_overlay().insert_child(0, new_child).commit();
    
    // Verify it worked
    assert(committed.focus().value == 1);
    assert(committed.focus().children.size() == 2);
    
    std::cout << "✅ PASS: No hanging, commit succeeded at depth=1" << std::endl;
}

void test_node_focus_semantics() {
    std::cout << "--- TEST: Node-focus semantics preserved ---" << std::endl;
    
    TestNode child1{1, {}};
    TestNode child2{2, {}};
    TestNode root{0, {}};
    root.children = root.children.push_back(TestHandle{child1});
    root.children = root.children.push_back(TestHandle{child2});
    
    TestZipper z(TestHandle{root});
    z = z.down(1);  // Focus on child2 at index 1
    
    assert(z.focus().value == 2);
    
    // Go back to parent and insert at beginning
    z = z.up();
    TestHandle new_child{TestNode{99, {}}};
    auto committed = z.begin_overlay().insert_child(0, new_child).commit();
    
    // Focus should preserve node-focus semantics
    const auto& t = committed.last_commit_telemetry();
    assert(t.focus_preserved == true);
    assert(committed.focus().value == 0);  // Still at root
    
    std::cout << "✅ PASS: Node-focus semantics preserved correctly" << std::endl;
}

void test_telemetry_reporting() {
    std::cout << "--- TEST: Telemetry reports correctly ---" << std::endl;
    
    TestNode root{0, {}};
    TestZipper z(TestHandle{root});
    
    TestHandle child{TestNode{1, {}}};
    auto committed = z.begin_overlay().append_child(child).commit();
    
    const auto& t = committed.last_commit_telemetry();
    assert(t.depth_d == 0);  // Root level
    assert(t.k_parent_edits == 1);  // One edit
    assert(t.focus_preserved == true);
    
    std::cout << "✅ PASS: Telemetry reporting correctly" << std::endl;
}

void test_deep_navigation() {
    std::cout << "--- TEST: Deep navigation (depth=2+) works ---" << std::endl;
    
    // Create deeper tree
    TestNode leaf{3, {}};
    TestNode child2{2, {}};
    child2.children = child2.children.push_back(TestHandle{leaf});
    TestNode child1{1, {}};
    child1.children = child1.children.push_back(TestHandle{child2});
    TestNode root{0, {}};
    root.children = root.children.push_back(TestHandle{child1});
    
    TestZipper z(TestHandle{root});
    z = z.down(0).down(0).down(0);  // Navigate to leaf at depth=3
    
    assert(z.depth() == 3);
    assert(z.focus().value == 3);
    
    // This should work without hanging
    TestHandle new_child{TestNode{777, {}}};
    auto committed = z.begin_overlay().append_child(new_child).commit();
    
    assert(committed.focus().value == 3);
    assert(committed.focus().children.size() == 1);
    
    const auto& t = committed.last_commit_telemetry();
    assert(t.focus_preserved == true);
    
    std::cout << "✅ PASS: Deep navigation works correctly" << std::endl;
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "  Focus Preservation Fixes Test Suite" << std::endl;
    std::cout << "========================================" << std::endl;
    
    try {
        test_no_hanging_on_depth_operations();
        test_node_focus_semantics();
        test_telemetry_reporting();
        test_deep_navigation();
        
        std::cout << "\n🎉 SUCCESS: All focus preservation fixes verified!" << std::endl;
        std::cout << "   ✓ Unsigned loop underflow fix works" << std::endl;
        std::cout << "   ✓ Node-focus path rebuild logic works" << std::endl;
        std::cout << "   ✓ No hanging on depth > 0 operations" << std::endl;
        std::cout << "   ✓ Telemetry reporting correctly" << std::endl;
        
    } catch (const std::exception& e) {
        std::cout << "❌ FAILED: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}