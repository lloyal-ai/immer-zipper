/**
 * Navigation Performance Stress Test
 * 
 * Sprint 1 Performance Requirements (Updated):
 * - Navigation operations < 500ns per operation
 * - Zero allocations for depth ≤64 (inline buffer)
 * - Graceful heap transition for depth > 64
 * 
 * Focus: Realistic breadth-heavy navigation patterns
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
#include <zipper/zipper2.hpp>  // Test with Abseil InlinedVector
#include <atomic>
#include <cstdlib>
#include <new>
#include <random>

// ============================================================================
// Allocation Tracking
// ============================================================================

class AllocationTracker {
public:
    static std::atomic<size_t> allocations;
    static std::atomic<size_t> deallocations;
    static std::atomic<size_t> bytes_allocated;
    static bool tracking_enabled;
    
    static void reset() {
        allocations = 0;
        deallocations = 0;
        bytes_allocated = 0;
    }
    
    static void enable() { tracking_enabled = true; }
    static void disable() { tracking_enabled = false; }
};

std::atomic<size_t> AllocationTracker::allocations{0};
std::atomic<size_t> AllocationTracker::deallocations{0};
std::atomic<size_t> AllocationTracker::bytes_allocated{0};
bool AllocationTracker::tracking_enabled{false};

// Override global new/delete for tracking
void* operator new(std::size_t size) {
    if (AllocationTracker::tracking_enabled) {
        AllocationTracker::allocations++;
        AllocationTracker::bytes_allocated += size;
    }
    void* p = std::malloc(size);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete(void* p) noexcept {
    if (AllocationTracker::tracking_enabled && p) {
        AllocationTracker::deallocations++;
    }
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    operator delete(p);
}

// ============================================================================
// Test Node Structure
// ============================================================================

struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    TestNode(int v = 0) : value(v) {}
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

// ============================================================================
// Tree Builders - Realistic Patterns
// ============================================================================

// Create a wide tree with many siblings
TestHandle create_wide_tree(size_t width, size_t depth = 1) {
    if (depth == 0) {
        return TestHandle{TestNode{999}};
    }
    
    TestNode root{0};
    for (size_t i = 0; i < width; ++i) {
        if (depth > 1) {
            // Add some depth to first few children
            if (i < 3) {
                root.children = root.children.push_back(
                    create_wide_tree(width / 10, depth - 1)
                );
            } else {
                root.children = root.children.push_back(
                    TestHandle{TestNode{static_cast<int>(i + 1)}}
                );
            }
        } else {
            root.children = root.children.push_back(
                TestHandle{TestNode{static_cast<int>(i + 1)}}
            );
        }
    }
    return TestHandle{root};
}

// Create document-like tree (shallow but wide)
TestHandle create_document_tree() {
    TestNode root{0};  // Document root
    
    // Level 1: Sections (reduced for safety)
    for (int section = 0; section < 10; ++section) {
        TestNode sectionNode{section + 100};
        
        // Level 2: Paragraphs (reduced for safety)
        for (int para = 0; para < 15; ++para) {
            TestNode paraNode{para + 200};
            
            // Level 3: Elements (reduced for safety)
            for (int elem = 0; elem < 5; ++elem) {
                paraNode.children = paraNode.children.push_back(
                    TestHandle{TestNode{elem + 300}}
                );
            }
            
            sectionNode.children = sectionNode.children.push_back(
                TestHandle{paraNode}
            );
        }
        
        root.children = root.children.push_back(TestHandle{sectionNode});
    }
    
    return TestHandle{root};
}

// Create deep linear tree (for pathological testing)
TestHandle create_deep_tree(size_t depth) {
    if (depth == 0) {
        return TestHandle{TestNode{static_cast<int>(depth)}};
    }
    
    TestNode node{static_cast<int>(depth)};
    node.children = node.children.push_back(create_deep_tree(depth - 1));
    
    // Add a few siblings at each level for realism
    for (int i = 1; i < 3; ++i) {
        node.children = node.children.push_back(
            TestHandle{TestNode{static_cast<int>(depth * 1000 + i)}}
        );
    }
    
    return TestHandle{node};
}

// Create balanced tree with varying width
TestHandle create_realistic_tree(size_t depth = 10) {
    if (depth == 0) {
        return TestHandle{TestNode{0}};
    }
    
    // SAFETY: Prevent exponential explosion for deep trees
    if (depth > 15) {
        TestNode node{static_cast<int>(depth)};
        // Linear chain with a few shallow siblings
        node.children = node.children.push_back(create_realistic_tree(depth - 1));
        for (int i = 1; i < 3; ++i) {
            node.children = node.children.push_back(TestHandle{TestNode{i}});
        }
        return TestHandle{node};
    }
    
    TestNode node{static_cast<int>(depth)};
    
    // Vary width based on depth (wider at top, narrower below)
    size_t width = (depth > 5) ? 20 : 5;
    
    for (size_t i = 0; i < width; ++i) {
        if (i < width / 3 && depth > 1) {  // Some children have depth
            node.children = node.children.push_back(
                create_realistic_tree(depth - 1)
            );
        } else {  // Others are leaves
            node.children = node.children.push_back(
                TestHandle{TestNode{static_cast<int>(i)}}
            );
        }
    }
    
    return TestHandle{node};
}

// ============================================================================
// Core Navigation Benchmarks
// ============================================================================

static void BM_NavigationDown(benchmark::State& state) {
    auto root = create_realistic_tree(10);  // Match working test depth
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z.down(0);
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_NavigationDown);

static void BM_NavigationUp(benchmark::State& state) {
    auto root = create_deep_tree(10);
    TestZipper z(root);
    for (int i = 0; i < 5; ++i) {
        z = z.down(0);
    }
    
    for (auto _ : state) {
        auto z2 = z.up();
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_NavigationUp);

static void BM_NavigationLeft(benchmark::State& state) {
    auto root = create_wide_tree(100);
    TestZipper z(root);
    z = z.down(50);  // Middle child
    
    for (auto _ : state) {
        auto z2 = z.left();
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_NavigationLeft);

static void BM_NavigationRight(benchmark::State& state) {
    auto root = create_wide_tree(100);
    TestZipper z(root);
    z = z.down(50);  // Middle child
    
    for (auto _ : state) {
        auto z2 = z.right();
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_NavigationRight);

// ============================================================================
// Breadth-Focused Benchmarks
// ============================================================================

static void BM_NavigationWide(benchmark::State& state) {
    size_t width = state.range(0);
    auto root = create_wide_tree(width);
    TestZipper z(root);
    
    for (auto _ : state) {
        // Navigate to middle child
        auto z2 = z.down(width / 2);
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["width"] = width;
}
BENCHMARK(BM_NavigationWide)->Arg(100)->Arg(1000)->Arg(10000);

static void BM_NavigationLastChild(benchmark::State& state) {
    size_t width = state.range(0);
    auto root = create_wide_tree(width);
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z.down(width - 1);
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["width"] = width;
}
BENCHMARK(BM_NavigationLastChild)->Arg(100)->Arg(1000)->Arg(5000);

static void BM_NavigationSiblingWalk(benchmark::State& state) {
    size_t width = state.range(0);
    auto root = create_wide_tree(width);
    TestZipper z(root);
    z = z.down(0);  // First child
    
    for (auto _ : state) {
        auto z2 = z;
        // Walk across all siblings
        for (size_t i = 1; i < width && i < 10; ++i) {  // Cap at 10 for reasonable timing
            z2 = z2.right();
        }
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * std::min(width - 1, size_t(10)));
}
BENCHMARK(BM_NavigationSiblingWalk)->Arg(10)->Arg(50)->Arg(100);

// ============================================================================
// InlinedVector Stress Tests (Depth Focus)
// ============================================================================

static void BM_NavigationDepth(benchmark::State& state) {
    size_t depth = state.range(0);
    auto root = create_deep_tree(depth + 10);  // Create deeper tree than needed
    TestZipper z(root);
    
    for (auto _ : state) {
        state.PauseTiming();
        TestZipper z2 = z;
        state.ResumeTiming();
        
        // Navigate to target depth
        for (size_t i = 0; i < depth; ++i) {
            z2 = z2.down(0);
        }
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.counters["depth"] = depth;
}
BENCHMARK(BM_NavigationDepth)
    ->Arg(63)   // Just before allocation boundary
    ->Arg(64)   // At allocation boundary
    ->Arg(65)   // Just after allocation boundary
    ->Arg(100)  // Well into heap territory
    ->Arg(100);  // Deep but safe (avoid stack overflow)

static void BM_NavigationDepthWithAllocation(benchmark::State& state) {
    size_t depth = state.range(0);
    auto root = create_deep_tree(depth + 10);
    TestZipper z(root);
    
    for (auto _ : state) {
        AllocationTracker::reset();
        AllocationTracker::enable();
        
        TestZipper z2 = z;
        for (size_t i = 0; i < depth; ++i) {
            z2 = z2.down(0);
        }
        
        AllocationTracker::disable();
        
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.counters["depth"] = depth;
    state.counters["allocations"] = AllocationTracker::allocations.load() / state.iterations();
}
BENCHMARK(BM_NavigationDepthWithAllocation)
    ->Arg(63)
    ->Arg(64)
    ->Arg(65)
    ->Arg(100);

static void BM_NavigationBoundaryOscillation(benchmark::State& state) {
    auto root = create_deep_tree(70);
    TestZipper z(root);
    
    // Navigate to depth 62 (just before boundary)
    for (int i = 0; i < 62; ++i) {
        z = z.down(0);
    }
    
    for (auto _ : state) {
        auto z2 = z;
        // Cross boundary multiple times
        z2 = z2.down(0);  // 63
        z2 = z2.down(0);  // 64 - crosses boundary
        z2 = z2.down(0);  // 65
        z2 = z2.up();      // 64
        z2 = z2.up();      // 63 - back across boundary
        z2 = z2.down(0);  // 64 - cross again
        
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * 6);
}
BENCHMARK(BM_NavigationBoundaryOscillation);

// ============================================================================
// Mixed Navigation Patterns
// ============================================================================

static void BM_NavigationRealistic(benchmark::State& state) {
    auto root = create_document_tree();
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z;
        
        // Simulate realistic document navigation
        z2 = z2.down(5);       // Section 5
        z2 = z2.down(10);      // Paragraph 10
        z2 = z2.down(3);       // Element 3
        z2 = z2.right();       // Next element
        z2 = z2.up();          // Back to paragraph
        z2 = z2.right();       // Next paragraph
        z2 = z2.down(0);       // First element
        z2 = z2.up();          // Back to paragraph
        z2 = z2.up();          // Back to section
        
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * 9);
}
BENCHMARK(BM_NavigationRealistic);

static void BM_NavigationBreadthFirst(benchmark::State& state) {
    auto root = create_wide_tree(50, 3);  // 50 wide, 3 deep
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z;
        size_t ops = 0;
        
        // Level 1: Visit first 10 children
        for (size_t i = 0; i < 10; ++i) {
            z2 = z.down(i);
            ops++;
            z2 = z2.up();
            ops++;
        }
        
        benchmark::DoNotOptimize(z2);
        state.SetItemsProcessed(ops);
    }
}
BENCHMARK(BM_NavigationBreadthFirst);

static void BM_NavigationSpiral(benchmark::State& state) {
    auto root = create_realistic_tree(10);
    TestZipper z(root);
    
    for (auto _ : state) {
        auto z2 = z;
        
        // Spiral pattern
        z2 = z2.down(0);    // Down
        z2 = z2.right();    // Right
        z2 = z2.down(0);    // Down
        z2 = z2.right();    // Right
        z2 = z2.down(0);    // Down
        z2 = z2.left();     // Left
        z2 = z2.up();       // Up
        z2 = z2.left();     // Left
        
        benchmark::DoNotOptimize(z2);
    }
    
    state.SetItemsProcessed(state.iterations() * 8);
}
BENCHMARK(BM_NavigationSpiral);

// ============================================================================
// Path Sharing Stress Test
// ============================================================================

static void BM_NavigationMultiZipper(benchmark::State& state) {
    auto root = create_deep_tree(100);
    
    for (auto _ : state) {
        TestZipper z1(root);
        TestZipper z2(root);
        TestZipper z3(root);
        
        // Navigate to different depths
        for (int i = 0; i < 30; ++i) z1 = z1.down(0);
        for (int i = 0; i < 60; ++i) z2 = z2.down(0);
        for (int i = 0; i < 90; ++i) z3 = z3.down(0);
        
        // All three zippers now have different paths
        benchmark::DoNotOptimize(z1);
        benchmark::DoNotOptimize(z2);
        benchmark::DoNotOptimize(z3);
    }
    
    state.SetItemsProcessed(state.iterations() * (30 + 60 + 90));
}
BENCHMARK(BM_NavigationMultiZipper);

BENCHMARK_MAIN();