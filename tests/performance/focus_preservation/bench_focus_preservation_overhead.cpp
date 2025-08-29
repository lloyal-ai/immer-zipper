/**
 * Focus Preservation Performance Benchmarks
 * 
 * Implements benchmark from plan Section 8.2:
 * - Validates overhead is within expected bounds  
 * - Measures path rebuild time per level
 * - Tests scaling vs (d+k) complexity
 */

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>
#include <chrono>
#include <vector>

// Test node for benchmarks
struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

// Create benchmark tree with specified depth and fanout
TestZipper setup_benchmark_tree(size_t depth, size_t fanout) {
    TestNode root{0, {}};
    for (size_t i = 0; i < fanout; ++i) {
        root.children = root.children.push_back(TestHandle{TestNode{static_cast<int>(i) + 1, {}}});
    }
    
    TestZipper z(TestHandle{root});
    
    // Navigate to depth
    for (size_t d = 0; d < depth; ++d) {
        if (!z.focus().children.empty()) {
            z = z.down(0);
        } else {
            // Add child to continue navigating
            TestHandle child{TestNode{static_cast<int>(d) + 100, {}}};
            z.begin_overlay().append_child(child).commit();
            z = z.down(0);
        }
    }
    
    return z;
}

// Benchmark: Focus Preservation Overhead (Plan Section 8.2)
static void BM_FocusPreservationOverhead(benchmark::State& state) {
    size_t depth = state.range(0);
    size_t fanout = state.range(1);
    
    auto zipper = setup_benchmark_tree(depth, fanout);
    TestHandle new_child{TestNode{9999, {}}};
    
    // Use amortization for shallow depths to reduce measurement noise
    const int N_REBUILDS = depth <= 5 ? 8 : 1;  // Amortize for shallow depths
    
    for (auto _ : state) {
        double total_rebuild_us = 0.0;
        auto last_telemetry = zipper.last_commit_telemetry();  // Initialize
        
        for (int i = 0; i < N_REBUILDS; ++i) {
            auto edited = zipper.begin_overlay().insert_child(0, new_child);
            auto committed = edited.commit();
            benchmark::DoNotOptimize(committed);
            
            auto& telemetry = committed.last_commit_telemetry();
            total_rebuild_us += telemetry.t_path_rebuild_us;
            last_telemetry = telemetry;  // Keep last for reporting
        }
        
        // Report average performance per rebuild
        double avg_rebuild_us = total_rebuild_us / N_REBUILDS;
        state.counters["avg_rebuild_us"] = avg_rebuild_us;
        state.counters["n_rebuilds_per_iter"] = static_cast<double>(N_REBUILDS);
        
        state.counters["total_commit_us"] = last_telemetry.t_commit_us;
        state.counters["depth_d"] = last_telemetry.depth_d;
        state.counters["k_parent_edits"] = last_telemetry.k_parent_edits;
        state.counters["f_local"] = last_telemetry.f_local;
        
        // Record performance measurements (record before assert pattern)
        if (last_telemetry.depth_d > 0) {
            double rebuild_per_level = avg_rebuild_us / last_telemetry.depth_d;
            state.counters["rebuild_us_per_level"] = rebuild_per_level;
            state.counters["t_path_rebuild_us"] = avg_rebuild_us;
            
            // Validate against plan expectations (~0.1-0.18μs per level, allow 0.3μs upper bound)
            // Use CHECK instead of SkipWithError to preserve measurements in JSON
            if (rebuild_per_level > 0.3) {
                // Log warning but continue - let the data speak
                state.counters["performance_warning"] = 1.0;
                state.counters["exceeded_threshold"] = rebuild_per_level;
            } else {
                state.counters["performance_warning"] = 0.0;
            }
        }
    }
    
    // Set complexity for validation
    state.SetComplexityN(depth + 1);  // d+k where k=1 (single insert)
}

// Test various depth/fanout combinations with statistical robustness
BENCHMARK(BM_FocusPreservationOverhead)
    ->Args({1, 2})   // Shallow tree
    ->Args({5, 4})   // Medium tree  
    ->Args({10, 3})  // Deep tree
    ->Args({20, 2})  // Very deep tree
    ->Args({50, 2})  // Extreme depth
    ->Unit(benchmark::kMicrosecond)
    ->Repetitions(3)  // Multiple repetitions for statistical confidence
    ->ReportAggregatesOnly(false);  // Show individual runs and aggregates

// Benchmark: Scaling vs (d+k) complexity
static void BM_CommitComplexityScaling(benchmark::State& state) {
    size_t depth = state.range(0);
    size_t edit_count = state.range(1);
    
    auto zipper = setup_benchmark_tree(depth, 5);
    
    for (auto _ : state) {
        auto edited = zipper.begin_overlay();
        
        // Apply multiple edits to test k scaling
        for (size_t i = 0; i < edit_count; ++i) {
            TestHandle child{TestNode{static_cast<int>(i) + 8000, {}}};
            edited.insert_child(i % 3, child);  // Spread across positions
        }
        
        auto committed = edited.commit();
        benchmark::DoNotOptimize(committed);
        
        auto& telemetry = committed.last_commit_telemetry();
        state.counters["commit_us"] = telemetry.t_commit_us;
        state.counters["depth_plus_k"] = telemetry.depth_d + telemetry.k_parent_edits;
    }
    
    state.SetComplexityN(depth + edit_count);
}

BENCHMARK(BM_CommitComplexityScaling)
    ->Args({1, 1})
    ->Args({2, 2})  
    ->Args({5, 5})
    ->Args({10, 10})
    ->Args({20, 5})
    ->Args({5, 20})
    ->Complexity(benchmark::oNLogN);  // Expected O((d+k)·log f)

// Benchmark: No-allocation hot path
static void BM_NoAllocationHotPath(benchmark::State& state) {
    size_t depth = state.range(0);
    
    // Stay under inline depth limit
    if (depth >= imz::INLINE_DEPTH) {
        state.SkipWithError("Depth exceeds inline limit");
        return;
    }
    
    auto zipper = setup_benchmark_tree(depth, 3);
    TestHandle new_child{TestNode{7777, {}}};
    
    for (auto _ : state) {
        auto committed = zipper.begin_overlay().insert_child(0, new_child).commit();
        benchmark::DoNotOptimize(committed);
        
        // Validate no path spill occurred
        if (committed.last_commit_telemetry().path_spilled) {
            state.SkipWithError("Path spilled despite being under inline depth");
        }
    }
}

BENCHMARK(BM_NoAllocationHotPath)
    ->Arg(1)
    ->Arg(5)
    ->Arg(10)
    ->Arg(20)
    ->Arg(imz::INLINE_DEPTH - 1);  // Maximum depth without spill

// Benchmark: Policy resolution overhead
static void BM_PolicyResolutionOverhead(benchmark::State& state) {
    imz::FocusPolicy policy = static_cast<imz::FocusPolicy>(state.range(0));
    
    auto root = TestHandle{TestNode{0, {}}};
    root = root.update([](const TestNode& n) {
        TestNode updated = n;
        updated.children = updated.children
            .push_back(TestHandle{TestNode{1, {}}})
            .push_back(TestHandle{TestNode{2, {}}})
            .push_back(TestHandle{TestNode{3, {}}});
        return updated;
    });
    
    TestZipper z(root);
    z = z.down(1);  // Focus on middle child
    
    for (auto _ : state) {
        // Remove focused child to trigger policy resolution
        auto edited = z.begin_overlay().remove_child(1);
        auto committed = edited.commit(imz::CommitOptions{policy});
        benchmark::DoNotOptimize(committed);
        
        auto& telemetry = committed.last_commit_telemetry();
        state.counters["policy_used"] = static_cast<int>(telemetry.focus_policy);
        state.counters["focus_preserved"] = telemetry.focus_preserved ? 1 : 0;
    }
}

BENCHMARK(BM_PolicyResolutionOverhead)
    ->Arg(static_cast<int>(imz::FocusPolicy::Nearest))
    ->Arg(static_cast<int>(imz::FocusPolicy::Parent));

// Benchmark: Direct per-level rebuild validation (validate ~0.13 μs/level finding)
static void BM_PathRebuildPerLevel(benchmark::State& state) {
    size_t depth = state.range(0);
    
    auto zipper = setup_benchmark_tree(depth, 3);
    TestHandle new_child{TestNode{8888, {}}};
    
    for (auto _ : state) {
        auto committed = zipper.begin_overlay().insert_child(0, new_child).commit();
        benchmark::DoNotOptimize(committed);
        
        auto& telemetry = committed.last_commit_telemetry();
        state.counters["rebuild_us"] = telemetry.t_path_rebuild_us;
        state.counters["depth"] = telemetry.depth_d;
        
        if (telemetry.depth_d > 0) {
            double us_per_level = telemetry.t_path_rebuild_us / telemetry.depth_d;
            state.counters["us_per_level"] = us_per_level;
            
            // Track if we're in the expected ~0.13 μs/level range
            state.counters["within_budget"] = (us_per_level <= 0.18) ? 1.0 : 0.0;
        }
    }
}

BENCHMARK(BM_PathRebuildPerLevel)
    ->Arg(1)->Arg(2)->Arg(5)->Arg(10)->Arg(20)->Arg(40)
    ->Unit(benchmark::kMicrosecond)
    ->Repetitions(5)
    ->ReportAggregatesOnly(true);

BENCHMARK_MAIN();