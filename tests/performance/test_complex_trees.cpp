// Complex Tree Test for immer-zipper
// Tests deep hierarchies, multiple siblings, and comprehensive navigation

#include <iostream>
#include <cassert>
#include <sstream>
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>

// ============================================================================
// Test Node Type
// ============================================================================

struct TestNode {
    std::string id;
    int value;
    immer::vector<immer::box<TestNode>> child_nodes;
    
    // Required methods for ZipperNode concept
    immer::vector<immer::box<TestNode>> children() const { return child_nodes; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch)};
    }
    
    std::string to_string() const {
        std::stringstream ss;
        ss << id << "(" << value << ")";
        return ss.str();
    }
    
    // Equality operator needed for immer::box comparisons
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && child_nodes == other.child_nodes;
    }
    bool operator!=(const TestNode& other) const {
        return !(*this == other);
    }
};

// Specialize NodeModel for TestNode
template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

// Helper to create nodes easily
immer::box<TestNode> make_node(const std::string& id, int value, 
                                immer::vector<immer::box<TestNode>> children = {}) {
    return zipper::NodeModel<TestNode>::make(TestNode{id, value, children});
}

// ============================================================================
// Tree Visualization
// ============================================================================

void print_tree(const immer::box<TestNode>& node, int depth = 0, bool is_last = true, 
                const std::string& prefix = "") {
    // Print current node
    std::cout << prefix;
    if (depth > 0) {
        std::cout << (is_last ? "└── " : "├── ");
    }
    std::cout << node->to_string() << std::endl;
    
    // Print children
    const auto& children = node->child_nodes;
    for (size_t i = 0; i < children.size(); ++i) {
        bool child_is_last = (i == children.size() - 1);
        std::string child_prefix = prefix;
        if (depth > 0) {
            child_prefix += (is_last ? "    " : "│   ");
        }
        print_tree(children[i], depth + 1, child_is_last, child_prefix);
    }
}

// ============================================================================
// Complex Tree Structure Builder
// ============================================================================

immer::box<TestNode> build_complex_tree() {
    /*
    Build this complex tree structure:
    
    root(0)
    ├── a(1)
    │   ├── a1(11)
    │   ├── a2(12)
    │   │   ├── a2x(121)
    │   │   └── a2y(122)
    │   └── a3(13)
    ├── b(2)
    │   ├── b1(21)
    │   │   ├── b1x(211)
    │   │   ├── b1y(212)
    │   │   └── b1z(213)
    │   └── b2(22)
    ├── c(3)
    │   └── c1(31)
    │       └── c1x(311)
    │           └── c1x1(3111)  // 4 levels deep!
    ├── d(4)
    └── e(5)
        ├── e1(51)
        ├── e2(52)
        ├── e3(53)
        └── e4(54)
    */
    
    // Build from leaves up
    
    // Deep nested node in c branch (4 levels deep)
    auto c1x1 = make_node("c1x1", 3111);
    auto c1x = make_node("c1x", 311, {c1x1});
    auto c1 = make_node("c1", 31, {c1x});
    auto c = make_node("c", 3, {c1});
    
    // Branch a with multiple children
    auto a2x = make_node("a2x", 121);
    auto a2y = make_node("a2y", 122);
    auto a2 = make_node("a2", 12, {a2x, a2y});
    auto a1 = make_node("a1", 11);
    auto a3 = make_node("a3", 13);
    auto a = make_node("a", 1, {a1, a2, a3});
    
    // Branch b with triple children at b1
    auto b1x = make_node("b1x", 211);
    auto b1y = make_node("b1y", 212);
    auto b1z = make_node("b1z", 213);
    auto b1 = make_node("b1", 21, {b1x, b1y, b1z});
    auto b2 = make_node("b2", 22);
    auto b = make_node("b", 2, {b1, b2});
    
    // Leaf d
    auto d = make_node("d", 4);
    
    // Branch e with 4 children
    auto e1 = make_node("e1", 51);
    auto e2 = make_node("e2", 52);
    auto e3 = make_node("e3", 53);
    auto e4 = make_node("e4", 54);
    auto e = make_node("e", 5, {e1, e2, e3, e4});
    
    // Root with 5 children
    return make_node("root", 0, {a, b, c, d, e});
}

// ============================================================================
// Comprehensive Navigation Tests
// ============================================================================

void test_navigation(zipper::Zipper<TestNode>& z) {
    std::cout << "\n=== NAVIGATION TESTS ===" << std::endl;
    
    // Test 1: Deep navigation to c1x1 (4 levels deep)
    std::cout << "\n1. Navigate to deepest node c1x1:" << std::endl;
    auto deep = z.down(2).down(0).down(0).down(0);  // root -> c -> c1 -> c1x -> c1x1
    std::cout << "   Current: " << deep.focus().to_string() 
              << " (expected: c1x1(3111))" << std::endl;
    assert(deep.focus().id == "c1x1");
    assert(deep.depth() == 4);
    
    // Test 2: Navigate back up
    std::cout << "\n2. Navigate back up to c1:" << std::endl;
    auto back_up = deep.up().up();  // c1x1 -> c1x -> c1
    std::cout << "   Current: " << back_up.focus().to_string() 
              << " (expected: c1(31))" << std::endl;
    assert(back_up.focus().id == "c1");
    
    // Test 3: Sibling navigation in a branch
    std::cout << "\n3. Sibling navigation in 'a' branch:" << std::endl;
    auto a_child = z.down(0).down(0);  // root -> a -> a1
    std::cout << "   Start at: " << a_child.focus().to_string() << std::endl;
    
    auto a_right = a_child.right();  // a1 -> a2
    std::cout << "   Right to: " << a_right.focus().to_string() 
              << " (expected: a2(12))" << std::endl;
    assert(a_right.focus().id == "a2");
    
    auto a_right2 = a_right.right();  // a2 -> a3
    std::cout << "   Right to: " << a_right2.focus().to_string() 
              << " (expected: a3(13))" << std::endl;
    assert(a_right2.focus().id == "a3");
    
    auto a_left = a_right2.left();  // a3 -> a2
    std::cout << "   Left to: " << a_left.focus().to_string() 
              << " (expected: a2(12))" << std::endl;
    assert(a_left.focus().id == "a2");
    
    // Test 4: Navigate across root's children (5 siblings)
    std::cout << "\n4. Navigate across all root children:" << std::endl;
    auto at_a = z.down(0);
    std::cout << "   " << at_a.focus().id;
    
    auto at_b = at_a.right();
    std::cout << " -> " << at_b.focus().id;
    assert(at_b.focus().id == "b");
    
    auto at_c = at_b.right();
    std::cout << " -> " << at_c.focus().id;
    assert(at_c.focus().id == "c");
    
    auto at_d = at_c.right();
    std::cout << " -> " << at_d.focus().id;
    assert(at_d.focus().id == "d");
    
    auto at_e = at_d.right();
    std::cout << " -> " << at_e.focus().id;
    assert(at_e.focus().id == "e");
    std::cout << std::endl;
    
    // Test 5: Navigate in b1's triple children
    std::cout << "\n5. Navigate b1's triple children:" << std::endl;
    auto b1_first = z.down(1).down(0).down(0);  // root -> b -> b1 -> b1x
    std::cout << "   Start: " << b1_first.focus().id;
    
    auto b1_second = b1_first.right();
    std::cout << " -> " << b1_second.focus().id;
    assert(b1_second.focus().id == "b1y");
    
    auto b1_third = b1_second.right();
    std::cout << " -> " << b1_third.focus().id;
    assert(b1_third.focus().id == "b1z");
    
    // Can't go right from last child
    auto b1_invalid = b1_third.right();
    std::cout << " -> (no more)" << std::endl;
    assert(b1_invalid.focus().id == "b1z");  // Should stay at b1z
    
    // Test 6: Path tracking for complex navigation
    std::cout << "\n6. Path to e3:" << std::endl;
    auto at_e3 = z.down(4).down(2);  // root -> e -> e3
    auto path = at_e3.index_path();
    std::cout << "   Path: [";
    for (size_t i = 0; i < path.size(); ++i) {
        if (i > 0) std::cout << ", ";
        std::cout << path[i];
    }
    std::cout << "] (expected: [4, 2])" << std::endl;
    assert(path.size() == 2 && path[0] == 4 && path[1] == 2);
}

// ============================================================================
// Modification Tests
// ============================================================================

void test_modifications(zipper::Zipper<TestNode>& z) {
    std::cout << "\n=== MODIFICATION TESTS ===" << std::endl;
    
    // Test 1: Modify deep node and check ancestors updated
    std::cout << "\n1. Modify c1x1 (deepest node):" << std::endl;
    auto at_c1x1 = z.down(2).down(0).down(0).down(0);
    auto modified = at_c1x1.modify_focus([](const TestNode& n) {
        return TestNode{n.id + "_modified", 9999, n.child_nodes};
    });
    
    std::cout << "   Modified value: " << modified.focus().value 
              << " (expected: 9999)" << std::endl;
    assert(modified.focus().value == 9999);
    
    // Check parent sees the change
    auto parent_c1x = modified.up();
    std::cout << "   Parent's child: " 
              << parent_c1x.focus().child_nodes[0]->value 
              << " (expected: 9999)" << std::endl;
    assert(parent_c1x.focus().child_nodes[0]->value == 9999);
    
    // Test 2: Insert child in middle of e's 4 children
    std::cout << "\n2. Insert e2.5 between e2 and e3:" << std::endl;
    auto at_e = z.down(4);  // root -> e
    auto new_e25 = make_node("e2.5", 525);
    auto with_e25 = at_e.insert_child(2, new_e25);  // Insert at index 2
    
    std::cout << "   Children count: " << with_e25.focus().child_nodes.size() 
              << " (expected: 5)" << std::endl;
    assert(with_e25.focus().child_nodes.size() == 5);
    
    std::cout << "   Child at index 2: " << with_e25.focus().child_nodes[2]->id 
              << " (expected: e2.5)" << std::endl;
    assert(with_e25.focus().child_nodes[2]->id == "e2.5");
    
    // Test 3: Remove middle child from b1's triple
    std::cout << "\n3. Remove b1y from b1's triple children:" << std::endl;
    auto at_b1 = z.down(1).down(0);  // root -> b -> b1
    auto without_b1y = at_b1.remove_child(1);  // Remove b1y at index 1
    
    std::cout << "   Children count: " << without_b1y.focus().child_nodes.size() 
              << " (expected: 2)" << std::endl;
    assert(without_b1y.focus().child_nodes.size() == 2);
    
    std::cout << "   Remaining: " << without_b1y.focus().child_nodes[0]->id 
              << ", " << without_b1y.focus().child_nodes[1]->id 
              << " (expected: b1x, b1z)" << std::endl;
    assert(without_b1y.focus().child_nodes[0]->id == "b1x");
    assert(without_b1y.focus().child_nodes[1]->id == "b1z");
    
    // Test 4: Replace all children
    std::cout << "\n4. Replace all of a2's children:" << std::endl;
    auto at_a2 = z.down(0).down(1);  // root -> a -> a2
    auto new_child1 = make_node("new1", 901);
    auto new_child2 = make_node("new2", 902);
    auto new_child3 = make_node("new3", 903);
    
    auto new_a2 = at_a2.modify_focus([&](const TestNode& n) {
        return TestNode{n.id, n.value, {new_child1, new_child2, new_child3}};
    });
    std::cout << "   New children count: " << new_a2.focus().child_nodes.size() 
              << " (expected: 3)" << std::endl;
    assert(new_a2.focus().child_nodes.size() == 3);
    assert(new_a2.focus().child_nodes[0]->id == "new1");
}

// ============================================================================
// Structural Sharing Tests
// ============================================================================

void test_structural_sharing(zipper::Zipper<TestNode>& z) {
    std::cout << "\n=== STRUCTURAL SHARING TESTS ===" << std::endl;
    
    // Modify b1x deep in the tree
    auto at_b1x = z.down(1).down(0).down(0);  // root -> b -> b1 -> b1x
    auto modified = at_b1x.modify_focus([](const TestNode& n) {
        return TestNode{n.id, 999, n.child_nodes};
    });
    
    // Check that unmodified branches maintain identity
    std::cout << "\n1. After modifying b1x, check other branches:" << std::endl;
    
    // Branch a should be unchanged (compare box pointers for structural sharing)
    auto original_a_box = z.root()->child_nodes[0];
    auto modified_a_box = modified.up().up().up().root()->child_nodes[0];
    std::cout << "   Branch 'a' maintains identity: " 
              << (original_a_box == modified_a_box ? "YES" : "NO")
              << " (expected: YES)" << std::endl;
    assert(original_a_box == modified_a_box);
    
    // Branch c should be unchanged
    auto original_c = z.root()->child_nodes[2];
    auto modified_c = modified.up().up().up().root()->child_nodes[2];
    std::cout << "   Branch 'c' maintains identity: " 
              << (original_c == modified_c ? "YES" : "NO")
              << " (expected: YES)" << std::endl;
    assert(original_c == modified_c);
    
    // Branch e should be unchanged
    auto original_e = z.root()->child_nodes[4];
    auto modified_e = modified.up().up().up().root()->child_nodes[4];
    std::cout << "   Branch 'e' maintains identity: " 
              << (original_e == modified_e ? "YES" : "NO")
              << " (expected: YES)" << std::endl;
    assert(original_e == modified_e);
    
    // But branch b should be different
    auto original_b = z.root()->child_nodes[1];
    auto modified_b = modified.up().up().up().root()->child_nodes[1];
    std::cout << "   Branch 'b' has new identity: " 
              << (original_b != modified_b ? "YES" : "NO")
              << " (expected: YES)" << std::endl;
    assert(original_b != modified_b);
    
    // Within b, b2 should be unchanged
    auto original_b2 = z.down(1).focus().child_nodes[1];
    auto modified_b2 = modified.up().up().focus().child_nodes[1];
    std::cout << "   Within 'b', child 'b2' maintains identity: " 
              << (original_b2 == modified_b2 ? "YES" : "NO")
              << " (expected: YES)" << std::endl;
    assert(original_b2 == modified_b2);
}

// ============================================================================
// Main Test Runner
// ============================================================================

int main() {
    std::cout << "=== COMPLEX TREE STRUCTURE TEST ===" << std::endl;
    std::cout << "Testing immer-zipper with deep, dense hierarchies\n" << std::endl;
    
    // Build complex tree
    auto root = build_complex_tree();
    
    // Print the tree structure
    std::cout << "Tree Structure:" << std::endl;
    print_tree(root);
    
    // Create zipper
    zipper::Zipper<TestNode> z{root};
    
    // Run comprehensive tests
    test_navigation(z);
    test_modifications(z);
    test_structural_sharing(z);
    
    std::cout << "\n=== ALL TESTS PASSED ===" << std::endl;
    std::cout << "✅ Deep navigation (4+ levels)" << std::endl;
    std::cout << "✅ Multiple siblings (5 at root, 4 in branch e)" << std::endl;
    std::cout << "✅ Complex sibling navigation" << std::endl;
    std::cout << "✅ Modifications at various depths" << std::endl;
    std::cout << "✅ Insert/remove in middle of child lists" << std::endl;
    std::cout << "✅ Structural sharing preserved" << std::endl;
    
    return 0;
}