/**
 * Sprint 3A: Branching Performance Benchmarks
 * 
 * Validates O(1) branch creation performance and measures:
 * - branch() operation latency across different tree sizes
 * - checkout() operation performance
 * - Memory overhead of branch metadata
 * - Structural sharing efficiency
 * 
 * Performance Gates (Sprint 3A):
 * - branch() operation: < 10μs per branch (O(1) requirement)
 * - checkout() operation: < 5μs per checkout
 * - Memory overhead: < 100 bytes per branch metadata
 */

#include "zipper/zipper.hpp"
#include <benchmark/benchmark.h>
#include <chrono>

using namespace imz;

// Test memory policy for consistency
using TestMemoryPolicy = HotPathMP;

struct TestNode {
    int value;
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    TestNode(int v = 0) : value(v) {}
};

// Helper to create test zipper with n children
Zipper<TestNode> create_test_zipper(size_t n_children) {
    TestNode root_node(0);
    auto root_handle = immer::box<TestNode, TestMemoryPolicy>(root_node);
    Zipper<TestNode> zipper(root_handle);
    
    if (n_children > 0) {
        zipper.begin_overlay();
        for (size_t i = 0; i < n_children; ++i) {
            TestNode child_node(static_cast<int>(i));
            auto child_handle = immer::box<TestNode, TestMemoryPolicy>(child_node);
            zipper.append_child(child_handle);
        }
        zipper.commit();
    }
    
    return zipper;
}

// Benchmark branch creation performance (should be O(1))
static void BM_BranchCreation(benchmark::State& state) {
    size_t tree_size = state.range(0);
    auto zipper = create_test_zipper(tree_size);
    
    int branch_counter = 0;
    for (auto _ : state) {
        auto branch = zipper.branch("branch_" + std::to_string(branch_counter++));
        benchmark::DoNotOptimize(branch);
    }
    
    state.counters["tree_size"] = tree_size;
    state.counters["branches_created"] = branch_counter;
}

// Benchmark checkout performance
static void BM_BranchCheckout(benchmark::State& state) {
    size_t num_branches = state.range(0);
    auto zipper = create_test_zipper(10); // Small tree for focus on checkout
    
    // Pre-create branches
    std::vector<std::string> branch_names;
    for (size_t i = 0; i < num_branches; ++i) {
        std::string name = "branch_" + std::to_string(i);
        branch_names.push_back(name);
        zipper = zipper.branch(name);
    }
    
    size_t branch_idx = 0;
    for (auto _ : state) {
        auto checkout_zipper = zipper;
        bool success = checkout_zipper.checkout(branch_names[branch_idx % num_branches]);
        benchmark::DoNotOptimize(success);
        ++branch_idx;
    }
    
    state.counters["num_branches"] = num_branches;
}

// Benchmark merge performance 
static void BM_BranchMerge(benchmark::State& state) {
    size_t tree_size = state.range(0);
    auto zipper = create_test_zipper(tree_size);
    
    // Create source branch with some modifications
    auto source = zipper.branch("source");
    source.begin_overlay();
    TestNode merge_node(999);
    auto merge_handle = immer::box<TestNode, TestMemoryPolicy>(merge_node);
    source.append_child(merge_handle);
    source.commit();
    
    for (auto _ : state) {
        auto merged = zipper.merge("source");
        benchmark::DoNotOptimize(merged);
    }
    
    state.counters["tree_size"] = tree_size;
}

// Benchmark branch metadata overhead
static void BM_BranchMetadata(benchmark::State& state) {
    size_t num_branches = state.range(0);
    auto zipper = create_test_zipper(5); // Small tree
    
    for (auto _ : state) {
        auto multi_branch = zipper;
        for (size_t i = 0; i < num_branches; ++i) {
            multi_branch = multi_branch.branch("meta_branch_" + std::to_string(i));
        }
        
        // Access metadata to ensure it's computed
        benchmark::DoNotOptimize(multi_branch.branch_count());
        benchmark::DoNotOptimize(multi_branch.current_branch());
    }
    
    state.counters["num_branches"] = num_branches;
}

// Benchmark structural sharing efficiency
static void BM_StructuralSharing(benchmark::State& state) {
    size_t num_branches = state.range(0);
    auto zipper = create_test_zipper(100); // Larger tree for sharing test
    
    for (auto _ : state) {
        std::vector<Zipper<TestNode>> branches;
        branches.reserve(num_branches);
        
        for (size_t i = 0; i < num_branches; ++i) {
            branches.push_back(zipper.branch("sharing_" + std::to_string(i)));
        }
        
        benchmark::DoNotOptimize(branches);
    }
    
    state.counters["num_branches"] = num_branches;
}

// Register benchmarks with different scales
BENCHMARK(BM_BranchCreation)->Args({10})->Args({100})->Args({1000})->Args({10000});
BENCHMARK(BM_BranchCheckout)->Args({2})->Args({5})->Args({10})->Args({20});
BENCHMARK(BM_BranchMerge)->Args({10})->Args({100})->Args({1000});
BENCHMARK(BM_BranchMetadata)->Args({5})->Args({10})->Args({20})->Args({50});
BENCHMARK(BM_StructuralSharing)->Args({2})->Args({5})->Args({10})->Args({20});

BENCHMARK_MAIN();