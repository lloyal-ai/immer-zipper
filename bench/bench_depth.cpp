// Deep Tree Performance Benchmarks for immer-zipper
// Tests: Performance at extreme depths, scaling analysis

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <chrono>
#include <vector>

// ============================================================================
// Test Node Type
// ============================================================================

struct DepthNode {
    int depth;
    int value;
    immer::vector<immer::box<DepthNode>> children_;
    
    immer::vector<immer::box<DepthNode>> children() const { return children_; }
    DepthNode with_children(immer::vector<immer::box<DepthNode>> ch) const {
        return DepthNode{depth, value, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<DepthNode> {
    using handle = immer::box<DepthNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(DepthNode v) {
        return immer::box<DepthNode>{std::move(v)};
    }
};

// ============================================================================
// Deep Tree Builders
// ============================================================================

immer::box<DepthNode> build_linear_tree(int target_depth) {
    // Build from leaf up to root
    auto current = zipper::NodeModel<DepthNode>::make(
        DepthNode{target_depth, target_depth * 100, {}}
    );
    
    for (int d = target_depth - 1; d >= 0; --d) {
        current = zipper::NodeModel<DepthNode>::make(
            DepthNode{d, d * 100, {current}}
        );
    }
    
    return current;
}

immer::box<DepthNode> build_exponential_tree(int depth, int branching) {
    // Build tree with exponentially growing nodes
    if (depth <= 0) {
        return zipper::NodeModel<DepthNode>::make(
            DepthNode{0, 0, {}}
        );
    }
    
    immer::vector<immer::box<DepthNode>> children;
    int child_branching = (depth > 3) ? 1 : branching;  // Limit branching at depth
    
    for (int i = 0; i < child_branching; ++i) {
        auto child = build_exponential_tree(depth - 1, branching);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<DepthNode>::make(
        DepthNode{depth, depth * 100, children}
    );
}

// ============================================================================
// Deep Navigation Benchmarks
// ============================================================================

// Benchmark navigation to extreme depths
static void BM_DeepNavigation(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        
        // Navigate all the way down
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
        }
        
        benchmark::DoNotOptimize(current);
        benchmark::ClobberMemory();
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.SetLabel("levels/sec");
    state.SetComplexityN(depth);
}

// Benchmark round-trip navigation at extreme depths
static void BM_DeepRoundTrip(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        
        // Go down
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
        }
        
        // Come back up
        for (int i = 0; i < depth; ++i) {
            current = current.up();
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * depth * 2);
    state.SetLabel("moves/sec");
    state.SetComplexityN(depth);
}

// Benchmark modification at extreme depth
static void BM_DeepModification(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    // Navigate to deepest node
    auto at_deepest = z;
    for (int i = 0; i < depth; ++i) {
        at_deepest = at_deepest.down(0);
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([&counter](const DepthNode& n) {
            return DepthNode{n.depth, n.value + counter++, n.children_};
        });
        
        // Force rebuild by accessing root
        auto root = modified.root();
        benchmark::DoNotOptimize(root);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
    state.SetComplexityN(depth);
    state.counters["rebuild_depth"] = depth;
}

// Benchmark path tracking at extreme depths
static void BM_DeepPathTracking(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    // Navigate to various depths
    std::vector<zipper::Zipper<DepthNode>> positions;
    for (int d = 0; d <= depth; d += std::max(1, depth / 10)) {
        auto current = z;
        for (int i = 0; i < d; ++i) {
            current = current.down(0);
        }
        positions.push_back(current);
    }
    
    for (auto _ : state) {
        for (const auto& pos : positions) {
            auto path = pos.index_path();
            benchmark::DoNotOptimize(path);
            benchmark::ClobberMemory();
        }
    }
    
    state.SetItemsProcessed(state.iterations() * positions.size());
    state.SetLabel("paths/sec");
}

// Benchmark multiple operations at varying depths
static void BM_DepthStressTest(benchmark::State& state) {
    int max_depth = state.range(0);
    auto tree = build_linear_tree(max_depth);
    zipper::Zipper<DepthNode> z{tree};
    
    std::vector<int> test_depths;
    for (int d = 10; d <= max_depth; d += std::max(10, max_depth / 10)) {
        test_depths.push_back(d);
    }
    
    for (auto _ : state) {
        for (int target_depth : test_depths) {
            auto current = z;
            
            // Navigate down
            for (int i = 0; i < target_depth; ++i) {
                current = current.down(0);
            }
            
            // Modify
            current = current.modify_focus([](const DepthNode& n) {
                return DepthNode{n.depth, n.value + 1, n.children_};
            });
            
            // Navigate back up partially
            for (int i = 0; i < target_depth / 2; ++i) {
                current = current.up();
            }
            
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * test_depths.size());
    state.SetLabel("ops/sec");
}

// Benchmark scaling behavior with depth
static void BM_DepthScaling(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    
    for (auto _ : state) {
        zipper::Zipper<DepthNode> z{tree};
        
        // Standard set of operations
        auto current = z;
        
        // Navigate to 25% depth
        for (int i = 0; i < depth / 4; ++i) {
            current = current.down(0);
        }
        
        // Modify
        current = current.modify_focus([](const DepthNode& n) {
            return DepthNode{n.depth, 999, n.children_};
        });
        
        // Navigate to 50% depth
        for (int i = depth / 4; i < depth / 2; ++i) {
            current = current.down(0);
        }
        
        // Modify again
        current = current.modify_focus([](const DepthNode& n) {
            return DepthNode{n.depth, 888, n.children_};
        });
        
        // Navigate back to root
        while (current.depth() > 0) {
            current = current.up();
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetComplexityN(depth);
}

// Benchmark memory overhead at extreme depths
static void BM_DeepMemoryOverhead(benchmark::State& state) {
    int depth = state.range(0);
    
    for (auto _ : state) {
        state.PauseTiming();
        auto tree = build_linear_tree(depth);
        state.ResumeTiming();
        
        zipper::Zipper<DepthNode> z{tree};
        
        // Navigate to deepest and create breadcrumb trail
        auto current = z;
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
        }
        
        // The zipper now holds the entire breadcrumb trail
        benchmark::DoNotOptimize(current);
        
        // Report memory usage approximation
        state.counters["breadcrumbs"] = depth;
        state.counters["approx_memory"] = depth * sizeof(void*) * 4;  // Rough estimate
    }
}

// Benchmark parallel deep modifications
static void BM_ParallelDeepMods(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_exponential_tree(depth, 3);
    
    for (auto _ : state) {
        std::vector<zipper::Zipper<DepthNode>> modified_versions;
        
        // Create 5 independent deep modifications
        for (int version = 0; version < 5; ++version) {
            zipper::Zipper<DepthNode> z{tree};
            
            // Each version modifies at different depth
            int target_depth = (version + 1) * depth / 5;
            
            for (int i = 0; i < target_depth; ++i) {
                if (!z.focus().children_.empty()) {
                    z = z.down(version % z.focus().children_.size());
                }
            }
            
            z = z.modify_focus([version](const DepthNode& n) {
                return DepthNode{n.depth, version * 1000, n.children_};
            });
            
            modified_versions.push_back(z);
        }
        
        benchmark::DoNotOptimize(modified_versions);
    }
    
    state.SetItemsProcessed(state.iterations() * 5);
}

// ============================================================================
// Complexity Analysis Benchmarks
// ============================================================================

// Verify O(depth) complexity for navigation
static void BM_ComplexityNavigation(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
        }
        benchmark::DoNotOptimize(current);
    }
    
    state.SetComplexityN(depth);
}

// Verify O(depth) complexity for modification
static void BM_ComplexityModification(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<DepthNode> z{tree};
    
    auto at_depth = z;
    for (int i = 0; i < depth; ++i) {
        at_depth = at_depth.down(0);
    }
    
    for (auto _ : state) {
        auto modified = at_depth.modify_focus([](const DepthNode& n) {
            return DepthNode{n.depth, 777, n.children_};
        });
        auto root = modified.root();  // Force rebuild
        benchmark::DoNotOptimize(root);
    }
    
    state.SetComplexityN(depth);
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// LINEAR TREE Deep Navigation (safe for extreme depths)
BENCHMARK(BM_DeepNavigation)
    ->Arg(100)->Arg(1000)->Arg(10000)->Arg(100000)
    
    ->Complexity(benchmark::oN);

BENCHMARK(BM_DeepRoundTrip)
    ->Arg(100)->Arg(1000)->Arg(10000)->Arg(50000)
    
    ->Complexity(benchmark::oN);

// LINEAR TREE Deep Modifications
BENCHMARK(BM_DeepModification)
    ->Arg(100)->Arg(1000)->Arg(10000)->Arg(50000)
    
    ->Complexity(benchmark::oN);

// Path tracking at extreme depths
BENCHMARK(BM_DeepPathTracking)
    ->Arg(100)->Arg(1000)->Arg(10000)
    ;

// Stress tests (LINEAR)
BENCHMARK(BM_DepthStressTest)
    ->Arg(1000)->Arg(10000)->Arg(100000)
    ;

// Scaling analysis (LINEAR)
BENCHMARK(BM_DepthScaling)
    ->Arg(100)->Arg(500)->Arg(1000)->Arg(5000)->Arg(10000)
    
    ->Complexity();

// Memory overhead (LINEAR)
BENCHMARK(BM_DeepMemoryOverhead)
    ->Arg(100)->Arg(1000)->Arg(10000)
    ;

// Parallel modifications (EXPONENTIAL trees with safe depth)
BENCHMARK(BM_ParallelDeepMods)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ;

// Complexity verification (LINEAR)
BENCHMARK(BM_ComplexityNavigation)
    ->Arg(100)->Arg(500)->Arg(1000)->Arg(5000)->Arg(10000)
    
    ->Complexity(benchmark::oN);

BENCHMARK(BM_ComplexityModification)
    ->Arg(100)->Arg(500)->Arg(1000)->Arg(5000)
    
    ->Complexity(benchmark::oN);

BENCHMARK_MAIN();