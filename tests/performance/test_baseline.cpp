// ============================================================================
// Performance Baseline Tests - Phase 0
// ============================================================================
// This test establishes baseline performance metrics for the current
// implementation. These metrics will be used to measure improvements
// in Phase 1 and beyond.

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/modules/transients.hpp>
#include <zipper/core/zipper_config.hpp>
#include <chrono>
#include <vector>
#include <iomanip>
#include <sstream>
#include <fstream>

// Test node for benchmarking
struct BenchNode {
    int value;
    immer::vector<immer::box<BenchNode>> children_;
    
    // Phase 1: Return by const& for zero allocations
    const immer::vector<immer::box<BenchNode>>& children() const { return children_; }
    BenchNode with_children(immer::vector<immer::box<BenchNode>> ch) const {
        return BenchNode{value, std::move(ch)};
    }
    
    bool operator==(const BenchNode& other) const {
        return value == other.value && children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<BenchNode> {
    using handle = immer::box<BenchNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(BenchNode v) {
        return immer::box<BenchNode>{std::move(v)};
    }
};
}

// Helper to build a tree of given depth
static auto build_tree(int depth, int branching = 2) {
    using handle = zipper::NodeModel<BenchNode>::handle;
    
    if (depth == 0) {
        return zipper::NodeModel<BenchNode>::make(BenchNode{depth, {}});
    }
    
    immer::vector<handle> children;
    for (int i = 0; i < branching; ++i) {
        children = children.push_back(build_tree(depth - 1, branching));
    }
    
    return zipper::NodeModel<BenchNode>::make(BenchNode{depth, children});
}

// Timing helper
template<typename F>
static auto measure_time(F&& fn, int iterations = 100) {
    using namespace std::chrono;
    
    // Warmup
    for (int i = 0; i < 10; ++i) {
        fn();
    }
    
    auto start = steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        fn();
    }
    auto end = steady_clock::now();
    
    return duration_cast<microseconds>(end - start).count() / iterations;
}

TEST_CASE("Baseline performance metrics", "[baseline][performance]") {
    using Z = zipper::Zipper<BenchNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    // Results will be saved here
    std::stringstream results;
    results << "# Performance Baseline - Phase 0\n";
    results << "Date: " << __DATE__ << " " << __TIME__ << "\n\n";
    results << "## Performance Metrics\n\n";
    results << "| Operation | Depth | Time (μs) | Allocations | Bytes |\n";
    results << "|-----------|-------|-----------|-------------|-------|\n";
    
    SECTION("Navigation timing baseline") {
        auto tree = build_tree(10, 2);
        Z zipper{tree};
        
        // Measure down() operation
        {
            auto time = measure_time([&]() {
                volatile auto z = zipper.down(0);
            });
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            auto z = zipper.down(0);
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| down() | 1 | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| down() | 1 | " << time << " | N/A | N/A |\n";
            #endif
        }
        
        // Measure up() operation
        {
            auto z = zipper.down(0);
            auto time = measure_time([&]() {
                volatile auto z2 = z.up();
            });
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            auto z2 = z.up();
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| up() | 1 | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| up() | 1 | " << time << " | N/A | N/A |\n";
            #endif
        }
        
        // Measure deep navigation
        {
            auto time = measure_time([&]() {
                auto z = zipper;
                for (int i = 0; i < 5; ++i) {
                    z = z.down(0);
                }
            });
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            auto z = zipper;
            for (int i = 0; i < 5; ++i) {
                z = z.down(0);
            }
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| down()×5 | 5 | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| down()×5 | 5 | " << time << " | N/A | N/A |\n";
            #endif
        }
    }
    
    SECTION("Commit timing baseline") {
        // Test commit at various depths
        std::vector<int> depths = {10, 100, 1000};
        
        for (int depth : depths) {
            auto tree = build_tree(std::min(depth, 15), 2);  // Cap tree depth for memory
            Z zipper{tree};
            
            // Navigate to leaf
            auto z = zipper;
            for (int i = 0; i < std::min(depth, 10); ++i) {
                if (z.num_children() > 0) {
                    z = z.down(0);
                }
            }
            
            // Measure commit time
            auto time = measure_time([&]() {
                auto z2 = z.modify_focus([](const BenchNode& n) {
                    return BenchNode{n.value + 1, n.children_};
                });
            }, 50);  // Fewer iterations for expensive operations
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            auto z2 = z.modify_focus([](const BenchNode& n) {
                return BenchNode{n.value + 1, n.children_};
            });
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| commit | " << depth << " | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| commit | " << depth << " | " << time << " | N/A | N/A |\n";
            #endif
        }
    }
    
    SECTION("TransientZipper baseline") {
        auto tree = build_tree(10, 2);
        Z zipper{tree};
        
        // LeafPatch mode
        {
            auto time = measure_time([&]() {
                TZ tz{zipper, TZ::Mode::LeafPatch};
                tz.begin_transaction();
                auto child = zipper::NodeModel<BenchNode>::make(BenchNode{99, {}});
                tz.append_child(child);
                tz.append_child(child);
                auto result = tz.commit();
            }, 50);
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            TZ tz{zipper, TZ::Mode::LeafPatch};
            tz.begin_transaction();
            auto child = zipper::NodeModel<BenchNode>::make(BenchNode{99, {}});
            tz.append_child(child);
            tz.append_child(child);
            auto result = tz.commit();
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| LeafPatch | N/A | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| LeafPatch | N/A | " << time << " | N/A | N/A |\n";
            #endif
        }
        
        // SpineTxn mode
        {
            auto time = measure_time([&]() {
                TZ tz{zipper, TZ::Mode::SpineTxn};
                tz.begin_transaction();
                tz.down(0);
                tz.modify([](const BenchNode& n) {
                    return BenchNode{n.value * 2, n.children_};
                });
                tz.up();
                auto result = tz.commit();
            }, 50);
            
            #ifdef IMZ_TRACK_ALLOCS
            zipper::detail::alloc_reset();
            TZ tz{zipper, TZ::Mode::SpineTxn};
            tz.begin_transaction();
            tz.down(0);
            tz.modify([](const BenchNode& n) {
                return BenchNode{n.value * 2, n.children_};
            });
            tz.up();
            auto result = tz.commit();
            auto allocs = zipper::detail::get_alloc_count();
            auto bytes = zipper::detail::get_alloc_bytes();
            results << "| SpineTxn | N/A | " << time << " | " << allocs << " | " << bytes << " |\n";
            #else
            results << "| SpineTxn | N/A | " << time << " | N/A | N/A |\n";
            #endif
        }
    }
    
    // Output results
    INFO(results.str());
    
    // Save to file
    std::ofstream file("baseline_metrics.txt");
    if (file.is_open()) {
        file << results.str();
        file.close();
        INFO("Baseline metrics saved to baseline_metrics.txt");
    }
}

TEST_CASE("Allocation baseline", "[baseline][allocations]") {
    #ifdef IMZ_TRACK_ALLOCS
    using Z = zipper::Zipper<BenchNode>;
    
    auto tree = build_tree(10, 2);
    Z zipper{tree};
    
    INFO("Allocation baseline measurements:");
    
    // Reset and measure each operation
    zipper::detail::alloc_reset();
    
    SECTION("Navigation allocations") {
        auto z1 = zipper.down(0);
        INFO("down(): " << zipper::detail::get_alloc_count() << " allocations, " 
             << zipper::detail::get_alloc_bytes() << " bytes");
        
        zipper::detail::alloc_reset();
        auto z2 = z1.up();
        INFO("up(): " << zipper::detail::get_alloc_count() << " allocations, "
             << zipper::detail::get_alloc_bytes() << " bytes");
        
        zipper::detail::alloc_reset();
        auto z3 = z1.down(0);
        auto z4 = z3.down(0);
        INFO("down()×2: " << zipper::detail::get_alloc_count() << " allocations, "
             << zipper::detail::get_alloc_bytes() << " bytes");
    }
    
    SECTION("Modification allocations") {
        zipper::detail::alloc_reset();
        auto z = zipper.modify_focus([](const BenchNode& n) {
            return BenchNode{n.value + 1, n.children_};
        });
        INFO("modify_focus(): " << zipper::detail::get_alloc_count() << " allocations, "
             << zipper::detail::get_alloc_bytes() << " bytes");
    }
    #else
    WARN("IMZ_TRACK_ALLOCS not defined - allocation tracking disabled");
    WARN("Rebuild with -DIMZ_TRACK_ALLOCS=ON to enable allocation measurements");
    #endif
}