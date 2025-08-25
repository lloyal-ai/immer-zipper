// ============================================================================
// CalSession-style Smoke Test (Post-Phase 2)
// ============================================================================
// Lightweight simulation of CalSession patterns to catch behavioral regressions
// early. No performance gates yet - just correctness verification.
// After Phase 3: Add timing/alloc gates
// After Phase 4: Full production payload simulation
//
// Smoke test scope:
//  - ✅ Focus preservation (anchor remapping)
//  - ✅ Cheap forks isolation
//  - ✅ Determinism
//  - ❌ Global allocation assertions (moved to Phase 3 perf gates)

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/modules/transients.hpp>
#include <random>
#include <functional>

// CalSession-like node with value and children
struct CalNode {
    int value;
    std::string label;
    immer::vector<immer::box<CalNode>> children_;
    
    const immer::vector<immer::box<CalNode>>& children() const { return children_; }
    CalNode with_children(immer::vector<immer::box<CalNode>> ch) const {
        return CalNode{value, label, std::move(ch)};
    }
    
    bool operator==(const CalNode& other) const {
        return value == other.value && label == other.label && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<CalNode> {
    using handle = immer::box<CalNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(CalNode v) {
        return immer::box<CalNode>{std::move(v)};
    }
};
}

// Helper to build random trees with deterministic structure
auto build_random_tree(uint32_t seed, int max_depth, int max_branch) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> branch_dist(0, max_branch);
    std::uniform_int_distribution<int> value_dist(100, 999);
    
    std::function<zipper::NodeModel<CalNode>::handle(int)> build = 
        [&](int depth) -> zipper::NodeModel<CalNode>::handle {
            int val = value_dist(rng);
            std::string label = "node_" + std::to_string(val);
            
            if (depth >= max_depth) {
                return zipper::NodeModel<CalNode>::make(CalNode{val, label, {}});
            }
            
            int num_children = branch_dist(rng);
            immer::vector<zipper::NodeModel<CalNode>::handle> children;
            for (int i = 0; i < num_children; ++i) {
                children = children.push_back(build(depth + 1));
            }
            
            return zipper::NodeModel<CalNode>::make(CalNode{val, label, children});
        };
    
    return build(0);
}

// Simple hash for determinism checking
size_t hash_tree(const zipper::NodeModel<CalNode>::handle& node) {
    size_t h = std::hash<int>{}(node->value);
    h ^= std::hash<std::string>{}(node->label) << 1;
    for (const auto& child : node->children()) {
        h ^= hash_tree(child) << 2;
    }
    return h;
}

TEST_CASE("CalSession-style microbeam preserves focus and isolation", "[cal-sim][smoke]") {
    using Z = zipper::Zipper<CalNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    const uint32_t SEED = 0xCAFEBABE;
    auto root = build_random_tree(SEED, /*depth=*/5, /*max_branch=*/3);
    Z base{root};
    
    SECTION("Micro-beam: 50 overlays preserve focus through promotion") {
        // Simulate micro-beam speculation with 50 candidates
        // Each modifies, appends, navigates (forcing promotion), then commits
        
        for (int i = 0; i < 50; ++i) {
            TZ tz{base};
            tz.begin_transaction();
            
            // Navigate to a position (if tree has children)
            if (!base.focus().children().empty()) {
                tz.down(0);
                
                // Remember our focus before modifications
                auto focus_before = tz.focus();
                
                // Modify the focused node
                tz.modify_focus([i](const CalNode& n) {
                    return CalNode{n.value + i, n.label + "_mod" + std::to_string(i), n.children_};
                });
                
                // Append a child (in LeafPatch mode)
                auto new_child = zipper::NodeModel<CalNode>::make(
                    CalNode{9000 + i, "appended_" + std::to_string(i), {}}
                );
                tz.append_child(new_child);
                
                // Navigate down to force promotion to SpineTxn
                if (!tz.focus().children().empty()) {
                    tz.down(0);  // Promotion happens here
                    tz.up();     // Go back
                }
                
                // Insert a sibling before current position
                tz.up();
                auto sibling = zipper::NodeModel<CalNode>::make(
                    CalNode{8000 + i, "sibling_" + std::to_string(i), {}}
                );
                tz.insert_child(sibling, 0);
                
                // Navigate back to original position
                // With anchor remapping, this should work correctly
                tz.down(0);
                
                // Commit and verify focus preservation
                auto result = tz.commit();
                
                // Focus should be on the modified node
                REQUIRE(result.focus().value == focus_before.value + i);
                REQUIRE(result.focus().label == focus_before.label + "_mod" + std::to_string(i));
            } else {
                // Root only - just modify and commit
                tz.modify_focus([i](const CalNode& n) {
                    return CalNode{n.value + i, n.label + "_mod" + std::to_string(i), n.children_};
                });
                
                auto result = tz.commit();
                REQUIRE(result.focus().value == base.focus().value + i);
            }
        }
    }
    
    SECTION("Cheap forks remain isolated") {
        // Two independent transients from same base
        // Verify commits don't affect each other
        
        TZ fork_a{base};
        TZ fork_b{base};
        
        fork_a.begin_transaction();
        fork_b.begin_transaction();
        
        // Fork A adds child with value 42
        auto child_a = zipper::NodeModel<CalNode>::make(CalNode{42, "fork_a", {}});
        fork_a.append_child(child_a);
        
        // Fork B adds child with value 43
        auto child_b = zipper::NodeModel<CalNode>::make(CalNode{43, "fork_b", {}});
        fork_b.append_child(child_b);
        
        // Commit both
        auto result_a = fork_a.commit();
        auto result_b = fork_b.commit();
        
        // Results should be different (isolated)
        REQUIRE(result_a.focus_handle() != result_b.focus_handle());
        
        // Each should have their own child
        auto children_a = result_a.focus().children();
        auto children_b = result_b.focus().children();
        
        // Find the appended children
        bool found_42 = false, found_43_in_a = false;
        for (const auto& child : children_a) {
            if (child->value == 42) found_42 = true;
            if (child->value == 43) found_43_in_a = true;
        }
        
        bool found_43 = false, found_42_in_b = false;
        for (const auto& child : children_b) {
            if (child->value == 43) found_43 = true;
            if (child->value == 42) found_42_in_b = true;
        }
        
        REQUIRE(found_42);       // A has 42
        REQUIRE(!found_43_in_a); // A doesn't have 43
        REQUIRE(found_43);       // B has 43
        REQUIRE(!found_42_in_b); // B doesn't have 42
    }
    
    SECTION("Deterministic execution with fixed seed") {
        // Run the same sequence twice with same seed
        // Should produce identical results
        
        auto run_sequence = [](uint32_t seed) {
            auto tree = build_random_tree(seed, 4, 2);
            Z z{tree};
            
            // Perform deterministic sequence of operations
            TZ tz{z};
            tz.begin_transaction();
            
            // Modify root
            tz.modify_focus([](const CalNode& n) {
                return CalNode{n.value * 2, n.label + "_doubled", n.children_};
            });
            
            // Add some children
            for (int i = 0; i < 3; ++i) {
                auto child = zipper::NodeModel<CalNode>::make(
                    CalNode{1000 + i, "det_child_" + std::to_string(i), {}}
                );
                tz.append_child(child);
            }
            
            // Navigate if possible
            if (!tz.focus().children().empty()) {
                tz.down(0);
                tz.modify_focus([](const CalNode& n) {
                    return CalNode{n.value + 777, n.label + "_lucky", n.children_};
                });
            }
            
            auto result = tz.commit();
            // Navigate to root
            while (result.depth() > 0) {
                result = result.up();
            }
            return result.focus_handle();
        };
        
        // Run twice with same seed
        auto result1 = run_sequence(0xDEADBEEF);
        auto result2 = run_sequence(0xDEADBEEF);
        
        // Hash should be identical
        REQUIRE(hash_tree(result1) == hash_tree(result2));
        
        // Content should be identical (deterministic execution)
        REQUIRE(*result1 == *result2);
    }
    
    // --- Note on allocation tracking --------------------------------------------
    // We intentionally do NOT assert global allocation counts in this smoke test.
    // Our contractual guarantee is:
    //   "Zero-allocation navigation within inline capacity for the zipper path."
    // That guarantee is enforced in Phase 3 performance gates (Release + -O3) with
    // IMZ_TRACK_ALLOCS enabled and dedicated tests (e.g. [hard_gates]).
    //
    // Tracking allocations inside persistent containers (e.g., immer::vector) is
    // environment-dependent. If/when needed, enable a test-only policy hook
    // (e.g., IMZ_TRACK_IMMER_ALLOCS) and cover it in perf tests, not here.
}

TEST_CASE("CalSession-style navigation preserves semantics", "[cal-sim][smoke]") {
    using Z = zipper::Zipper<CalNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    // Build a tree with known structure
    auto leaf1 = zipper::NodeModel<CalNode>::make(CalNode{101, "leaf1", {}});
    auto leaf2 = zipper::NodeModel<CalNode>::make(CalNode{102, "leaf2", {}});
    auto leaf3 = zipper::NodeModel<CalNode>::make(CalNode{103, "leaf3", {}});
    
    auto branch = zipper::NodeModel<CalNode>::make(CalNode{201, "branch", {leaf1, leaf2}});
    auto root = zipper::NodeModel<CalNode>::make(CalNode{301, "root", {branch, leaf3}});
    
    Z base{root};
    
    SECTION("Complex navigation with modifications") {
        TZ tz{base};
        tz.begin_transaction();
        
        // Navigate to branch
        tz.down(0);
        REQUIRE(tz.focus().value == 201);
        
        // Navigate to first leaf
        tz.down(0);
        REQUIRE(tz.focus().value == 101);
        
        // Modify it
        tz.modify_focus([](const CalNode& n) {
            return CalNode{n.value + 1000, n.label + "_modified", n.children_};
        });
        
        // Go to parent, insert before
        tz.up();
        auto new_leaf = zipper::NodeModel<CalNode>::make(CalNode{100, "leaf0", {}});
        tz.insert_child(new_leaf, 0);
        
        // Navigate to what was the first leaf (now at index 1)
        tz.down(0);  // With anchor remapping, should still get to our modified node
        
        auto result = tz.commit();
        
        // Should be focused on the modified leaf
        REQUIRE(result.focus().value == 1101);
        REQUIRE(result.focus().label == "leaf1_modified");
        
        // Verify tree structure
        auto branch_children = result.up().focus().children();
        REQUIRE(branch_children.size() == 3);
        REQUIRE((*branch_children[0]).value == 100);  // New leaf
        REQUIRE((*branch_children[1]).value == 1101); // Our modified leaf
        REQUIRE((*branch_children[2]).value == 102);  // Original leaf2
    }
    
    SECTION("LeafPatch to SpineTxn promotion preserves edits") {
        TZ tz{base, TZ::Mode::LeafPatch};
        tz.begin_transaction();
        
        // In LeafPatch mode, append children
        for (int i = 0; i < 5; ++i) {
            auto child = zipper::NodeModel<CalNode>::make(
                CalNode{400 + i, "batch_" + std::to_string(i), {}}
            );
            tz.append_child(child);
        }
        
        // Still in LeafPatch
        REQUIRE(tz.current_mode() == TZ::Mode::LeafPatch);
        
        // Navigate to force promotion
        tz.down(0);
        REQUIRE(tz.current_mode() == TZ::Mode::SpineTxn);
        
        // Should be able to navigate to the new children
        tz.up();
        auto base_children = base.focus().children().size();
        
        // Navigate to first appended child
        tz.down(base_children);
        REQUIRE(tz.focus().value == 400);
        
        // Commit preserves everything
        auto result = tz.commit();
        REQUIRE(result.focus().value == 400);
        
        // All appended children should be there
        auto final_children = result.up().focus().children();
        REQUIRE(final_children.size() == base_children + 5);
    }
}