/**
 * Sprint 3B: Snapshot Performance Benchmarks
 * 
 * Validates snapshot performance and measures:
 * - snapshot() operation latency across different tree sizes
 * - restore() operation performance  
 * - Ring buffer performance under pressure
 * - Differential storage efficiency
 * - Memory overhead of snapshot metadata
 * 
 * Performance Gates (Sprint 3B):
 * - snapshot() operation: < 100μs for trees with <1000 nodes
 * - restore() operation: < 50μs per restore
 * - Ring buffer management: < 10μs overhead per eviction
 * - Differential storage: <10% memory overhead vs full snapshots
 */

#include "zipper/zipper.hpp"
#include <benchmark/benchmark.h>
#include <chrono>

using namespace imz;

// Test memory policy for consistency
using TestMemoryPolicy = HotPathMP;

struct TestNode {
    int value;
    std::string label;
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    TestNode(int v = 0, std::string l = "") : value(v), label(std::move(l)) {}
    
    bool operator==(const TestNode& other) const {
        return value == other.value && label == other.label && children == other.children;
    }
};

// Helper to create test zipper with n children
Zipper<TestNode> create_snapshot_test_zipper(size_t n_children) {
    TestNode root_node(0, "benchmark_root");
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    if (n_children > 0) {
        zipper.begin_overlay();
        for (size_t i = 0; i < n_children; ++i) {
            TestNode child_node(static_cast<int>(i), "child_" + std::to_string(i));
            auto child_handle = immer::box<TestNode, TestMemoryPolicy>(child_node);
            zipper.append_child(child_handle);
        }
        zipper.commit();
    }
    
    return zipper;
}

// Benchmark snapshot creation performance across tree sizes
static void BM_SnapshotCreation(benchmark::State& state) {
    size_t tree_size = state.range(0);
    auto zipper = create_snapshot_test_zipper(tree_size);
    
    int snapshot_counter = 0;
    for (auto _ : state) {
        // Make small change to trigger differential computation
        zipper.begin_overlay();
        TestNode mod_child(1000 + snapshot_counter, "snapshot_mod_" + std::to_string(snapshot_counter));
        auto mod_handle = immer::box<TestNode, TestMemoryPolicy>(mod_child);
        zipper.append_child(mod_handle);
        zipper.commit();
        
        uint64_t snap_id = zipper.snapshot();
        benchmark::DoNotOptimize(snap_id);
        ++snapshot_counter;
    }
    
    state.counters["tree_size"] = tree_size;
    state.counters["snapshots_created"] = snapshot_counter;
}

// Benchmark restore performance
static void BM_SnapshotRestore(benchmark::State& state) {
    size_t num_snapshots = state.range(0);
    auto zipper = create_snapshot_test_zipper(20); // Medium tree for restore test
    
    // Pre-create snapshots
    std::vector<uint64_t> snapshot_ids;
    for (size_t i = 0; i < num_snapshots; ++i) {
        zipper.begin_overlay();
        TestNode restore_child(2000 + static_cast<int>(i), "restore_" + std::to_string(i));
        auto restore_handle = immer::box<TestNode, TestMemoryPolicy>(restore_child);
        zipper.append_child(restore_handle);
        zipper.commit();
        
        snapshot_ids.push_back(zipper.snapshot());
    }
    
    size_t snapshot_idx = 0;
    for (auto _ : state) {
        auto restore_zipper = zipper;
        bool success = restore_zipper.restore(snapshot_ids[snapshot_idx % snapshot_ids.size()]);
        benchmark::DoNotOptimize(success);
        ++snapshot_idx;
    }
    
    state.counters["num_snapshots"] = num_snapshots;
}

// Benchmark ring buffer eviction performance
static void BM_RingBufferEviction(benchmark::State& state) {
    size_t snapshots_to_create = state.range(0); // Should exceed ring buffer size
    
    for (auto _ : state) {
        auto zipper = create_snapshot_test_zipper(10);
        
        // Force ring buffer evictions
        for (size_t i = 0; i < snapshots_to_create; ++i) {
            zipper.begin_overlay();
            TestNode evict_child(3000 + static_cast<int>(i), "evict_" + std::to_string(i));
            auto evict_handle = immer::box<TestNode, TestMemoryPolicy>(evict_child);
            zipper.append_child(evict_handle);
            zipper.commit();
            
            zipper.snapshot(); // This will trigger evictions
        }
        
        benchmark::DoNotOptimize(zipper.snapshot_count());
    }
    
    state.counters["snapshots_created"] = snapshots_to_create;
}

// Benchmark differential storage efficiency
static void BM_DifferentialStorage(benchmark::State& state) {
    size_t tree_size = state.range(0);
    auto zipper = create_snapshot_test_zipper(tree_size);
    
    // Take baseline snapshot
    uint64_t baseline = zipper.snapshot();
    
    for (auto _ : state) {
        // Make small change (should be efficient with differential storage)
        zipper.begin_overlay();
        TestNode diff_child(4000, "differential_change");
        auto diff_handle = immer::box<TestNode, TestMemoryPolicy>(diff_child);
        zipper.insert_child(tree_size / 2, diff_handle); // Insert in middle
        zipper.commit();
        
        uint64_t diff_snap = zipper.snapshot();
        benchmark::DoNotOptimize(diff_snap);
        
        // Restore baseline for next iteration
        zipper.restore(baseline);
    }
    
    state.counters["tree_size"] = tree_size;
}

// Benchmark snapshot metadata operations
static void BM_SnapshotMetadata(benchmark::State& state) {
    size_t num_snapshots = state.range(0);
    auto zipper = create_snapshot_test_zipper(5);
    
    // Pre-create snapshots
    std::vector<uint64_t> meta_snaps;
    for (size_t i = 0; i < num_snapshots; ++i) {
        zipper.begin_overlay();
        TestNode meta_child(5000 + static_cast<int>(i), "meta_" + std::to_string(i));
        auto meta_handle = immer::box<TestNode, TestMemoryPolicy>(meta_child);
        zipper.append_child(meta_handle);
        zipper.commit();
        
        meta_snaps.push_back(zipper.snapshot());
    }
    
    for (auto _ : state) {
        // Access metadata operations
        benchmark::DoNotOptimize(zipper.snapshot_count());
        benchmark::DoNotOptimize(zipper.oldest_snapshot_id());
        benchmark::DoNotOptimize(zipper.newest_snapshot_id());
    }
    
    state.counters["num_snapshots"] = num_snapshots;
}

// Benchmark integrated branching + snapshots
static void BM_BranchingSnapshotIntegration(benchmark::State& state) {
    size_t operations = state.range(0);
    
    for (auto _ : state) {
        TestNode root_node(6000, "integration_root");
        auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
        Zipper<TestNode> zipper(root_handle);
        
        for (size_t i = 0; i < operations; ++i) {
            // Alternate between branching and snapshotting
            if (i % 2 == 0) {
                zipper = zipper.branch("branch_" + std::to_string(i));
            } else {
                zipper.begin_overlay();
                TestNode int_child(7000 + static_cast<int>(i), "int_" + std::to_string(i));
                auto int_handle = immer::box<TestNode, TestMemoryPolicy>(int_child);
                zipper.append_child(int_handle);
                zipper.commit();
                zipper.snapshot();
            }
        }
        
        benchmark::DoNotOptimize(zipper.branch_count());
        benchmark::DoNotOptimize(zipper.snapshot_count());
    }
    
    state.counters["operations"] = operations;
}

// Register benchmarks with different scales
BENCHMARK(BM_SnapshotCreation)->Args({10})->Args({100})->Args({500})->Args({1000});
BENCHMARK(BM_SnapshotRestore)->Args({5})->Args({10})->Args({20})->Args({50});
BENCHMARK(BM_RingBufferEviction)->Args({50})->Args({100})->Args({150})->Args({200});
BENCHMARK(BM_DifferentialStorage)->Args({10})->Args({50})->Args({100})->Args({200});
BENCHMARK(BM_SnapshotMetadata)->Args({10})->Args({25})->Args({50})->Args({100});
BENCHMARK(BM_BranchingSnapshotIntegration)->Args({10})->Args({20})->Args({50});

BENCHMARK_MAIN();