// ============================================================================
// BATCH HELPERS TEST - Validates performance optimization patterns
// ============================================================================

#include <zipper/zipper.hpp>
#include <iostream>
#include <cassert>
#include <chrono>
#include <vector>

// Test node
struct BatchTestNode {
    int id;
    std::string value;
    int counter = 0;
    immer::vector<immer::box<BatchTestNode>> children_;
    
    immer::vector<immer::box<BatchTestNode>> children() const { return children_; }
    BatchTestNode with_children(immer::vector<immer::box<BatchTestNode>> ch) const {
        return BatchTestNode{id, value, counter, std::move(ch)};
    }
    
    bool operator==(const BatchTestNode& other) const {
        return id == other.id && value == other.value && 
               counter == other.counter && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<BatchTestNode> {
    using handle = immer::box<BatchTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(BatchTestNode v) {
        return immer::box<BatchTestNode>{std::move(v)};
    }
};

template<>
struct NodeTraits<BatchTestNode> {
    using model = NodeModel<BatchTestNode>;
    
    static constexpr bool has_structural_equality = true;
    
    static bool structurally_equal(const BatchTestNode& a, const BatchTestNode& b) {
        return a.id == b.id && a.value == b.value && a.counter == b.counter;
    }
};
}

using IZ = zipper::ImmerZipper<BatchTestNode>;

// Helper to create test tree
immer::box<BatchTestNode> make_test_tree() {
    using namespace zipper;
    
    auto leaf1 = NodeModel<BatchTestNode>::make(BatchTestNode{3, "leaf1", 0, {}});
    auto leaf2 = NodeModel<BatchTestNode>::make(BatchTestNode{4, "leaf2", 0, {}});
    auto leaf3 = NodeModel<BatchTestNode>::make(BatchTestNode{5, "leaf3", 0, {}});
    
    auto child1 = NodeModel<BatchTestNode>::make(
        BatchTestNode{1, "child1", 0, {leaf1, leaf2}});
    auto child2 = NodeModel<BatchTestNode>::make(
        BatchTestNode{2, "child2", 0, {leaf3}});
    
    return NodeModel<BatchTestNode>::make(
        BatchTestNode{0, "root", 0, {child1, child2}});
}

// Test 1: Value Mode Block
void test_value_mode() {
    std::cout << "\n1. Testing Value Mode Block..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    auto initial_version = session.version();
    
    // Perform multiple operations in value mode
    session = zipper::value_mode(session, [](auto z) {
        return z.down(0)  // Navigate to child1
                .modify_focus([](const BatchTestNode& n) {
                    return BatchTestNode{n.id, "modified_child1", n.counter + 1, n.children_};
                })
                .right()  // Navigate to child2
                .modify_focus([](const BatchTestNode& n) {
                    return BatchTestNode{n.id, "modified_child2", n.counter + 2, n.children_};
                })
                .up();  // Back to root
    });
    
    // Version should increment only once (single commit)
    assert(session.version() == initial_version + 1);
    
    // Verify modifications applied
    // Note: Navigation modifies the shared state, so we need to navigate from a fresh position
    assert(session.down(0).focus_value().value == "modified_child1");
    assert(session.down(0).focus_value().counter == 1);
    assert(session.down(1).focus_value().value == "modified_child2");
    assert(session.down(1).focus_value().counter == 2);
    
    std::cout << "  ✓ Value mode commits once for multiple operations" << std::endl;
}

// Test 2: Batch Modify
void test_batch_modify() {
    std::cout << "\n2. Testing Batch Modify..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    auto initial_version = session.version();
    
    // Apply multiple modifications to same node
    session = zipper::batch_modify(session,
        [](BatchTestNode& n) { n.counter += 10; },
        [](BatchTestNode& n) { n.value = "batch_modified"; },
        [](BatchTestNode& n) { n.id = 999; }
    );
    
    // Single version increment
    assert(session.version() == initial_version + 1);
    
    // All modifications applied
    auto node = session.focus_value();
    assert(node.counter == 10);
    assert(node.value == "batch_modified");
    assert(node.id == 999);
    
    std::cout << "  ✓ Batch modify applies all changes in one operation" << std::endl;
}

// Test 3: Batch Child Operations
void test_batch_child_ops() {
    std::cout << "\n3. Testing Batch Child Operations..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    auto new_child1 = zipper::NodeModel<BatchTestNode>::make(
        BatchTestNode{10, "new1", 0, {}});
    auto new_child2 = zipper::NodeModel<BatchTestNode>::make(
        BatchTestNode{11, "new2", 0, {}});
    auto replacement = zipper::NodeModel<BatchTestNode>::make(
        BatchTestNode{12, "replacement", 0, {}});
    
    auto initial_version = session.version();
    
    // Perform multiple child operations
    session = zipper::batch_child_ops(session)
        .insert(0, new_child1)      // Insert at beginning
        .append(new_child2)         // Append at end
        .replace(1, replacement)    // Replace second (was first originally)
        .commit();
    
    // Single version increment
    assert(session.version() == initial_version + 1);
    
    // Verify operations
    auto children = session.focus_value().children_;
    assert(children.size() == 4);  // Started with 2, inserted 2
    assert(children[0]->value == "new1");
    assert(children[1]->value == "replacement");
    assert(children[2]->value == "child2");
    assert(children[3]->value == "new2");
    
    std::cout << "  ✓ Batch child operations rebuild once" << std::endl;
}

// Test 4: Navigate to Path
void test_navigate_to_path() {
    std::cout << "\n4. Testing Navigate to Path..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Navigate to leaf1 via path [0, 0]
    session = zipper::navigate_to_path(session, {0, 0});
    
    assert(session.depth() == 2);
    assert(session.focus_value().value == "leaf1");
    
    // Navigate to leaf3 via path [1, 0] from root
    session = IZ::from_root(tree);
    session = zipper::navigate_to_path(session, {1, 0});
    
    assert(session.depth() == 2);
    assert(session.focus_value().value == "leaf3");
    
    std::cout << "  ✓ Navigate to path works efficiently" << std::endl;
}

// Test 5: Modify at Path
void test_modify_at_path() {
    std::cout << "\n5. Testing Modify at Path..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    auto initial_version = session.version();
    
    // Modify leaf2 at path [0, 1]
    session = zipper::modify_at_path(session, {0, 1}, 
        [](const BatchTestNode& n) {
            return BatchTestNode{n.id, "modified_leaf2", 42, n.children_};
        });
    
    // Single version increment
    assert(session.version() == initial_version + 1);
    
    // Still at root after modification
    assert(session.depth() == 0);
    assert(session.focus_value().value == "root");
    
    // Verify modification applied
    auto modified = session.down(0).down(1).focus_value();
    assert(modified.value == "modified_leaf2");
    assert(modified.counter == 42);
    
    std::cout << "  ✓ Modify at path works and returns to root" << std::endl;
}

// Test 6: Performance Comparison
void test_performance_comparison() {
    std::cout << "\n6. Performance Comparison..." << std::endl;
    
    auto tree = make_test_tree();
    const int iterations = 1000;
    
    // Test direct facade operations
    auto start1 = std::chrono::high_resolution_clock::now();
    auto session1 = IZ::from_root(tree);
    for (int i = 0; i < iterations; ++i) {
        session1 = session1.down(0);
        session1 = session1.modify_focus([i](const BatchTestNode& n) {
            return BatchTestNode{n.id, n.value, n.counter + i, n.children_};
        });
        session1 = session1.up();
    }
    auto end1 = std::chrono::high_resolution_clock::now();
    auto facade_time = std::chrono::duration_cast<std::chrono::microseconds>(end1 - start1).count();
    
    // Test value mode operations
    auto start2 = std::chrono::high_resolution_clock::now();
    auto session2 = IZ::from_root(tree);
    for (int i = 0; i < iterations; ++i) {
        session2 = zipper::value_mode(session2, [i](auto z) {
            return z.down(0)
                    .modify_focus([i](const BatchTestNode& n) {
                        return BatchTestNode{n.id, n.value, n.counter + i, n.children_};
                    })
                    .up();
        });
    }
    auto end2 = std::chrono::high_resolution_clock::now();
    auto value_mode_time = std::chrono::duration_cast<std::chrono::microseconds>(end2 - start2).count();
    
    std::cout << "  Direct facade: " << facade_time << "μs for " << iterations << " iterations" << std::endl;
    std::cout << "  Value mode:    " << value_mode_time << "μs for " << iterations << " iterations" << std::endl;
    
    // In tight loops, value mode should be comparable or faster
    // The main benefit is in complex sequences where it avoids multiple history commits
    double ratio = static_cast<double>(value_mode_time) / facade_time;
    std::cout << "  Ratio: " << ratio << "x" << std::endl;
    
    if (ratio < 1.5) {
        std::cout << "  ✓ Value mode performance is acceptable" << std::endl;
    } else {
        std::cout << "  ⚠ Value mode might be slower in this simple case (expected for trivial ops)" << std::endl;
    }
}

// Test 7: Complex Value Mode Operations
void test_complex_value_mode() {
    std::cout << "\n7. Testing Complex Value Mode Operations..." << std::endl;
    
    auto tree = make_test_tree();
    auto session = IZ::from_root(tree);
    
    // Complex sequence of operations
    session = zipper::value_mode(session, [](auto z) {
        // Navigate deep, modify multiple nodes, add children
        auto z1 = z.down(0);  // To child1
        
        // Modify child1
        z1 = z1.modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "complex_mod", 100, n.children_};
        });
        
        // Go to first leaf and modify
        z1 = z1.down(0).modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "complex_leaf", 200, n.children_};
        });
        
        // Back up and to sibling
        z1 = z1.up().down(1).modify_focus([](const BatchTestNode& n) {
            return BatchTestNode{n.id, "sibling_leaf", 300, n.children_};
        });
        
        // Back to root
        return z1.up().up();
    });
    
    // Verify all modifications
    assert(session.down(0).focus_value().value == "complex_mod");
    assert(session.down(0).focus_value().counter == 100);
    assert(session.down(0).down(0).focus_value().value == "complex_leaf");
    assert(session.down(0).down(0).focus_value().counter == 200);
    assert(session.down(0).down(1).focus_value().value == "sibling_leaf");
    assert(session.down(0).down(1).focus_value().counter == 300);
    
    std::cout << "  ✓ Complex value mode operations work correctly" << std::endl;
}

int main() {
    std::cout << "=== BATCH HELPERS TEST ===" << std::endl;
    std::cout << "Testing performance optimization patterns..." << std::endl;
    
    try {
        test_value_mode();
        test_batch_modify();
        test_batch_child_ops();
        test_navigate_to_path();
        test_modify_at_path();
        test_performance_comparison();
        test_complex_value_mode();
        
        std::cout << "\n=== ALL TESTS PASSED ===" << std::endl;
        std::cout << "Batch helpers provide efficient patterns for performance-critical code!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "Test failed with exception: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}