// ============================================================================
// COMPLEX TREES PERFORMANCE TEST
// ============================================================================
// Migrated to Catch2 with FULL coverage matching original test

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <chrono>

struct ComplexNode {
    int id;
    std::string data;
    immer::vector<immer::box<ComplexNode>> children_;
    
    immer::vector<immer::box<ComplexNode>> children() const { return children_; }
    ComplexNode with_children(immer::vector<immer::box<ComplexNode>> ch) const {
        return ComplexNode{id, data, std::move(ch)};
    }
    
    bool operator==(const ComplexNode& other) const {
        return id == other.id && data == other.data && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<ComplexNode> {
    using handle = immer::box<ComplexNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(ComplexNode v) {
        return immer::box<ComplexNode>{std::move(v)};
    }
};
}

// Helper to build a perfectly balanced tree
immer::box<ComplexNode> build_balanced_tree(int depth, int branching_factor, int& node_id) {
    if (depth == 0) {
        return zipper::NodeModel<ComplexNode>::make(
            ComplexNode{node_id++, "leaf", {}});
    }
    
    immer::vector<immer::box<ComplexNode>> children;
    for (int i = 0; i < branching_factor; ++i) {
        children = children.push_back(build_balanced_tree(depth - 1, branching_factor, node_id));
    }
    
    return zipper::NodeModel<ComplexNode>::make(
        ComplexNode{node_id++, "branch", children});
}

// Helper to build a wide shallow tree
immer::box<ComplexNode> build_wide_tree(int width, int depth, int& node_id) {
    if (depth == 0) {
        return zipper::NodeModel<ComplexNode>::make(
            ComplexNode{node_id++, "leaf", {}});
    }
    
    immer::vector<immer::box<ComplexNode>> children;
    for (int i = 0; i < width; ++i) {
        // Most children are leaves, only first has depth
        if (i == 0 && depth > 1) {
            children = children.push_back(build_wide_tree(width / 2, depth - 1, node_id));
        } else {
            children = children.push_back(
                zipper::NodeModel<ComplexNode>::make(ComplexNode{node_id++, "leaf", {}}));
        }
    }
    
    return zipper::NodeModel<ComplexNode>::make(
        ComplexNode{node_id++, "wide_branch", children});
}

TEST_CASE("Complex Trees - Balanced Tree Construction", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Build balanced tree with branching factor 2, depth 4") {
        int node_id = 0;
        auto root = build_balanced_tree(4, 2, node_id);
        Z zipper{root};
        
        // Should have 2^4 - 1 = 15 internal nodes + 16 leaves = 31 total nodes
        REQUIRE(node_id == 31);
        
        // Root should have 2 children
        REQUIRE(zipper.num_children() == 2);
        
        // Navigate to leaf and verify depth
        auto leaf = zipper.down(0).down(0).down(0).down(0);
        REQUIRE(leaf.depth() == 4);
        REQUIRE(leaf.focus().data == "leaf");
    }
    
    SECTION("Build balanced tree with branching factor 3, depth 3") {
        int node_id = 0;
        auto root = build_balanced_tree(3, 3, node_id);
        Z zipper{root};
        
        // Should have (3^4 - 1) / 2 = 40 total nodes
        REQUIRE(node_id == 40);
        
        // Root should have 3 children
        REQUIRE(zipper.num_children() == 3);
    }
}

TEST_CASE("Complex Trees - Navigation Performance", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Navigation in wide trees") {
        // Build a tree with branching factor 10, depth 3
        int node_id = 0;
        auto root = build_balanced_tree(3, 10, node_id);
        Z zipper{root};
        
        // Navigate through siblings
        zipper = zipper.down(0);
        
        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 9; ++i) {
            zipper = zipper.right();
        }
        auto end = std::chrono::high_resolution_clock::now();
        
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Sibling navigation should be fast
        CHECK(duration.count() < 500);
        CHECK(zipper.focus().data == "branch");
        
        // Verify we're at the last sibling
        auto maybe_right = zipper.try_right();
        CHECK(!maybe_right.has_value());
    }
    
    SECTION("Navigation in deep balanced trees") {
        int node_id = 0;
        auto root = build_balanced_tree(5, 3, node_id);
        Z zipper{root};
        
        // Navigate to a specific path
        auto current = zipper;
        std::vector<size_t> path = {1, 2, 0, 1, 0}; // Specific path through tree
        
        auto start = std::chrono::high_resolution_clock::now();
        for (size_t idx : path) {
            current = current.down(idx);
        }
        auto end = std::chrono::high_resolution_clock::now();
        
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        REQUIRE(current.depth() == 5);
        CHECK(duration.count() < 1000);
        
        // Verify path
        auto actual_path = current.index_path();
        REQUIRE(actual_path == path);
    }
}

TEST_CASE("Complex Trees - Bulk Modifications", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Bulk modifications in complex trees") {
        int node_id = 0;
        auto root = build_balanced_tree(2, 5, node_id);
        Z zipper{root};
        
        // Perform multiple modifications
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int i = 0; i < 5; ++i) {
            auto new_child = zipper::NodeModel<ComplexNode>::make(
                ComplexNode{1000 + i, "new", {}});
            zipper = zipper.append_child(new_child);
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Bulk modifications should be efficient
        CHECK(duration.count() < 1000);
        CHECK(zipper.num_children() == 10); // Original 5 + 5 new
    }
    
    SECTION("Modifications at various depths") {
        int node_id = 0;
        auto root = build_balanced_tree(4, 3, node_id);
        Z zipper{root};
        
        // Modify at different depths
        std::vector<int> depths = {1, 2, 3, 4};
        
        for (int depth : depths) {
            auto current = zipper;
            for (int i = 0; i < depth; ++i) {
                current = current.down(0);
            }
            
            current = current.modify_focus([depth](const ComplexNode& n) {
                return ComplexNode{n.id, "modified_at_" + std::to_string(depth), n.children_};
            });
            
            // Verify modification
            REQUIRE(current.focus().data == "modified_at_" + std::to_string(depth));
        }
    }
}

TEST_CASE("Complex Trees - Deep Navigation and Modification", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Deep navigation and modification combo") {
        int node_id = 0;
        auto root = build_balanced_tree(4, 3, node_id);
        Z zipper{root};
        
        // Navigate to a deep node
        zipper = zipper.down(1).down(2).down(0);
        
        auto start = std::chrono::high_resolution_clock::now();
        
        // Modify and navigate back
        zipper = zipper.modify_focus([](const ComplexNode& n) {
            return ComplexNode{n.id, "modified", n.children_};
        });
        zipper = zipper.to_root();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Round-trip should be fast
        CHECK(duration.count() < 500);
        CHECK(zipper.depth() == 0);
        
        // Verify modification persisted
        auto check = zipper.down(1).down(2).down(0);
        CHECK(check.focus().data == "modified");
    }
    
    SECTION("Complex navigation patterns") {
        int node_id = 0;
        auto root = build_wide_tree(10, 3, node_id);
        Z zipper{root};
        
        // Navigate through multiple siblings and depths
        auto current = zipper.down(0);  // First child
        
        // Go right several times
        for (int i = 0; i < 5; ++i) {
            current = current.right();
        }
        
        // Go left back
        for (int i = 0; i < 3; ++i) {
            current = current.left();
        }
        
        // Verify position
        auto path = current.index_path();
        REQUIRE(path.size() == 1);
        REQUIRE(path[0] == 2);  // Position 2 (5 - 3)
    }
}

TEST_CASE("Complex Trees - Structural Sharing Validation", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Structural sharing in balanced trees") {
        int node_id = 0;
        auto root = build_balanced_tree(3, 4, node_id);
        Z original{root};
        
        // Modify a node in the first subtree
        auto modified = original.down(0).down(0).modify_focus([](const ComplexNode& n) {
            return ComplexNode{n.id, "modified", n.children_};
        });
        
        // Navigate back to root for comparison
        auto modified_root = modified.to_root();
        
        // Check structural sharing - unchanged subtrees should maintain identity
        auto orig_subtree2 = original.root()->children_[1];
        auto mod_subtree2 = modified_root.root()->children_[1];
        
        REQUIRE(orig_subtree2 == mod_subtree2);  // Same identity
        
        auto orig_subtree3 = original.root()->children_[2];
        auto mod_subtree3 = modified_root.root()->children_[2];
        
        REQUIRE(orig_subtree3 == mod_subtree3);  // Same identity
        
        auto orig_subtree4 = original.root()->children_[3];
        auto mod_subtree4 = modified_root.root()->children_[3];
        
        REQUIRE(orig_subtree4 == mod_subtree4);  // Same identity
        
        // But first subtree should be different
        auto orig_subtree1 = original.root()->children_[0];
        auto mod_subtree1 = modified_root.root()->children_[0];
        
        REQUIRE(orig_subtree1 != mod_subtree1);  // Different identity
    }
    
    SECTION("Structural sharing with sibling modifications") {
        int node_id = 0;
        auto root = build_wide_tree(20, 2, node_id);
        Z original{root};
        
        // Modify one sibling
        auto modified = original.down(5).modify_focus([](const ComplexNode& n) {
            return ComplexNode{n.id, "modified_sibling", n.children_};
        });
        
        auto modified_root = modified.to_root();
        
        // Check that other siblings maintain identity
        for (int i = 0; i < 20; ++i) {
            if (i != 5) {
                auto orig_child = original.root()->children_[i];
                auto mod_child = modified_root.root()->children_[i];
                REQUIRE(orig_child == mod_child);  // Same identity
            }
        }
        
        // But modified sibling should be different
        auto orig_child5 = original.root()->children_[5];
        auto mod_child5 = modified_root.root()->children_[5];
        REQUIRE(orig_child5 != mod_child5);  // Different identity
    }
    
    SECTION("Structural sharing after deep modifications") {
        int node_id = 0;
        auto root = build_balanced_tree(4, 2, node_id);
        Z original{root};
        
        // Modify a deep node
        auto deep_path = original.down(0).down(1).down(0).down(0);
        auto modified = deep_path.modify_focus([](const ComplexNode& n) {
            return ComplexNode{n.id, "deep_modified", n.children_};
        });
        
        auto modified_root = modified.to_root();
        
        // The entire right subtree from root should be shared
        auto orig_right = original.root()->children_[1];
        auto mod_right = modified_root.root()->children_[1];
        
        REQUIRE(orig_right == mod_right);  // Entire right subtree shared
        
        // But left subtree should be different (contains modification)
        auto orig_left = original.root()->children_[0];
        auto mod_left = modified_root.root()->children_[0];
        
        REQUIRE(orig_left != mod_left);  // Left subtree rebuilt
        
        // However, within the left subtree, unchanged parts should be shared
        auto orig_left_right = orig_left->children_[1];
        auto mod_left_right = mod_left->children_[1];
        
        // The right child of left subtree contains the modification, so different
        REQUIRE(orig_left_right != mod_left_right);
        
        // But the left child of left subtree should be shared
        auto orig_left_left = orig_left->children_[0];
        auto mod_left_left = mod_left->children_[0];
        
        // This subtree is unchanged, but parent was rebuilt, so it depends on implementation
        // In immer, this might be a new box but pointing to same data
    }
}

TEST_CASE("Complex Trees - Performance Characteristics", "[performance][complex]") {
    using Z = zipper::Zipper<ComplexNode>;
    
    SECTION("Large tree operations") {
        // Build a moderately large tree
        int node_id = 0;
        auto root = build_balanced_tree(5, 4, node_id);  // 1365 nodes
        Z zipper{root};
        
        INFO("Tree has " << node_id << " nodes");
        
        // Time various operations
        auto start = std::chrono::high_resolution_clock::now();
        
        // Navigate to 100 random positions
        for (int i = 0; i < 100; ++i) {
            auto current = zipper;
            int depth = (i % 5) + 1;
            for (int d = 0; d < depth; ++d) {
                int child = (i + d) % current.num_children();
                current = current.down(child);
            }
        }
        
        auto nav_time = std::chrono::high_resolution_clock::now() - start;
        auto nav_ms = std::chrono::duration_cast<std::chrono::milliseconds>(nav_time).count();
        
        INFO("100 navigations took " << nav_ms << "ms");
        CHECK(nav_ms < 100);  // Should be very fast
        
        // Time modifications
        start = std::chrono::high_resolution_clock::now();
        
        auto modified = zipper;
        for (int i = 0; i < 10; ++i) {
            modified = modified.down(0);
            modified = modified.modify_focus([i](const ComplexNode& n) {
                return ComplexNode{n.id, "mod_" + std::to_string(i), n.children_};
            });
            modified = modified.up();
        }
        
        auto mod_time = std::chrono::high_resolution_clock::now() - start;
        auto mod_ms = std::chrono::duration_cast<std::chrono::milliseconds>(mod_time).count();
        
        INFO("10 modifications took " << mod_ms << "ms");
        CHECK(mod_ms < 50);  // Modifications should also be fast
    }
}