// ============================================================================
// Structural Equality Bug Fix Validation Benchmarks for immer-zipper
// ============================================================================
// Tests performance impact of the no-op detection bug fix in modify_focus
// Compares behavior with and without proper no-op detection

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>
#include <random>
#include <string>

// ============================================================================
// Test Node Types - With and Without No-Op Detection
// ============================================================================

// Node WITH no-op detection (bug fix applied)
struct NodeWithNoOpDetection {
    int id;
    int value;
    std::string data;
    immer::vector<immer::box<NodeWithNoOpDetection>> children_;
    
    immer::vector<immer::box<NodeWithNoOpDetection>> children() const { return children_; }
    NodeWithNoOpDetection with_children(immer::vector<immer::box<NodeWithNoOpDetection>> ch) const {
        return NodeWithNoOpDetection{id, value, data, std::move(ch)};
    }
    
    bool operator==(const NodeWithNoOpDetection& other) const {
        return id == other.id && value == other.value && 
               data == other.data && children_ == other.children_;
    }
};

// Node WITHOUT no-op detection (simulates buggy behavior)
struct NodeWithoutNoOpDetection {
    int id;
    int value;
    std::string data;
    immer::vector<immer::box<NodeWithoutNoOpDetection>> children_;
    
    immer::vector<immer::box<NodeWithoutNoOpDetection>> children() const { return children_; }
    NodeWithoutNoOpDetection with_children(immer::vector<immer::box<NodeWithoutNoOpDetection>> ch) const {
        return NodeWithoutNoOpDetection{id, value, data, std::move(ch)};
    }
};

// NodeModel for NodeWithNoOpDetection
namespace zipper {
template<>
struct NodeModel<NodeWithNoOpDetection> {
    using handle = immer::box<NodeWithNoOpDetection>;
    using children_type = immer::vector<handle>;
    
    static handle make(NodeWithNoOpDetection v) {
        return immer::box<NodeWithNoOpDetection>{std::move(v)};
    }
};

// NodeTraits with no-op detection for NodeWithNoOpDetection
template<>
struct NodeTraits<NodeWithNoOpDetection> {
    using model = NodeModel<NodeWithNoOpDetection>;
    
    static constexpr bool has_structural_equality = true;  // Enables no-op detection
    
    static bool structurally_equal(const NodeWithNoOpDetection& a, const NodeWithNoOpDetection& b) {
        return a == b;
    }
};

// NodeModel for NodeWithoutNoOpDetection
template<>
struct NodeModel<NodeWithoutNoOpDetection> {
    using handle = immer::box<NodeWithoutNoOpDetection>;
    using children_type = immer::vector<handle>;
    
    static handle make(NodeWithoutNoOpDetection v) {
        return immer::box<NodeWithoutNoOpDetection>{std::move(v)};
    }
};

// NodeTraits WITHOUT no-op detection for NodeWithoutNoOpDetection
template<>
struct NodeTraits<NodeWithoutNoOpDetection> {
    using model = NodeModel<NodeWithoutNoOpDetection>;
    // No has_structural_equality member - no-op detection disabled (buggy behavior)
};
}

// ============================================================================
// Tree Builders
// ============================================================================

template<typename Node>
immer::box<Node> build_tree_generic(int depth, int branching, const std::string& prefix) {
    static int node_id = 0;
    
    if (depth <= 0) {
        return zipper::NodeModel<Node>::make(
            Node{node_id++, depth * 100, prefix + "_leaf_" + std::to_string(depth), {}}
        );
    }
    
    immer::vector<immer::box<Node>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_tree_generic<Node>(depth - 1, branching, prefix);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<Node>::make(
        Node{node_id++, depth * 100, prefix + "_node_" + std::to_string(depth), children}
    );
}

// ============================================================================
// No-Op Modification Benchmarks
// ============================================================================

// Benchmark no-op modifications WITH proper no-op detection (bug fixed)
static void BM_NoOp_WithDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "opt");
    zipper::Zipper<NodeWithNoOpDetection> z{tree};
    
    // Navigate to middle depth
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    for (auto _ : state) {
        // No-op modification - returns same value
        auto modified = at_middle.modify_focus([](const NodeWithNoOpDetection& n) {
            return n;  // Exact same node - should short-circuit
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("no-ops/sec");
}

// Benchmark no-op modifications WITHOUT proper no-op detection (buggy behavior)
static void BM_NoOp_WithoutDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithoutNoOpDetection>(depth, 2, "unopt");
    zipper::Zipper<NodeWithoutNoOpDetection> z{tree};
    
    // Navigate to middle depth
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    for (auto _ : state) {
        // No-op modification - returns same value but rebuilds anyway
        auto modified = at_middle.modify_focus([](const NodeWithoutNoOpDetection& n) {
            return n;  // Same node but no optimization - will rebuild
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("no-ops/sec");
}

// Benchmark actual modifications (both should have same performance - no bug impact)
static void BM_RealModification_WithDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "opt");
    zipper::Zipper<NodeWithNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_middle.modify_focus([&counter](const NodeWithNoOpDetection& n) {
            return NodeWithNoOpDetection{n.id, n.value + counter++, n.data, n.children_};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
}

static void BM_RealModification_WithoutDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithoutNoOpDetection>(depth, 2, "unopt");
    zipper::Zipper<NodeWithoutNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_middle.modify_focus([&counter](const NodeWithoutNoOpDetection& n) {
            return NodeWithoutNoOpDetection{n.id, n.value + counter++, n.data, n.children_};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
}

// ============================================================================
// Deep Tree No-Op Benchmarks (Linear trees for extreme depths)
// ============================================================================

static void BM_DeepNoOp_WithDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 1, "deep_opt");  // Linear tree
    zipper::Zipper<NodeWithNoOpDetection> z{tree};
    
    // Navigate to deepest node
    auto at_deepest = z;
    for (int i = 0; i < depth - 1; ++i) {
        if (!at_deepest.focus().children_.empty()) {
            at_deepest = at_deepest.down(0);
        }
    }
    
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([](const NodeWithNoOpDetection& n) {
            return n;  // No-op at maximum depth - should short-circuit
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("deep_no-ops/sec");
    state.counters["depth"] = at_deepest.depth();
}

static void BM_DeepNoOp_WithoutDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithoutNoOpDetection>(depth, 1, "deep_unopt");  // Linear tree
    zipper::Zipper<NodeWithoutNoOpDetection> z{tree};
    
    // Navigate to deepest node
    auto at_deepest = z;
    for (int i = 0; i < depth - 1; ++i) {
        if (!at_deepest.focus().children_.empty()) {
            at_deepest = at_deepest.down(0);
        }
    }
    
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([](const NodeWithoutNoOpDetection& n) {
            return n;  // No-op at maximum depth - will rebuild entire path
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("deep_no-ops/sec");
    state.counters["depth"] = at_deepest.depth();
}

// ============================================================================
// Mixed Operations (Some no-ops, some real modifications)
// ============================================================================

static void BM_MixedOperations_WithDetection(benchmark::State& state) {
    int depth = state.range(0);
    int noop_percentage = state.range(1);  // Percentage of no-ops
    
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "mixed_opt");
    zipper::Zipper<NodeWithNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> dist(0, 99);
    int counter = 0;
    
    for (auto _ : state) {
        bool is_noop = dist(gen) < noop_percentage;
        
        auto modified = at_middle.modify_focus([&](const NodeWithNoOpDetection& n) {
            if (is_noop) {
                return n;  // No-op - should short-circuit
            } else {
                return NodeWithNoOpDetection{n.id, n.value + counter++, n.data, n.children_};
            }
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("ops/sec");
    state.counters["noop_percent"] = noop_percentage;
}

static void BM_MixedOperations_WithoutDetection(benchmark::State& state) {
    int depth = state.range(0);
    int noop_percentage = state.range(1);  // Percentage of no-ops
    
    auto tree = build_tree_generic<NodeWithoutNoOpDetection>(depth, 2, "mixed_unopt");
    zipper::Zipper<NodeWithoutNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> dist(0, 99);
    int counter = 0;
    
    for (auto _ : state) {
        bool is_noop = dist(gen) < noop_percentage;
        
        auto modified = at_middle.modify_focus([&](const NodeWithoutNoOpDetection& n) {
            if (is_noop) {
                return n;  // No-op but will rebuild anyway
            } else {
                return NodeWithoutNoOpDetection{n.id, n.value + counter++, n.data, n.children_};
            }
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("ops/sec");
    state.counters["noop_percent"] = noop_percentage;
}

// ============================================================================
// SharedImmerZipper No-Op Benchmarks
// ============================================================================

#include <zipper/facade/shared_immer_zipper.hpp>

static void BM_SharedZipper_NoOp(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "shared");
    auto session = zipper::SharedImmerZipper<NodeWithNoOpDetection>::from_root(tree);
    
    // Navigate to middle depth
    for (int i = 0; i < depth / 2; ++i) {
        session = session.down(0);
    }
    
    for (auto _ : state) {
        auto initial_version = session.version();
        
        // No-op modification
        session = session.modify_focus([](const NodeWithNoOpDetection& n) {
            return n;  // Should not increment version
        });
        
        auto final_version = session.version();
        
        // Verify no version change
        if (final_version != initial_version) {
            state.SkipWithError("Version changed on no-op!");
        }
        
        benchmark::DoNotOptimize(session);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("no-ops/sec");
}

static void BM_SharedZipper_RealMod(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "shared");
    auto session = zipper::SharedImmerZipper<NodeWithNoOpDetection>::from_root(tree);
    
    // Navigate to middle depth
    for (int i = 0; i < depth / 2; ++i) {
        session = session.down(0);
    }
    
    int counter = 0;
    bool first_iter = true;
    for (auto _ : state) {
        auto initial_version = session.version();
        auto old_value = session.focus().value;
        
        // Real modification
        session = session.modify_focus([&counter](const NodeWithNoOpDetection& n) {
            return NodeWithNoOpDetection{n.id, n.value + counter++, n.data, n.children_};
        });
        
        auto final_version = session.version();
        auto new_value = session.focus().value;
        
        // Debug first iteration
        if (first_iter) {
            std::cerr << "DEBUG: initial_version=" << initial_version 
                      << " final_version=" << final_version 
                      << " counter=" << counter 
                      << " old_value=" << old_value 
                      << " new_value=" << new_value << std::endl;
            first_iter = false;
        }
        
        // Verify version changed
        if (final_version == initial_version) {
            state.SkipWithError("Version didn't change on real modification!");
        }
        
        benchmark::DoNotOptimize(session);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
}

// ============================================================================
// Memory Allocation Tracking
// ============================================================================

// Custom allocator to track allocations (simplified version)
static std::atomic<size_t> g_allocation_count{0};
static std::atomic<size_t> g_allocation_bytes{0};

template<typename T>
struct TrackingAllocator {
    using value_type = T;
    
    TrackingAllocator() = default;
    template<typename U>
    TrackingAllocator(const TrackingAllocator<U>&) {}
    
    T* allocate(std::size_t n) {
        g_allocation_count.fetch_add(1, std::memory_order_relaxed);
        g_allocation_bytes.fetch_add(n * sizeof(T), std::memory_order_relaxed);
        return static_cast<T*>(::operator new(n * sizeof(T)));
    }
    
    void deallocate(T* p, std::size_t n) {
        ::operator delete(p);
    }
};

static void BM_AllocationCount_NoOp_Optimized(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithNoOpDetection>(depth, 2, "alloc_opt");
    zipper::Zipper<NodeWithNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    for (auto _ : state) {
        g_allocation_count = 0;
        g_allocation_bytes = 0;
        
        auto modified = at_middle.modify_focus([](const NodeWithNoOpDetection& n) {
            return n;  // No-op
        });
        benchmark::DoNotOptimize(modified);
        
        state.counters["allocations"] = g_allocation_count.load();
        state.counters["bytes"] = g_allocation_bytes.load();
    }
    
    state.SetItemsProcessed(state.iterations());
}

static void BM_AllocationCount_NoOp_Unoptimized(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree_generic<NodeWithoutNoOpDetection>(depth, 2, "alloc_unopt");
    zipper::Zipper<NodeWithoutNoOpDetection> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    for (auto _ : state) {
        g_allocation_count = 0;
        g_allocation_bytes = 0;
        
        auto modified = at_middle.modify_focus([](const NodeWithoutNoOpDetection& n) {
            return n;  // No-op but still rebuilds
        });
        benchmark::DoNotOptimize(modified);
        
        state.counters["allocations"] = g_allocation_count.load();
        state.counters["bytes"] = g_allocation_bytes.load();
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// No-op operations at various depths
BENCHMARK(BM_NoOp_WithDetection)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(BM_NoOp_WithoutDetection)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

// Real modifications for comparison
BENCHMARK(BM_RealModification_WithDetection)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(BM_RealModification_WithoutDetection)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

// Deep tree no-ops (linear trees for extreme depths)
BENCHMARK(BM_DeepNoOp_WithDetection)
    ->Arg(10)->Arg(100)->Arg(1000)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(BM_DeepNoOp_WithoutDetection)
    ->Arg(10)->Arg(100)->Arg(1000)
    ->Unit(benchmark::kMicrosecond);

// Mixed operations (depth, no-op percentage)
BENCHMARK(BM_MixedOperations_WithDetection)
    ->Args({10, 0})    // 0% no-ops
    ->Args({10, 25})   // 25% no-ops
    ->Args({10, 50})   // 50% no-ops
    ->Args({10, 75})   // 75% no-ops
    ->Args({10, 100})  // 100% no-ops
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(BM_MixedOperations_WithoutDetection)
    ->Args({10, 0})    // 0% no-ops
    ->Args({10, 25})   // 25% no-ops
    ->Args({10, 50})   // 50% no-ops
    ->Args({10, 75})   // 75% no-ops
    ->Args({10, 100})  // 100% no-ops
    ->Unit(benchmark::kMicrosecond);

// SharedImmerZipper benchmarks
BENCHMARK(BM_SharedZipper_NoOp)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

BENCHMARK(BM_SharedZipper_RealMod)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ->Unit(benchmark::kMicrosecond);

// Memory allocation tracking (disabled by default - expensive)
// Uncomment to measure allocation impact
// BENCHMARK(BM_AllocationCount_NoOp_Optimized)
//     ->Arg(10)->Arg(20)
//     ->Unit(benchmark::kMicrosecond);

// BENCHMARK(BM_AllocationCount_NoOp_Unoptimized)
//     ->Arg(10)->Arg(20)
//     ->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();