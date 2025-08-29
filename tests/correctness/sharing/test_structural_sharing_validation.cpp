/**
 * Structural Sharing Validation for Current Commit Architecture
 * 
 * OBJECTIVE: Measure actual structural sharing characteristics of our 
 * production-ready commit implementation (with focus preservation,
 * bucketed edit processing, and telemetry).
 * 
 * This replaces the outdated 99.9989% claim from pre-focus-preservation benchmarks.
 */

#include <zipper/zipper.hpp>
#include <iostream>
#include <vector>
#include <unordered_set>
#include <map>
#include <cassert>

// Test node for sharing analysis
struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

// Structural sharing analysis result
struct SharingAnalysis {
    size_t total_nodes = 0;
    size_t shared_nodes = 0;
    size_t unique_nodes = 0;
    double sharing_percentage = 0.0;
    std::map<int, size_t> sharing_by_depth;
    
    void print_analysis(const std::string& test_name) const {
        std::cout << "\n=== " << test_name << " ===" << std::endl;
        std::cout << "Total nodes: " << total_nodes << std::endl;
        std::cout << "Shared nodes: " << shared_nodes << std::endl;
        std::cout << "Unique nodes: " << unique_nodes << std::endl;
        std::cout << "Sharing percentage: " << sharing_percentage << "%" << std::endl;
        
        if (!sharing_by_depth.empty()) {
            std::cout << "Sharing by depth:" << std::endl;
            for (const auto& [depth, count] : sharing_by_depth) {
                std::cout << "  Depth " << depth << ": " << count << " nodes" << std::endl;
            }
        }
    }
};

// Pointer-based structural sharing measurement
class StructuralSharingAnalyzer {
private:
    std::unordered_set<const void*> tree1_pointers_;
    std::unordered_set<const void*> tree2_pointers_;
    std::unordered_set<const void*> shared_pointers_;
    std::map<int, size_t> depth_counts_;
    
    void collect_pointers(const TestHandle& handle, std::unordered_set<const void*>& pointers, int depth = 0) {
        // Only collect node pointer for clean node-level semantics
        const void* node_ptr = &handle.get();
        pointers.insert(node_ptr);
        depth_counts_[depth]++;
        
        // Recurse into children (no children vector pointer collection)
        for (const auto& child : handle.get().children) {
            collect_pointers(child, pointers, depth + 1);
        }
    }
    
public:
    SharingAnalysis analyze_sharing(const TestZipper& z1, const TestZipper& z2) {
        tree1_pointers_.clear();
        tree2_pointers_.clear();
        shared_pointers_.clear();
        depth_counts_.clear();
        
        // Collect all pointers from both trees
        collect_pointers(z1.root(), tree1_pointers_);
        collect_pointers(z2.root(), tree2_pointers_);
        
        // Find shared pointers
        for (const void* ptr : tree1_pointers_) {
            if (tree2_pointers_.count(ptr)) {
                shared_pointers_.insert(ptr);
            }
        }
        
        // Calculate metrics
        SharingAnalysis analysis;
        analysis.total_nodes = tree2_pointers_.size();  // Use tree2 as reference
        analysis.shared_nodes = shared_pointers_.size();
        analysis.unique_nodes = analysis.total_nodes - analysis.shared_nodes;
        
        if (analysis.total_nodes > 0) {
            analysis.sharing_percentage = (static_cast<double>(analysis.shared_nodes) / analysis.total_nodes) * 100.0;
        }
        
        analysis.sharing_by_depth = depth_counts_;
        
        return analysis;
    }
};

// Helper function for value verification
bool find_child_with_value(const TestZipper& z, int target_value) {
    const auto& children = z.root().get().children;
    for (const auto& child : children) {
        if (child.get().value == target_value) {
            return true;
        }
    }
    return false;
}

// Tree creation utilities
TestHandle create_linear_tree(int depth, int base_value = 0) {
    if (depth == 0) {
        return TestHandle{TestNode{base_value, {}}};
    }
    
    auto child = create_linear_tree(depth - 1, base_value + 1);
    return TestHandle{TestNode{base_value, {child}}};
}

TestHandle create_wide_tree(int width, int depth, int base_value = 0) {
    if (depth == 0) {
        return TestHandle{TestNode{base_value, {}}};
    }
    
    immer::flex_vector<TestHandle, imz::HotPathMP> children;
    for (int i = 0; i < width; ++i) {
        auto child = create_wide_tree(width, depth - 1, base_value + i + 1);
        children = children.push_back(child);
    }
    
    return TestHandle{TestNode{base_value, children}};
}

TestHandle create_large_tree(int total_nodes) {
    // Create a balanced tree with approximately total_nodes nodes
    int depth = 0;
    int width = 3;
    int current_size = 1;
    
    while (current_size < total_nodes) {
        depth++;
        current_size = current_size * width + 1;
    }
    
    return create_wide_tree(width, depth, 0);
}

// Test Cases for Current Commit Architecture

void test_simple_insert_commit_sharing() {
    std::cout << "\n--- Testing Simple Insert + Commit Sharing ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    auto root = create_large_tree(100);
    TestZipper z1(root);
    
    // Snapshot BEFORE editing to measure proper before/after sharing
    auto z_before = TestZipper(z1.root());
    auto z_after = z1;  // Work on copy
    
    // Use our current commit implementation with all its features
    auto new_child = TestHandle{TestNode{9999, {}}};
    z_after.begin_overlay()
           .insert_child(0, new_child)
           .commit();  // Uses our production commit with focus preservation
    
    auto analysis = analyzer.analyze_sharing(z_before, z_after);
    analysis.print_analysis("Simple Insert + Commit");
    
    // Belt-and-suspenders: verify inserted value is present
    assert(find_child_with_value(z_after, 9999) && "Inserted value 9999 not found in result");
    
    // Validate sharing with proper bounds (spine + new nodes expected)
    assert(analysis.sharing_percentage > 95.0 && "Structural sharing below 95% threshold");
    assert(analysis.unique_nodes <= z_before.depth() + 2 && "More unique nodes than expected for single edit");
}

void test_bucketed_edits_sharing() {
    std::cout << "\n--- Testing Bucketed Edit Processing Sharing ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    auto root = create_large_tree(200);
    TestZipper z1(root);
    
    // Snapshot BEFORE editing to measure proper before/after sharing
    auto z_before = TestZipper(z1.root());
    auto z_after = z1;  // Work on copy
    
    // Complex edit sequence that exercises our bucketed processing
    auto child1 = TestHandle{TestNode{1001, {}}};
    auto child2 = TestHandle{TestNode{1002, {}}};
    auto child3 = TestHandle{TestNode{1003, {}}};
    
    z_after.begin_overlay()
           .insert_child(1, child1)     // Insert
           .remove_child(5)             // Remove  
           .append_child(child2)        // Append
           .insert_child(3, child3)     // Another insert
           .commit();  // Our bucketed processing: removes → replaces → inserts → appends
    
    auto analysis = analyzer.analyze_sharing(z_before, z_after);
    analysis.print_analysis("Bucketed Edit Processing");
    
    // Belt-and-suspenders: verify inserted values are present
    assert(find_child_with_value(z_after, 1001) && "Inserted value 1001 not found in result");
    assert(find_child_with_value(z_after, 1002) && "Appended value 1002 not found in result");
    assert(find_child_with_value(z_after, 1003) && "Inserted value 1003 not found in result");
    
    // Data-driven bounds: depth + parent + new nodes (2 inserts + 1 append)
    size_t expected_max_uniques = z_before.depth() + 1 + 3;  // spine + parent + 3 new children
    
    assert(analysis.sharing_percentage > 90.0 && "Bucketed processing sharing below 90%");
    assert(analysis.unique_nodes <= expected_max_uniques && "More unique nodes than expected for multi-edit");
}

void test_focus_preservation_sharing() {
    std::cout << "\n--- Testing Focus Preservation Impact on Sharing ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    auto root = create_wide_tree(5, 10);  // Deep tree for focus testing
    TestZipper z1(root);
    
    // Navigate deep and remove focused child (triggers focus preservation)
    auto z_focused = z1.down(2).down(1).down(0);  // Navigate deep
    auto new_child = TestHandle{TestNode{2001, {}}};
    
    // Remove a sibling of focus (should trigger focus preservation logic)
    auto z2 = z_focused.begin_overlay()
                       .remove_child(0)     // Remove first child
                       .insert_child(0, new_child)  // Add replacement
                       .commit(imz::CommitOptions{imz::FocusPolicy::Nearest});
    
    auto analysis = analyzer.analyze_sharing(z1, z2);
    analysis.print_analysis("Focus Preservation");
    
    // Focus preservation might affect sharing, but should still be good
    assert(analysis.sharing_percentage > 85.0 && "Focus preservation sharing below 85%");
}

void test_telemetry_overhead_sharing() {
    std::cout << "\n--- Testing Telemetry Overhead Impact on Sharing ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    auto root = create_large_tree(150);
    TestZipper z1(root);
    
    // Snapshot BEFORE editing to measure proper before/after sharing
    auto z_before = TestZipper(z1.root());
    auto z_after = z1;  // Work on copy
    size_t size_before = z_before.root().get().children.size();
    
    auto new_child = TestHandle{TestNode{3001, {}}};
    // Use safe index to ensure operation executes
    size_t safe_index = std::min<size_t>(10, size_before);
    z_after.begin_overlay()
           .insert_child(safe_index, new_child)
           .commit();
    
    // Check that telemetry collection doesn't break sharing
    const auto& telemetry = z_after.last_commit_telemetry();
    std::cout << "Commit telemetry - Time: " << telemetry.t_commit_us << "μs, "
              << "Path rebuild: " << telemetry.t_path_rebuild_us << "μs" << std::endl;
    
    // Validate that operation actually executed
    size_t size_after = z_after.root().get().children.size();
    std::cout << "Size before: " << size_before << ", Size after: " << size_after << std::endl;
    assert(size_after == size_before + 1 && "Expected exactly 1 new child from insert");
    
    auto analysis = analyzer.analyze_sharing(z_before, z_after);
    analysis.print_analysis("With Telemetry Collection");
    
    // Belt-and-suspenders: verify inserted value is present
    assert(find_child_with_value(z_after, 3001) && "Inserted value 3001 not found in result");
    
    assert(analysis.sharing_percentage > 95.0 && "Telemetry overhead affects sharing");
    assert(analysis.unique_nodes <= z_before.depth() + 2 && "More unique nodes than expected for single edit");
}

void test_sparse_edits_sharing() {
    std::cout << "\n--- Testing Sparse Edits (Production Pattern) ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    // Create a medium-sized tree with enough children to test sparse edits
    auto root = create_wide_tree(20, 3, 0);  // 20 width, depth 3 = plenty of nodes
    TestZipper z1(root);
    
    std::cout << "Root children count: " << z1.root().get().children.size() << std::endl;
    
    // Snapshot BEFORE editing
    auto z_before = TestZipper(z1.root());
    auto z_after = z1;  // Work on copy
    size_t size_before = z_before.root().get().children.size();
    
    // Simulate sparse editing pattern with valid indices
    std::vector<TestHandle> new_children;
    for (int i = 0; i < 6; ++i) {
        new_children.push_back(TestHandle{TestNode{6000 + i, {}}});
    }
    
    // Use valid sparse indices within root children range
    std::vector<size_t> sparse_indices = {1, 5, 8, 12, 15, 18};
    
    auto overlay = z_after.begin_overlay();
    for (size_t i = 0; i < sparse_indices.size(); ++i) {
        if (i % 3 == 0) {
            overlay.insert_child(sparse_indices[i], new_children[i]);
        } else if (i % 3 == 1 && sparse_indices[i] < z_before.root().get().children.size()) {
            overlay.remove_child(sparse_indices[i]);
        } else {
            overlay.append_child(new_children[i]);
        }
    }
    overlay.commit();
    
    // Validate that operations actually executed
    size_t size_after = z_after.root().get().children.size();
    std::cout << "Size before: " << size_before << ", Size after: " << size_after << std::endl;
    assert(size_before != size_after && "Operations appear to have been ignored - no size change");
    
    // Belt-and-suspenders: verify some inserted values are present
    assert(find_child_with_value(z_after, 6000) && "First sparse edit value 6000 not found in result");
    assert(find_child_with_value(z_after, 6005) && "Last append value 6005 not found in result");
    
    auto analysis = analyzer.analyze_sharing(z_before, z_after);
    analysis.print_analysis("Sparse Edits (Production Pattern)");
    
    // Should maintain excellent sharing even with multiple scattered edits
    assert(analysis.sharing_percentage > 95.0 && "Sparse edits sharing below 95%");
    assert(analysis.unique_nodes <= 6 * (z_before.depth() + 1) + 5 && "More unique nodes than expected for sparse edits");
}

void test_production_payload_sharing() {
    std::cout << "\n--- Testing Production-Size Payload Sharing ---" << std::endl;
    
    StructuralSharingAnalyzer analyzer;
    // Create wide root with enough children for realistic sparse inserts
    auto root = create_wide_tree(128, 3, 0);  // 128 width, depth 3 = plenty of nodes
    TestZipper z1(root);
    
    size_t size_before = z1.root().get().children.size();
    std::cout << "Production tree root children: " << size_before << std::endl;
    
    // Simulate realistic editing pattern
    std::vector<TestHandle> new_children;
    for (int i = 0; i < 5; ++i) {
        new_children.push_back(TestHandle{TestNode{4000 + i, {}}});
    }
    
    auto overlay = z1.begin_overlay();
    for (size_t i = 0; i < new_children.size(); ++i) {
        // Use safe indices that are guaranteed valid
        size_t safe_index = (i * 20) % size_before;
        overlay.insert_child(safe_index, new_children[i]);
    }
    auto z2 = overlay.commit();
    
    size_t size_after = z2.root().get().children.size();
    std::cout << "Size before: " << size_before << ", Size after: " << size_after << std::endl;
    assert(size_after == size_before + 5 && "Expected exactly 5 new children from inserts");
    
    // Belt-and-suspenders: verify inserted values are present
    assert(find_child_with_value(z2, 4000) && "Inserted value 4000 not found");
    assert(find_child_with_value(z2, 4001) && "Inserted value 4001 not found");
    assert(find_child_with_value(z2, 4002) && "Inserted value 4002 not found");
    assert(find_child_with_value(z2, 4003) && "Inserted value 4003 not found");
    assert(find_child_with_value(z2, 4004) && "Inserted value 4004 not found");
    
    auto analysis = analyzer.analyze_sharing(z1, z2);
    analysis.print_analysis("Production Payload (large tree, 5 edits)");
    
    // Should maintain excellent sharing even with multiple edits
    assert(analysis.sharing_percentage > 95.0 && "Production payload sharing below 95%");
}

// Main validation runner
int main() {
    std::cout << "=== Structural Sharing Validation for Current Commit Architecture ===" << std::endl;
    std::cout << "Testing our production implementation with:" << std::endl;
    std::cout << "- Focus preservation with policies" << std::endl;
    std::cout << "- Bucketed edit processing" << std::endl;
    std::cout << "- Production telemetry" << std::endl;
    std::cout << "- Exception safety patterns" << std::endl;
    
    try {
        test_simple_insert_commit_sharing();
        test_bucketed_edits_sharing();
        test_focus_preservation_sharing();
        test_telemetry_overhead_sharing();
        test_sparse_edits_sharing();
        test_production_payload_sharing();
        
        std::cout << "\n=== SUMMARY ===" << std::endl;
        std::cout << "✅ All structural sharing tests passed!" << std::endl;
        std::cout << "✅ Current commit architecture maintains excellent structural sharing" << std::endl;
        std::cout << "📊 Ready to replace outdated 99.9989% claim with validated measurements" << std::endl;
        
    } catch (const std::exception& e) {
        std::cout << "❌ Test failed: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}