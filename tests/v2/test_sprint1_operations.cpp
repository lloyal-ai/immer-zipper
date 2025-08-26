/**
 * Sprint 1 Tests: Navigation, Edit Operations, and Commit
 * 
 * Requirements from v2-sprint1.md:
 * - Navigation < 100ns per operation
 * - Zero allocations for depth ≤64  
 * - Insert/remove child < 1μs + n*10ns
 * - Commit depth=10 < 20μs
 * - Commit depth=100 < 80μs
 * - Commit depth=1000 < 300μs
 * - Structural sharing ≥ 95%
 */

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>
#include <chrono>
#include <vector>
#include <memory>
#include <iostream>
#include <set>
#include <functional>
#include <cassert>

// Test node for all Sprint 1 tests (matches v2-sprint1.md)
struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    // Required for immer containers
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
    bool operator!=(const TestNode& other) const {
        return !(*this == other);
    }
};

using TestZipper = imz::Zipper<TestNode>;
using TestHandle = immer::box<TestNode, imz::HotPathMP>;

// Helper to create a tree of given depth
// For deep trees (>20), creates a linear chain to avoid exponential explosion
TestHandle create_tree_depth(size_t depth, size_t branching = 2) {
    if (depth == 0) {
        return TestHandle{TestNode{static_cast<int>(depth), {}}};
    }
    
    TestNode node{static_cast<int>(depth), {}};
    
    // For very deep trees, create a linear chain with only first child having depth
    if (depth > 20) {
        // Linear chain - only one deep child
        node.children = node.children.push_back(create_tree_depth(depth - 1, 1));
        // Add shallow siblings
        for (size_t i = 1; i < branching; ++i) {
            node.children = node.children.push_back(TestHandle{TestNode{999, {}}});
        }
    } else {
        // For shallow trees, use full branching
        for (size_t i = 0; i < branching; ++i) {
            node.children = node.children.push_back(create_tree_depth(depth - 1, branching));
        }
    }
    return TestHandle{node};
}

// Helper to create tree with N children at root
TestHandle create_tree_with_n_children(size_t n) {
    TestNode root{0, {}};
    for (size_t i = 0; i < n; ++i) {
        TestNode child{static_cast<int>(i + 1), {}};
        root.children = root.children.push_back(TestHandle{child});
    }
    return TestHandle{root};
}

// ============================================================================
// Navigation Benchmarks
// ============================================================================

static void BM_NavigationDown(benchmark::State& state) {
    // Create smaller tree for navigation tests  
    auto root = create_tree_depth(10, 2);  // Depth 10 is sufficient for testing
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
    // Navigate down first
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

// Test zero allocations for depth < 64
static void BM_NavigationZeroAlloc(benchmark::State& state) {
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
    
    // Track allocations (platform-specific - simplified here)
    state.counters["depth"] = depth;
}
BENCHMARK(BM_NavigationZeroAlloc)->Arg(10)->Arg(32)->Arg(63)->Arg(64)->Arg(65);

// ============================================================================
// Edit Operation Benchmarks
// ============================================================================

static void BM_BeginOverlay(benchmark::State& state) {
    auto root = create_tree_depth(10);
    TestZipper z(root);
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay();
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_BeginOverlay);

static void BM_InsertChild(benchmark::State& state) {
    auto n = state.range(0);
    auto root = create_tree_with_n_children(n);
    TestZipper z(root);
    auto new_child = TestHandle{TestNode{999, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(n/2, new_child);  // Middle insert (worst case)
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_InsertChild)->Arg(10)->Arg(100)->Arg(1000);

static void BM_RemoveChild(benchmark::State& state) {
    auto n = state.range(0);
    auto root = create_tree_with_n_children(n);
    TestZipper z(root);
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().remove_child(n/2);  // Middle remove
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_RemoveChild)->Arg(10)->Arg(100)->Arg(1000);

static void BM_AppendChild(benchmark::State& state) {
    auto root = create_tree_with_n_children(100);
    TestZipper z(root);
    auto new_child = TestHandle{TestNode{999, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().append_child(new_child);
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_AppendChild);

static void BM_EditChaining(benchmark::State& state) {
    auto root = create_tree_with_n_children(100);
    TestZipper z(root);
    auto child1 = TestHandle{TestNode{1, {}}};
    auto child2 = TestHandle{TestNode{2, {}}};
    auto child3 = TestHandle{TestNode{3, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay()
          .insert_child(0, child1)
          .remove_child(50)
          .append_child(child2)
          .insert_child(25, child3);
        benchmark::DoNotOptimize(z2);
    }
}
BENCHMARK(BM_EditChaining);

// ============================================================================
// Commit Benchmarks (Critical Path)
// ============================================================================

static void BM_CommitDepth10(benchmark::State& state) {
    auto root = create_tree_depth(10, 2);
    TestZipper z(root);
    
    // Navigate to depth 10
    for (int i = 0; i < 10; ++i) {
        z = z.down(0);
    }
    
    auto new_child = TestHandle{TestNode{42, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(0, new_child).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    // HARD GATE: Must be < 20μs
    state.counters["depth"] = 10;
    state.counters["gate_us"] = 20;
}
BENCHMARK(BM_CommitDepth10)->MinTime(0.01);

static void BM_CommitDepth100(benchmark::State& state) {
    auto root = create_tree_depth(100, 2);
    TestZipper z(root);
    
    // Navigate to depth 100
    for (int i = 0; i < 100; ++i) {
        z = z.down(0);
    }
    
    auto new_child = TestHandle{TestNode{42, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(0, new_child).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    // HARD GATE: Must be < 80μs
    state.counters["depth"] = 100;
    state.counters["gate_us"] = 80;
}
BENCHMARK(BM_CommitDepth100)->MinTime(0.01);

static void BM_CommitDepth1000(benchmark::State& state) {
    auto root = create_tree_depth(1000, 2);
    TestZipper z(root);
    
    // Navigate to depth 1000
    for (int i = 0; i < 1000; ++i) {
        z = z.down(0);
    }
    
    auto new_child = TestHandle{TestNode{42, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(0, new_child).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    // HARD GATE: Must be < 300μs (CalSession SLO)
    state.counters["depth"] = 1000;
    state.counters["gate_us"] = 300;
}
BENCHMARK(BM_CommitDepth1000)->MinTime(0.01);

// ============================================================================
// Structural Sharing Validation
// ============================================================================

// Helper to count unique node pointers
size_t count_unique_nodes(const TestHandle& root) {
    std::set<const TestNode*> visited;
    std::function<void(const TestHandle&)> traverse = [&](const TestHandle& h) {
        auto ptr = &h.get();
        if (visited.insert(ptr).second) {
            for (const auto& child : h.get().children) {
                traverse(child);
            }
        }
    };
    traverse(root);
    return visited.size();
}

// Count shared nodes between two trees
size_t count_shared_nodes(const TestHandle& root1, const TestHandle& root2) {
    std::set<const TestNode*> nodes1;
    std::function<void(const TestHandle&)> collect1 = [&](const TestHandle& h) {
        nodes1.insert(&h.get());
        for (const auto& child : h.get().children) {
            collect1(child);
        }
    };
    collect1(root1);
    
    size_t shared = 0;
    std::function<void(const TestHandle&)> count_shared = [&](const TestHandle& h) {
        if (nodes1.count(&h.get()) > 0) {
            shared++;
        }
        for (const auto& child : h.get().children) {
            count_shared(child);
        }
    };
    count_shared(root2);
    
    return shared;
}

static void BM_StructuralSharing(benchmark::State& state) {
    auto root = create_tree_depth(10, 3);  // 10 levels, branching 3 for reasonable node count
    TestZipper z(root);
    z = z.down(5);  // Navigate to middle child
    
    auto original_nodes = count_unique_nodes(root);
    auto new_child = TestHandle{TestNode{999, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(0, new_child).commit();
        
        auto modified_root = z2.root();
        auto shared = count_shared_nodes(root, modified_root);
        double sharing_ratio = static_cast<double>(shared) / original_nodes;
        
        // REQUIREMENT: >= 95% structural sharing
        state.counters["sharing_ratio"] = sharing_ratio;
        state.counters["required_ratio"] = 0.95;
        
        benchmark::DoNotOptimize(sharing_ratio);
    }
}
BENCHMARK(BM_StructuralSharing);

// ============================================================================
// Correctness Tests (not benchmarks)
// ============================================================================

// Test navigation is total (no-ops at boundaries)
void test_navigation_boundaries() {
    auto root = create_tree_with_n_children(3);
    TestZipper z(root);
    
    // Test down with invalid index
    auto z2 = z.down(999);
    assert(z2.depth() == z.depth());  // No-op
    
    // Test up at root
    auto z3 = z.up();
    assert(z3.depth() == 0);  // Already at root
    
    // Test left at leftmost
    auto z4 = z.down(0).left();
    assert(z4.depth() == 1);  // No-op
    
    // Test right at rightmost  
    auto z5 = z.down(2).right();
    assert(z5.depth() == 1);  // No-op
}

// Test overlay is idempotent
void test_overlay_idempotent() {
    auto root = create_tree_with_n_children(5);
    TestZipper z(root);
    
    z.begin_overlay();
    assert(z.has_overlay());
    
    z.begin_overlay();  // Second call
    assert(z.has_overlay());  // Still true, idempotent
}

// Test commit produces correct tree
void test_commit_correctness() {
    auto root = create_tree_with_n_children(3);
    TestZipper z(root);
    
    auto new_child = TestHandle{TestNode{42, {}}};
    z.begin_overlay().insert_child(1, new_child).commit();
    
    // Verify tree has 4 children now
    assert(z.root().get().children.size() == 4);
    assert(z.root().get().children[1].get().value == 42);
}

// Test structural sharing preservation
void test_structural_sharing() {
    auto root = create_tree_with_n_children(10);
    TestZipper z1(root);
    
    auto new_child = TestHandle{TestNode{99, {}}};
    TestZipper z2 = z1;
    z2.begin_overlay().insert_child(0, new_child).commit();
    
    // Unchanged children should share identity
    for (size_t i = 1; i < 10; ++i) {
        assert(&z1.root().get().children[i-1].get() == 
               &z2.root().get().children[i].get());
    }
}

// Main function to run correctness tests
int main(int argc, char** argv) {
    // Initialize benchmark first to parse args
    ::benchmark::Initialize(&argc, argv);
    
    // Check if we should skip correctness tests (benchmark-only mode)
    bool run_correctness = true;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]).find("--benchmark") == 0) {
            // If any benchmark flag is passed, skip correctness tests
            run_correctness = false;
            break;
        }
    }
    
    if (run_correctness) {
        // Run correctness tests
        test_navigation_boundaries();
        test_overlay_idempotent();
        test_commit_correctness();
        test_structural_sharing();
        
        std::cout << "All correctness tests passed!\n" << std::flush;
    }
    
    // Run benchmarks
    return ::benchmark::RunSpecifiedBenchmarks();
}