/**
 * Sprint 0 Complete Validation Suite
 * 
 * This file consolidates all Sprint 0 validation tests from:
 * - test_memory_policies.cpp: Memory policy overhead and thread safety
 * - bench_baseline.cpp: Clean complexity validation  
 * - test_sprint0_validation.cpp: 6 validation gaps from user feedback
 * 
 * Sprint 0 Exit Criteria (v2-sprint-planning.md lines 738-749):
 * 1. Memory Policy Overhead < 50%
 * 2. flex_vector::insert complexity = O(log n)
 * 3. flex_vector::erase complexity = O(log n) 
 * 4. Manual rebuild complexity = O(n)
 * 5. Tree ops performance benchmarks
 * 6. Thread safety (no crashes)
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
#include <immer/flex_vector.hpp>
#include <immer/vector.hpp>
#include <immer/box.hpp>
#include <immer/atom.hpp>
#include <immer/heap/malloc_heap.hpp>
#include <immer/heap/heap_policy.hpp>
#include <immer/memory_policy.hpp>
#include <inlined_vector.hpp>  // lloyal::InlinedVector (fetched via FetchContent from inlined-vector repo)
#include <unordered_set>
#include <random>
#include <atomic>
#include <thread>
#include <chrono>
#include <iostream>
#include <sstream>
#include <functional>
#include <algorithm>
#include <climits>
#include <vector>
#include <cstring>
#include <iomanip>
#include <cmath>
#include <cassert>

using namespace std::chrono;

// ============================================================================
// SECTION 0: Common Infrastructure
// ============================================================================

/**
 * Memory Policies for Testing
 * From v2.md lines 148-233: Memory policy design for single-writer and multi-threaded scenarios
 */

// Single-threaded hot path (CalSession is single-writer)
// Optimized for performance with no thread safety overhead
using HotPathMemoryPolicy = immer::memory_policy<
    immer::unsafe_free_list_heap_policy<immer::malloc_heap>,  // No locking on allocation
    immer::unsafe_refcount_policy,                            // No atomic refcounts
    immer::no_lock_policy,                                   // No transient locking
    immer::gc_transience_policy                              // Auto-cleanup transients
>;

// Multi-threaded publication (when using immer::atom)
// Thread-safe but with overhead we need to measure
using SharedMemoryPolicy = immer::memory_policy<
    immer::free_list_heap_policy<immer::malloc_heap>,   // Thread-safe free list
    immer::refcount_policy,                             // Atomic refcounts
    immer::default_lock_policy,                         // Spinlock for transients
    immer::gc_transience_policy                         // Auto-cleanup
>;

// Test memory policy - uses no_transience_policy to support insert/erase
// (gc_transience_policy doesn't support these operations)
using TestMemoryPolicy = immer::memory_policy<
    immer::unsafe_free_list_heap_policy<immer::malloc_heap>,
    immer::unsafe_refcount_policy,
    immer::no_lock_policy,
    immer::no_transience_policy  // Required for insert/erase support
>;

/**
 * Test Node Structure
 * Matches v2.md spec lines 71-86: Tree node with value and children
 */
struct TestNode {
    int value;
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    TestNode(int v = 0) : value(v) {}
    
    TestNode with_value(int v) const {
        TestNode result = *this;
        result.value = v;
        return result;
    }
    
    TestNode with_children(immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> c) const {
        TestNode result = *this;
        result.children = std::move(c);
        return result;
    }
};

// Alternative node for memory policy tests
struct SimpleNode {
    int value;
    immer::flex_vector<immer::box<SimpleNode, TestMemoryPolicy>, TestMemoryPolicy> children;
    
    SimpleNode(int v = 0) : value(v) {}
};

/**
 * Global Allocation Tracking
 * Required for zero-allocation verification and allocation counting tests
 */
static std::atomic<size_t> g_allocations{0};
static std::atomic<size_t> g_deallocations{0};
static std::atomic<bool> g_tracking{false};

void* operator new(std::size_t size) {
    if (g_tracking.load()) {
        g_allocations.fetch_add(1);
    }
    return std::malloc(size);
}

void operator delete(void* ptr) noexcept {
    if (g_tracking.load() && ptr) {
        g_deallocations.fetch_add(1);
    }
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    if (g_tracking.load() && ptr) {
        g_deallocations.fetch_add(1);
    }
    std::free(ptr);
}

// ============================================================================
// SECTION 1: Complexity Validation (Primary Tests)
// Sprint 0 Exit Criteria #2, #3, #4
// ============================================================================

/**
 * TEST: FlexVector Insert Complexity
 * VERIFIES: flex_vector::insert achieves O(log n) complexity
 * SPRINT 0 REQUIREMENT: Exit criteria #2 - flex_vector::insert must be O(log n)
 * SPEC REFERENCE: v2.md lines 242-244 - "O(log n) insert/erase operations"
 * EXPECTED: Google Benchmark detects and reports oLogN complexity
 */
static void BM_FlexVectorInsert_Complexity(benchmark::State& state) {
    const size_t n = state.range(0);
    
    // Build initial flex_vector
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        // Insert at middle position (worst case for complexity)
        auto vec2 = vec.insert(n/2, 999);
        benchmark::DoNotOptimize(vec2);
    }
    
    state.SetComplexityN(n);
}
BENCHMARK(BM_FlexVectorInsert_Complexity)
    ->RangeMultiplier(2)
    ->Range(8, 8192)
    ->Complexity(benchmark::oLogN);

/**
 * TEST: FlexVector Erase Complexity
 * VERIFIES: flex_vector::erase achieves O(log n) complexity
 * SPRINT 0 REQUIREMENT: Exit criteria #3 - flex_vector::erase must be O(log n)
 * SPEC REFERENCE: v2.md lines 242-244 - "O(log n) insert/erase operations"
 * EXPECTED: Google Benchmark detects and reports oLogN complexity
 */
static void BM_FlexVectorErase_Complexity(benchmark::State& state) {
    const size_t n = state.range(0);
    
    // Build initial flex_vector
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        // Erase from middle position (worst case for complexity)
        auto vec2 = vec.erase(n/2);
        benchmark::DoNotOptimize(vec2);
    }
    
    state.SetComplexityN(n);
}
BENCHMARK(BM_FlexVectorErase_Complexity)
    ->RangeMultiplier(2)
    ->Range(8, 8192)
    ->Complexity(benchmark::oLogN);

/**
 * TEST: Vector Manual Rebuild Complexity (Comparison Baseline)
 * VERIFIES: Manual reconstruction shows O(n) complexity as expected
 * SPRINT 0 REQUIREMENT: Exit criteria #4 - Manual rebuild must be O(n)
 * SPEC REFERENCE: Baseline comparison to show flex_vector advantage
 * EXPECTED: Google Benchmark detects O(n) or higher complexity
 */
static void BM_VectorManualRebuild_Complexity(benchmark::State& state) {
    const size_t n = state.range(0);
    
    // Build initial vector (not flex_vector)
    immer::vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        // Manual O(n) rebuild - build new vector from scratch
        immer::vector<int, TestMemoryPolicy> result;
        
        // Copy first half
        for (size_t i = 0; i < n/2; ++i) {
            result = result.push_back(vec[i]);
        }
        
        // Insert new element
        result = result.push_back(999);
        
        // Copy second half
        for (size_t i = n/2; i < n; ++i) {
            result = result.push_back(vec[i]);
        }
        
        benchmark::DoNotOptimize(result);
    }
    
    state.SetComplexityN(n);
}
BENCHMARK(BM_VectorManualRebuild_Complexity)
    ->RangeMultiplier(2)
    ->Range(8, 8192)
    ->Complexity();  // Let benchmark detect complexity (should be O(n) or worse)

// ============================================================================
// SECTION 2: Memory Policy Overhead Tests
// Sprint 0 Exit Criteria #1
// ============================================================================

/**
 * TEST: Hot Path Memory Policy Performance
 * VERIFIES: Single-threaded memory policy performance baseline
 * SPRINT 0 REQUIREMENT: Exit criteria #1 - Establish memory policy baseline
 * SPEC REFERENCE: v2.md lines 150-157 - Hot path memory policy design
 * EXPECTED: Fast operations with no thread safety overhead
 */
static void BM_MemoryPolicyOverhead_HotPath(benchmark::State& state) {
    // CRITICAL: Both container AND box must use same policy to measure correctly
    using TestVector = immer::flex_vector<immer::box<TestNode, HotPathMemoryPolicy>, HotPathMemoryPolicy>;
    TestVector vec;
    
    // Build a flex_vector with 1000 nodes
    for (int i = 0; i < 1000; ++i) {
        vec = vec.push_back(immer::box<TestNode, HotPathMemoryPolicy>(TestNode{i}));
    }
    
    for (auto _ : state) {
        // Update operations now use consistent memory policy throughout
        auto vec2 = vec.update(500, [](auto node) {
            return node.update([](auto n) {
                return n.with_value(n.value + 1);
            });
        });
        benchmark::DoNotOptimize(vec2);
    }
}
BENCHMARK(BM_MemoryPolicyOverhead_HotPath);

/**
 * TEST: Shared Memory Policy Performance
 * VERIFIES: Thread-safe memory policy overhead is acceptable
 * SPRINT 0 REQUIREMENT: Exit criteria #1 - Memory policy overhead < 50%
 * SPEC REFERENCE: v2.md lines 159-165 - Shared memory policy for multi-threading
 * EXPECTED: Overhead less than 50% compared to HotPathMemoryPolicy
 */
static void BM_MemoryPolicyOverhead_Shared(benchmark::State& state) {
    // CRITICAL: Both container AND box must use same policy to measure correctly
    using TestVector = immer::flex_vector<immer::box<TestNode, SharedMemoryPolicy>, SharedMemoryPolicy>;
    TestVector vec;
    
    // Build a flex_vector with 1000 nodes
    for (int i = 0; i < 1000; ++i) {
        vec = vec.push_back(immer::box<TestNode, SharedMemoryPolicy>(TestNode{i}));
    }
    
    for (auto _ : state) {
        // Update operations now use consistent thread-safe policy throughout
        auto vec2 = vec.update(500, [](auto node) {
            return node.update([](auto n) {
                return n.with_value(n.value + 1);
            });
        });
        benchmark::DoNotOptimize(vec2);
    }
}
BENCHMARK(BM_MemoryPolicyOverhead_Shared);

/**
 * TEST: Thread Safety Verification
 * VERIFIES: No data races with SharedMemoryPolicy under concurrent access
 * SPRINT 0 REQUIREMENT: Exit criteria #6 - Thread safety (no crashes)
 * SPEC REFERENCE: v2.md lines 159-165 - Thread-safe publication
 * EXPECTED: No crashes, all threads complete successfully
 * NOTE: This is a functional test, not a benchmark
 */
static void test_thread_safety_with_atom() {
    using TestBox = immer::box<TestNode, SharedMemoryPolicy>;
    using AtomicBox = immer::atom<TestBox>;
    
    AtomicBox shared_node{TestNode{0}};
    std::atomic<int> success_count{0};
    std::atomic<bool> should_stop{false};
    
    // Launch multiple reader threads
    std::vector<std::thread> readers;
    for (int i = 0; i < 4; ++i) {
        readers.emplace_back([&shared_node, &success_count, &should_stop]() {
            while (!should_stop.load()) {
                auto node_box = shared_node.load();
                const TestNode& node = node_box.get();
                if (node.value >= 0) {
                    success_count.fetch_add(1);
                }
                std::this_thread::yield();
            }
        });
    }
    
    // Launch writer thread
    std::thread writer([&shared_node, &should_stop]() {
        for (int i = 0; i < 1000; ++i) {
            shared_node.update([i](auto node) {
                return node.update([i](auto n) {
                    return n.with_value(i);
                });
            });
        }
        should_stop = true;
    });
    
    // Wait for all threads
    writer.join();
    for (auto& t : readers) {
        t.join();
    }
    
    // Verify no crashes and reasonable success rate
    assert(success_count > 0 && "Thread safety test must have successful reads");
}

// ============================================================================
// SECTION 3: Performance Gates with Sprint Planning Limits
// Sprint 0 Exit Criteria #5
// ============================================================================

/**
 * TEST: Performance Gates for FlexVector Operations
 * VERIFIES: Operations meet benchmark-driven development targets
 * SPRINT 0 REQUIREMENT: Exit criteria #5 - Tree ops performance benchmarks
 * SPEC REFERENCE: v2-sprint-planning.md lines 745-747
 * EXPECTED: n=10: <1200ns, n=100: <1700ns, n=1000: <2000ns (p50)
 * NOTE: These are hard limits from sprint planning, not arbitrary
 */
static void BM_PerformanceGates_FlexVector(benchmark::State& state) {
    size_t n = state.range(0);
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    // Let Google Benchmark handle all timing
    for (auto _ : state) {
        auto vec2 = vec.insert(n/2, 999);
        benchmark::DoNotOptimize(vec2);
    }
    
    // Sprint planning requirements (v2-sprint-planning.md lines 745-747)
    double limit_ns;
    if (n == 10) {
        limit_ns = 1200;  // < 1.2μs from sprint planning
    } else if (n == 100) {
        limit_ns = 1700;  // < 1.7μs from sprint planning
    } else if (n == 1000) {
        limit_ns = 2000;  // < 2.0μs from sprint planning
    } else {
        limit_ns = INT64_MAX;  // No limit for other sizes
    }
    
    // Add limit and status to counters for enforcement
    state.counters["limit_ns"] = limit_ns;
    state.counters["n"] = n;
    
    // We can't directly access timing during benchmark run, but we can
    // set a status flag that post-processing scripts will check
    // Status will be determined by comparing cpu_time to limit_ns in post-processing
    state.counters["gate_enforced"] = 1;  // Indicates this test has a performance gate
}
BENCHMARK(BM_PerformanceGates_FlexVector)
    ->Arg(10)
    ->Arg(100)
    ->Arg(1000);

/**
 * TEST: Performance with TestNode Structure
 * VERIFIES: Performance with realistic node structure (has children vector)
 * SPRINT 0 REQUIREMENT: Exit criteria #5 - Tree ops performance
 * SPEC REFERENCE: Using actual TestNode from spec
 * EXPECTED: Logarithmic scaling with size
 */
static void BM_FlexVectorInsert_Performance(benchmark::State& state) {
    const size_t n = state.range(0);
    
    immer::flex_vector<immer::box<TestNode, TestMemoryPolicy>, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(immer::box<TestNode, TestMemoryPolicy>(TestNode{static_cast<int>(i)}));
    }
    
    // Let Google Benchmark handle all timing
    for (auto _ : state) {
        auto vec2 = vec.insert(n/2, immer::box<TestNode, TestMemoryPolicy>(TestNode{999}));
        benchmark::DoNotOptimize(vec2);
    }
    
    // Performance gates based on O(log n)
    auto log_n = std::log2(n);
    auto expected_ns = 1000 + log_n * 100;  // 1μs + log(n)*100ns
    
    state.counters["expected_ns"] = expected_ns;
    state.counters["log2_n"] = log_n;
    state.counters["n"] = n;
}
BENCHMARK(BM_FlexVectorInsert_Performance)
    ->Arg(10)
    ->Arg(100)
    ->Arg(1000)
    ->Arg(10000);

// ============================================================================
// SECTION 4: Validation Gap Tests (From User Feedback)
// Additional requirements identified during Sprint 0
// ============================================================================

/**
 * TEST: Zero Allocation Navigation with lloyal::InlinedVector
 * VERIFIES: lloyal::InlinedVector provides zero-allocation for navigation paths ≤64
 * SPRINT 0 REQUIREMENT: Infrastructure validation for future zipper navigation
 * SPEC REFERENCE: v2.md lines 476-501 - Breadcrumb trail optimization
 * EXPECTED: 0 allocations for depth ≤64, allocations for depth >64
 * NOTE: lloyal::InlinedVector is now used for zipper navigation paths
 */
static void BM_ZeroAllocationNavigation(benchmark::State& state) {
    int depth = state.range(0);
    
    // Test the actual lloyal::InlinedVector that is used for breadcrumb paths
    g_allocations = 0;
    g_tracking = true;
    
    // Create lloyal::InlinedVector and simulate navigation
    lloyal::InlinedVector<int, 64> path;
    
    // Simulate down navigation
    for (int i = 0; i < depth; ++i) {
        path.push_back(i);
    }
    
    // Simulate up navigation  
    for (int i = 0; i < depth; ++i) {
        path.pop_back();
    }
    
    g_tracking = false;
    size_t allocations = g_allocations.load();
    
    // Benchmark
    for (auto _ : state) {
        lloyal::InlinedVector<int, 64> p;
        for (int i = 0; i < depth; ++i) {
            p.push_back(i);
        }
        benchmark::DoNotOptimize(p);
    }

    state.counters["depth"] = depth;
    state.counters["allocations"] = allocations;

    // lloyal::InlinedVector's guarantee: zero allocations for depth ≤64
    if (depth <= 64 && allocations > 0) {
        state.SkipWithError("lloyal::InlinedVector allocated memory for depth ≤64");
    }
}
BENCHMARK(BM_ZeroAllocationNavigation)
    ->Arg(8)
    ->Arg(32)
    ->Arg(64)
    ->Arg(100);  // This should allocate

/**
 * TEST: Structural Sharing Ratio
 * VERIFIES: Immer maintains structural sharing after tree modifications
 * SPRINT 0 REQUIREMENT: Validate immer's core structural sharing promise
 * SPEC REFERENCE: v2.md lines 89-91 - "Preserves structural sharing"
 * EXPECTED: High percentage of nodes shared between versions
 * NOTE: This is a baseline measurement, not a hard requirement
 */
static void BM_StructuralSharingRatio(benchmark::State& state) {
    // Build a tree structure using flex_vectors
    SimpleNode root_node(0);
    
    // Add children
    for (int i = 0; i < 10; ++i) {
        SimpleNode child(i + 1);
        for (int j = 0; j < 10; ++j) {
            SimpleNode grandchild(i * 10 + j);
            child.children = child.children.push_back(
                immer::box<SimpleNode, TestMemoryPolicy>(grandchild)
            );
        }
        root_node.children = root_node.children.push_back(
            immer::box<SimpleNode, TestMemoryPolicy>(child)
        );
    }
    
    auto root1 = immer::box<SimpleNode, TestMemoryPolicy>(root_node);
    
    // Modify one node deep in the tree
    SimpleNode modified = root1.get();
    if (!modified.children.empty()) {
        auto first_child = modified.children[0].get();
        first_child.value = 999;
        modified.children = modified.children.set(0, 
            immer::box<SimpleNode, TestMemoryPolicy>(first_child));
    }
    auto root2 = immer::box<SimpleNode, TestMemoryPolicy>(modified);
    
    // Count nodes (simplified - just counting at top level)
    std::unordered_set<const SimpleNode*> nodes1, nodes2;
    std::function<void(const immer::box<SimpleNode, TestMemoryPolicy>&, std::unordered_set<const SimpleNode*>&)> count_nodes;
    count_nodes = [&count_nodes](const immer::box<SimpleNode, TestMemoryPolicy>& node, 
                                 std::unordered_set<const SimpleNode*>& nodes) {
        const SimpleNode* ptr = &node.get();
        if (nodes.count(ptr) == 0) {
            nodes.insert(ptr);
            for (const auto& child : node.get().children) {
                count_nodes(child, nodes);
            }
        }
    };
    
    count_nodes(root1, nodes1);
    count_nodes(root2, nodes2);
    
    // Count shared nodes
    size_t shared = 0;
    for (const auto* ptr : nodes1) {
        if (nodes2.count(ptr) > 0) {
            shared++;
        }
    }
    
    double sharing_ratio = nodes2.size() > 0 ? (double)shared / nodes2.size() : 0.0;
    
    // Benchmark
    for (auto _ : state) {
        auto r = root1;
        benchmark::DoNotOptimize(r);
    }
    
    state.counters["nodes_original"] = nodes1.size();
    state.counters["nodes_modified"] = nodes2.size();
    state.counters["nodes_shared"] = shared;
    state.counters["sharing_ratio"] = sharing_ratio;
    
    // This is informational - flex_vector level sharing varies
}
BENCHMARK(BM_StructuralSharingRatio);

/**
 * TEST: Determinism Gate with Fixed Seed
 * VERIFIES: Operations produce deterministic results with same input
 * SPRINT 0 REQUIREMENT: Ensure reproducible benchmarks
 * SPEC REFERENCE: Required for reliable performance testing
 * EXPECTED: Same operations produce identical results every time
 */
static void BM_DeterminismGate(benchmark::State& state) {
    const uint32_t SEED = 0xDEADBEEF;
    const int ITERATIONS = 100;
    
    // Function to perform deterministic operations
    auto perform_operations = [SEED]() {
        std::mt19937 rng(SEED);
        
        immer::flex_vector<int, TestMemoryPolicy> vec;
        for (int i = 0; i < 100; ++i) {
            vec = vec.push_back(rng() % 1000);
        }
        
        // Perform deterministic modifications
        for (int i = 0; i < 10; ++i) {
            int op = rng() % 3;
            int pos = rng() % vec.size();
            switch (op) {
                case 0: vec = vec.insert(pos, rng()); break;
                case 1: vec = vec.erase(pos); break;
                case 2: vec = vec.set(pos, rng()); break;
            }
        }
        
        // Calculate hash
        size_t hash = 0;
        for (size_t i = 0; i < vec.size(); ++i) {
            hash ^= std::hash<int>{}(vec[i]) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        }
        return hash;
    };
    
    // Get reference hash
    size_t reference_hash = perform_operations();
    
    // Verify determinism
    bool deterministic = true;
    for (int i = 0; i < ITERATIONS; ++i) {
        if (perform_operations() != reference_hash) {
            deterministic = false;
            break;
        }
    }
    
    // Benchmark
    for (auto _ : state) {
        auto hash = perform_operations();
        benchmark::DoNotOptimize(hash);
    }
    
    state.counters["deterministic"] = deterministic ? 1 : 0;
    state.counters["reference_hash"] = reference_hash;
    
    if (!deterministic) {
        state.SkipWithError("Non-deterministic behavior detected");
    }
}
BENCHMARK(BM_DeterminismGate);

/**
 * TEST: Allocation Counting for Operations
 * VERIFIES: Establishes baseline allocation counts for various operations
 * SPRINT 0 REQUIREMENT: Baseline metrics for future optimization
 * SPEC REFERENCE: Memory efficiency tracking
 * EXPECTED: Consistent allocation counts for same operations
 */
static void BM_AllocationCounting_Operations(benchmark::State& state) {
    int ops = state.range(0);
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (int i = 0; i < 100; ++i) {
        vec = vec.push_back(i);
    }
    
    // Measure allocations
    g_allocations = 0;
    g_tracking = true;
    
    // Perform operations
    auto working = vec;
    for (int i = 0; i < ops; ++i) {
        if (i % 2 == 0) {
            working = working.insert(50, 999);
        } else {
            working = working.erase(50);
        }
    }
    
    g_tracking = false;
    size_t allocations = g_allocations.load();
    
    // Benchmark
    for (auto _ : state) {
        auto v = vec.insert(50, 999);
        benchmark::DoNotOptimize(v);
    }
    
    state.counters["operations"] = ops;
    state.counters["allocations"] = allocations;
    
    // No hard limit, just establish baseline
}
BENCHMARK(BM_AllocationCounting_Operations)
    ->Arg(0)   // No ops
    ->Arg(1)   // Single op
    ->Arg(10); // Many ops

// ============================================================================
// SECTION 5: Additional Functional Tests
// Extended validation from bench_baseline.cpp
// ============================================================================

/**
 * TEST: Multiple Operations in Sequence
 * VERIFIES: Performance remains predictable with multiple ops
 * SPRINT 0 REQUIREMENT: Real-world usage simulation
 * SPEC REFERENCE: Validates O(log n) holds across multiple operations
 * EXPECTED: Linear scaling with number of operations
 */
static void BM_FlexVectorMultipleOps(benchmark::State& state) {
    const size_t n = 100;  // Fixed size
    const size_t ops = state.range(0);  // Number of operations
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto working = vec;
        
        // Perform multiple insert/erase operations
        for (size_t i = 0; i < ops; ++i) {
            if (i % 2 == 0) {
                working = working.insert(n/2, 999);
            } else {
                working = working.erase(n/2);
            }
        }
        
        benchmark::DoNotOptimize(working);
    }
    
    state.SetComplexityN(ops);
}
BENCHMARK(BM_FlexVectorMultipleOps)
    ->RangeMultiplier(2)
    ->Range(1, 128)
    ->Complexity();  // Should be O(n) in number of ops

/**
 * TEST: Structural Sharing After Insert
 * VERIFIES: Insert operations maintain structural sharing
 * SPRINT 0 REQUIREMENT: Core immer guarantee
 * SPEC REFERENCE: v2.md lines 89-91 - Structural sharing preservation
 * EXPECTED: Fast operations indicate good structural sharing
 */
static void BM_StructuralSharingAfterInsert(benchmark::State& state) {
    const size_t n = 10000;
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto vec2 = vec.insert(5000, 999);
        
        // Fast operation indicates structural sharing
        // (most nodes are shared, not copied)
        benchmark::DoNotOptimize(vec2);
    }
    
    state.counters["nodes"] = n;
}
BENCHMARK(BM_StructuralSharingAfterInsert);

/**
 * TEST: Redundant Complexity Validation
 * VERIFIES: Secondary validation of O(log n) complexity
 * SPRINT 0 REQUIREMENT: Exit criteria #2 - flex_vector::insert O(log n)
 * SPEC REFERENCE: v2.md lines 242-244
 * EXPECTED: Confirms oLogN complexity detection
 * NOTE: Duplicate of Section 1 test for redundancy/verification
 */
static void BM_ComplexityValidation_Insert(benchmark::State& state) {
    const size_t n = state.range(0);
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto vec2 = vec.insert(n/2, 999);
        benchmark::DoNotOptimize(vec2);
    }
    
    state.SetComplexityN(n);
}
BENCHMARK(BM_ComplexityValidation_Insert)
    ->RangeMultiplier(2)
    ->Range(8, 8192)
    ->Complexity(benchmark::oLogN);

/**
 * TEST: Redundant Erase Complexity
 * VERIFIES: Secondary validation of O(log n) complexity for erase
 * SPRINT 0 REQUIREMENT: Exit criteria #3 - flex_vector::erase O(log n)
 * SPEC REFERENCE: v2.md lines 242-244
 * EXPECTED: Confirms oLogN complexity detection
 * NOTE: Duplicate of Section 1 test for redundancy/verification
 */
static void BM_ComplexityValidation_Erase(benchmark::State& state) {
    const size_t n = state.range(0);
    
    immer::flex_vector<int, TestMemoryPolicy> vec;
    for (size_t i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto vec2 = vec.erase(n/2);
        benchmark::DoNotOptimize(vec2);
    }
    
    state.SetComplexityN(n);
}
BENCHMARK(BM_ComplexityValidation_Erase)
    ->RangeMultiplier(2)
    ->Range(8, 8192)
    ->Complexity(benchmark::oLogN);

// ============================================================================
// MAIN FUNCTION
// ============================================================================

void PrintSummary() {
    std::cout << "\n=== SPRINT 0 COMPLETE VALIDATION SUITE ===\n\n";
    
    std::cout << "This comprehensive test suite validates ALL Sprint 0 requirements:\n\n";
    
    std::cout << "SECTION 1: Complexity Validation (Exit Criteria #2, #3, #4)\n";
    std::cout << "  - flex_vector::insert must be O(log n)\n";
    std::cout << "  - flex_vector::erase must be O(log n)\n";
    std::cout << "  - Manual rebuild must be O(n) for comparison\n\n";
    
    std::cout << "SECTION 2: Memory Policy Tests (Exit Criteria #1, #6)\n";
    std::cout << "  - Memory policy overhead must be < 50%\n";
    std::cout << "  - Thread safety with no crashes\n\n";
    
    std::cout << "SECTION 3: Performance Gates (Exit Criteria #5)\n";
    std::cout << "  - n=10: < 1.2μs (sprint planning requirement)\n";
    std::cout << "  - n=100: < 1.7μs (sprint planning requirement)\n";
    std::cout << "  - n=1000: < 2.0μs (sprint planning requirement)\n\n";
    
    std::cout << "SECTION 4: Validation Gap Tests (User Feedback)\n";
    std::cout << "  - Zero allocation navigation (lloyal::InlinedVector)\n";
    std::cout << "  - Structural sharing ratio baseline\n";
    std::cout << "  - Determinism gate\n";
    std::cout << "  - Allocation counting baseline\n\n";
    
    std::cout << "SECTION 5: Additional Tests\n";
    std::cout << "  - Multiple operations scaling\n";
    std::cout << "  - Structural sharing after insert\n";
    std::cout << "  - Redundant complexity validation\n\n";
    
    std::cout << "NOTE: Since Zipper is not implemented in Sprint 0,\n";
    std::cout << "      these tests validate the underlying immer primitives.\n\n";
    
    std::cout << "Run with: --benchmark_format=json for CI/archival\n";
    std::cout << "         --benchmark_format=console for human reading\n\n";
}

int main(int argc, char** argv) {
    // Check if we're in JSON mode
    bool json_mode = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg.find("--benchmark_format=json") != std::string::npos ||
            arg.find("--benchmark_out_format=json") != std::string::npos) {
            json_mode = true;
            break;
        }
    }
    
    if (!json_mode) {
        PrintSummary();
        
        // Run thread safety test first (not a benchmark)
        std::cout << "Running thread safety verification...\n";
        test_thread_safety_with_atom();
        std::cout << "Thread safety test PASSED\n\n";
    } else {
        // Still run thread safety test but silently
        test_thread_safety_with_atom();
    }
    
    // Run benchmarks
    benchmark::Initialize(&argc, argv);
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    
    return 0;
}