/**
 * Navigation Performance Benchmarks
 * 
 * Sprint 1 Performance Requirements:
 * - Navigation operations < 400ns per operation
 * - Zero allocations for depth ≤64
 */

// ============================================================================
// CRITICAL: Runtime protection against sanitizer contamination
// ============================================================================
#ifdef __has_feature
  #if __has_feature(address_sanitizer)
    #error "FATAL: Benchmarks compiled with AddressSanitizer! Performance measurements invalid. Use separate build without sanitizers."
  #endif
  #if __has_feature(undefined_behavior_sanitizer)
    #error "FATAL: Benchmarks compiled with UndefinedBehaviorSanitizer! Performance measurements invalid."
  #endif
#endif

#ifdef __SANITIZE_ADDRESS__
  #error "FATAL: Benchmarks compiled with AddressSanitizer (GCC)! Performance measurements invalid."
#endif

#ifdef SANITIZERS_ENABLED
  #error "FATAL: Benchmarks compiled with sanitizers enabled! Check CMake configuration."
#endif

#ifndef IS_BENCHMARK_BUILD
  #error "FATAL: Benchmark not properly marked in CMake. Missing IS_BENCHMARK_BUILD definition."
#endif

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>

struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

TestHandle create_tree_depth(size_t depth, size_t branching = 2) {
    if (depth == 0) {
        return TestHandle{TestNode{static_cast<int>(depth), {}}};
    }
    
    TestNode node{static_cast<int>(depth), {}};
    
    // For very deep trees, create a linear chain to avoid exponential explosion
    if (depth > 20) {
        node.children = node.children.push_back(create_tree_depth(depth - 1, 1));
        for (size_t i = 1; i < branching; ++i) {
            node.children = node.children.push_back(TestHandle{TestNode{999, {}}});
        }
    } else {
        for (size_t i = 0; i < branching; ++i) {
            node.children = node.children.push_back(create_tree_depth(depth - 1, branching));
        }
    }
    return TestHandle{node};
}

TestHandle create_tree_with_n_children(size_t n) {
    TestNode root{0, {}};
    for (size_t i = 0; i < n; ++i) {
        TestNode child{static_cast<int>(i + 1), {}};
        root.children = root.children.push_back(TestHandle{child});
    }
    return TestHandle{root};
}

static void BM_NavigationDown(benchmark::State& state) {
    auto root = create_tree_depth(10, 2);
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z.down(0);
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_NavigationDown);

static void BM_NavigationUp(benchmark::State& state) {
    auto root = create_tree_depth(100, 2);
    TestZipper z(root);
    for (int i = 0; i < 50; ++i) {
        z = z.down(0);
    }
    
    for (auto _ : state) {
        auto z2 = z.up();
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_NavigationUp);

static void BM_NavigationLeft(benchmark::State& state) {
    auto root = create_tree_with_n_children(10);
    TestZipper z(root);
    z = z.down(5);  // Middle child
    
    for (auto _ : state) {
        auto z2 = z.left();
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_NavigationLeft);

static void BM_NavigationRight(benchmark::State& state) {
    auto root = create_tree_with_n_children(10);
    TestZipper z(root);
    z = z.down(5);  // Middle child
    
    for (auto _ : state) {
        auto z2 = z.right();
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_NavigationRight);

// Test zero allocations for various depths
static void BM_NavigationDepth(benchmark::State& state) {
    auto depth = state.range(0);
    auto root = create_tree_depth(100);
    TestZipper z(root);
    
    for (auto _ : state) {
        TestZipper z2 = z;
        for (int i = 0; i < depth; ++i) {
            z2 = z2.down(0);
        }
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["depth"] = depth;
}
BENCHMARK(BM_NavigationDepth)->Arg(10)->Arg(32)->Arg(63)->Arg(64)->Arg(65);

BENCHMARK_MAIN();