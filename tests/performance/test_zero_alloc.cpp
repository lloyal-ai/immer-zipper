// ============================================================================
// Critical Bug Test: Navigation Allocations
// ============================================================================
// This test demonstrates that current navigation operations allocate memory,
// violating Calibrate's requirement for zero-allocation const navigation.
// L1/L2 validators have microsecond budgets and cannot afford allocations.
//
// Expected: Zero allocations for navigation operations
// Actual: Every down()/up()/left()/right() allocates via immer::vector

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/core/zipper_config.hpp>

// Test node using immer::box (current implementation)
struct AllocTestNode {
    int value;
    immer::vector<immer::box<AllocTestNode>> children_;
    
    immer::vector<immer::box<AllocTestNode>> children() const { return children_; }
    AllocTestNode with_children(immer::vector<immer::box<AllocTestNode>> ch) const {
        return AllocTestNode{value, std::move(ch)};
    }
};

namespace zipper {
template<>
struct NodeModel<AllocTestNode> {
    using handle = immer::box<AllocTestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(AllocTestNode v) {
        return immer::box<AllocTestNode>{std::move(v)};
    }
};
}

TEST_CASE("Navigation allocates memory", "[critical][bug][allocations]") {
    using Z = zipper::Zipper<AllocTestNode>;
    
    // Build a tree with depth 10
    auto leaf = zipper::NodeModel<AllocTestNode>::make(AllocTestNode{0, {}});
    auto current = leaf;
    for (int i = 1; i <= 10; ++i) {
        current = zipper::NodeModel<AllocTestNode>::make(
            AllocTestNode{i, {current}}
        );
    }
    
    Z zipper{current};
    
    SECTION("down() allocates") {
        #ifdef IMZ_TRACK_ALLOCS
        zipper::detail::alloc_guard guard;
        
        // Navigate down - should be zero-alloc but isn't
        auto z = zipper.down(0);
        
        auto allocs = guard.count_delta();
        INFO("down() performed " << allocs << " allocations");
        INFO("Allocated " << guard.bytes_delta() << " bytes");
        
        // BUG: This allocates because crumbs_.push_back() creates new immer::vector
        REQUIRE(allocs == 0);  // EXPECTED TO FAIL
        #else
        WARN("IMZ_TRACK_ALLOCS not defined - cannot measure allocations");
        WARN("Rebuild with -DIMZ_TRACK_ALLOCS=ON to enable this test");
        #endif
    }
    
    SECTION("up() allocates") {
        auto z = zipper.down(0);
        
        #ifdef IMZ_TRACK_ALLOCS
        zipper::detail::alloc_guard guard;
        
        // Navigate up - should be zero-alloc but isn't
        auto z2 = z.up();
        
        auto allocs = guard.count_delta();
        INFO("up() performed " << allocs << " allocations");
        
        // BUG: This allocates because crumbs_.take() creates new immer::vector
        REQUIRE(allocs == 0);  // EXPECTED TO FAIL
        #else
        WARN("IMZ_TRACK_ALLOCS not defined");
        #endif
    }
    
    SECTION("Multiple navigations accumulate allocations") {
        #ifdef IMZ_TRACK_ALLOCS
        zipper::detail::alloc_guard guard;
        
        // Navigate down 5 levels
        auto z = zipper;
        for (int i = 0; i < 5; ++i) {
            z = z.down(0);
        }
        
        auto allocs = guard.count_delta();
        INFO("5 down() operations performed " << allocs << " allocations");
        INFO("Total bytes allocated: " << guard.bytes_delta());
        
        // BUG: Each navigation allocates, accumulating memory pressure
        REQUIRE(allocs == 0);  // EXPECTED TO FAIL
        #else
        WARN("IMZ_TRACK_ALLOCS not defined");
        #endif
    }
    
    SECTION("Navigation in tight loops") {
        #ifdef IMZ_TRACK_ALLOCS
        // This simulates L1/L2 validator navigation patterns
        const int iterations = 100;
        
        zipper::detail::alloc_guard guard;
        
        for (int i = 0; i < iterations; ++i) {
            auto z = zipper.down(0);
            // In Calibrate, validators would inspect the node here
            volatile auto val = z.focus().value;  // Prevent optimization
            (void)val;
        }
        
        auto allocs = guard.count_delta();
        auto bytes = guard.bytes_delta();
        
        INFO("100 navigations performed " << allocs << " allocations");
        INFO("Total bytes allocated: " << bytes);
        INFO("Average bytes per navigation: " << bytes / iterations);
        
        // BUG: This shows the allocation pressure in hot paths
        // Calibrate L1 validators have ~10μs budgets, can't afford this
        REQUIRE(allocs == 0);  // EXPECTED TO FAIL
        #else
        WARN("IMZ_TRACK_ALLOCS not defined");
        FAIL("Cannot verify allocation behavior without tracking");
        #endif
    }
}

TEST_CASE("Allocation impact on Calibrate", "[critical][bug][allocations]") {
    INFO("Current implementation allocates on EVERY navigation operation");
    INFO("Impact on Calibrate:");
    INFO("  - L1 validators: ~10μs budget, need to navigate to parent/siblings");
    INFO("  - L2 validators: ≤300μs budget, need bounded traversals");
    INFO("  - Micro-beam: 50+ candidates per token, each needs speculation");
    INFO("");
    INFO("With allocations, the system CANNOT meet these budgets");
    INFO("Solution: Replace immer::vector<breadcrumb> with InlinedVector");
    
    // Document the critical nature of this bug
    REQUIRE(false);
}