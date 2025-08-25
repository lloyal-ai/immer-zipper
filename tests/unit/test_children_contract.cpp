// ============================================================================
// Critical Bug Test: LeafPatch children() Allocation
// ============================================================================
// This test demonstrates that LeafPatch's children() method allocates memory
// on every call, defeating the purpose of it being a lightweight overlay.
// This violates the no-allocation contract needed for Calibrate's validators.
//
// Expected: children() returns const ref without allocation
// Actual: children() builds and returns new vector each time

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/modules/transients.hpp>
#include <zipper/core/zipper_config.hpp>
#include <chrono>

// Test node
struct ChildrenTestNode {
    int value;
    immer::vector<immer::box<ChildrenTestNode>> children_;
    
    // Phase 1: Return by const& for zero allocations
    const immer::vector<immer::box<ChildrenTestNode>>& children() const { return children_; }
    ChildrenTestNode with_children(immer::vector<immer::box<ChildrenTestNode>> ch) const {
        return ChildrenTestNode{value, std::move(ch)};
    }
    
    bool operator==(const ChildrenTestNode& other) const {
        return value == other.value && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<ChildrenTestNode> {
    using handle = immer::box<ChildrenTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(ChildrenTestNode v) {
        return immer::box<ChildrenTestNode>{std::move(v)};
    }
};
}

TEST_CASE("LeafPatch children() allocates on every call", "[critical][bug][leafpatch]") {
    using Z = zipper::Zipper<ChildrenTestNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    // Create a simple tree
    auto child1 = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{10, {}});
    auto child2 = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{20, {}});
    auto root = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{1, {child1, child2}});
    
    Z zipper{root};
    
    SECTION("LeafPatch children() allocates when appended children exist") {
        TZ tz{zipper, TZ::Mode::LeafPatch};
        tz.begin_transaction();
        
        // Append some children in LeafPatch mode
        auto new_child1 = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{30, {}});
        auto new_child2 = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{40, {}});
        tz.append_child(new_child1);
        tz.append_child(new_child2);
        
        #ifdef IMZ_TRACK_ALLOCS
        // Call children() multiple times and measure allocations
        zipper::detail::alloc_guard guard;
        
        // Each call to children() should return const ref, but currently allocates
        auto children1 = tz.children();
        auto allocs1 = guard.count_delta();
        
        auto children2 = tz.children();
        auto allocs2 = guard.count_delta();
        
        auto children3 = tz.children();
        auto allocs3 = guard.count_delta();
        
        INFO("First children() call: " << allocs1 << " allocations");
        INFO("Total after 3 calls: " << allocs3 << " allocations");
        
        // BUG: Each call allocates because it builds a new vector
        // combining base children with appended children
        REQUIRE(allocs3 == 0);  // EXPECTED TO FAIL
        #else
        WARN("IMZ_TRACK_ALLOCS not defined - cannot measure allocations");
        #endif
    }
    
    SECTION("Performance impact of children() allocation") {
        TZ tz{zipper, TZ::Mode::LeafPatch};
        tz.begin_transaction();
        
        // Add many appended children
        for (int i = 0; i < 10; ++i) {
            auto child = zipper::NodeModel<ChildrenTestNode>::make(ChildrenTestNode{100 + i, {}});
            tz.append_child(child);
        }
        
        // Measure time for repeated children() calls
        using namespace std::chrono;
        const int iterations = 1000;
        
        auto start = steady_clock::now();
        for (int i = 0; i < iterations; ++i) {
            auto children = tz.children();
            // Validator would inspect children here
            volatile auto size = children.size();
            (void)size;
        }
        auto end = steady_clock::now();
        
        auto duration = duration_cast<microseconds>(end - start);
        auto per_call = duration.count() / iterations;
        
        INFO("Average time per children() call: " << per_call << "μs");
        INFO("For Calibrate L1 validators with ~10μs budget, this is too expensive");
        
        // This is way too slow for microsecond budgets
        REQUIRE(per_call < 1);  // EXPECTED TO FAIL
    }
    
    SECTION("Current workaround vs proper solution") {
        INFO("Current implementation (WRONG):");
        INFO("  children() builds new vector combining base + appended");
        INFO("  Returns by value, causing allocation");
        INFO("");
        INFO("Spec solution (CORRECT):");
        INFO("  children() returns base view only (const ref)");
        INFO("  LeafPatch is write-only until commit");
        INFO("  Zero allocations during speculation");
        INFO("");
        INFO("This is INTENTIONAL design, not a limitation");
        
        // Document the critical difference
        REQUIRE(false);
    }
}

TEST_CASE("LeafPatch design principle", "[critical][bug][leafpatch]") {
    INFO("LeafPatch is designed to be a LIGHTWEIGHT overlay");
    INFO("Key principles:");
    INFO("  1. O(1) creation");
    INFO("  2. No allocations during speculation");
    INFO("  3. Write-only semantics until commit");
    INFO("  4. Single O(depth) rebuild on commit");
    INFO("");
    INFO("Current implementation violates principle #2");
    INFO("This makes it unusable for Calibrate's micro-beam speculation");
    
    // This test documents the design violation
    REQUIRE(false);
}