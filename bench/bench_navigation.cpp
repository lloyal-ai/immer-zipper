// Navigation Performance Benchmarks for immer-zipper
// Tests: up(), down(), left(), right() operations at various depths

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <random>
#include <cmath>

// ============================================================================
// Test Node Type
// ============================================================================

struct BenchNode {
    int value;
    immer::vector<immer::box<BenchNode>> children_;
    
    immer::vector<immer::box<BenchNode>> children() const { return children_; }
    BenchNode with_children(immer::vector<immer::box<BenchNode>> ch) const {
        return BenchNode{value, std::move(ch)};
    }
    
    bool operator==(const BenchNode& other) const {
        return value == other.value && children_ == other.children_;
    }
    bool operator!=(const BenchNode& other) const {
        return !(*this == other);
    }
};

template<>
struct zipper::NodeModel<BenchNode> {
    using handle = immer::box<BenchNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(BenchNode v) {
        return immer::box<BenchNode>{std::move(v)};
    }
};

// ============================================================================
// Tree Builders
// ============================================================================

immer::box<BenchNode> build_linear_tree(int depth) {
    auto current = zipper::NodeModel<BenchNode>::make(BenchNode{depth * 100, {}});
    
    for (int d = depth - 1; d >= 0; --d) {
        current = zipper::NodeModel<BenchNode>::make(BenchNode{d * 100, {current}});
    }
    
    return current;
}

immer::box<BenchNode> build_wide_tree(int depth, int branching) {
    if (depth <= 0) {
        return zipper::NodeModel<BenchNode>::make(BenchNode{0, {}});
    }
    
    immer::vector<immer::box<BenchNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_wide_tree(depth - 1, branching);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<BenchNode>::make(BenchNode{depth * 100, children});
}

// ============================================================================
// Navigation Benchmarks
// ============================================================================

// Benchmark downward navigation through a linear tree
static void BM_NavigateDown(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.SetLabel("ops/sec");
}

// Benchmark upward navigation from deepest node
static void BM_NavigateUp(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    // Navigate to bottom first
    auto at_bottom = z;
    for (int i = 0; i < depth; ++i) {
        at_bottom = at_bottom.down(0);
    }
    
    for (auto _ : state) {
        auto current = at_bottom;
        for (int i = 0; i < depth; ++i) {
            current = current.up();
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.SetLabel("ops/sec");
}

// Benchmark down-up round trip
static void BM_NavigateRoundTrip(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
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
    state.SetLabel("ops/sec");
}

// Benchmark sibling navigation (left/right)
static void BM_NavigateSiblings(benchmark::State& state) {
    int width = state.range(0);
    
    // Adjust depth based on width to maintain ~1M total nodes
    // width^depth ≈ 1,000,000
    int depth;
    if (width >= 1000) {
        depth = 2;  // 1000^2 = 1M nodes
    } else if (width >= 100) {
        depth = 3;  // 100^3 = 1M nodes
    } else if (width >= 50) {
        depth = 3;  // 50^3 = 125K nodes (reasonable)
    } else if (width >= 10) {
        depth = 6;  // 10^6 = 1M nodes
    } else {
        depth = 8;  // 5^8 = 390K nodes
    }
    
    auto tree = build_wide_tree(depth, width);
    zipper::Zipper<BenchNode> z{tree};
    
    auto at_first_child = z.down(0);
    
    for (auto _ : state) {
        auto current = at_first_child;
        
        // Navigate right through all siblings
        for (int i = 1; i < width; ++i) {
            current = current.right();
            benchmark::DoNotOptimize(current);
        }
        
        // Navigate back left
        for (int i = 1; i < width; ++i) {
            current = current.left();
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * (width - 1) * 2);
    
    // Calculate actual node count for reporting
    long long total_nodes = 1;  // Root node
    for (int d = 1; d <= depth; ++d) {
        total_nodes += static_cast<long long>(std::pow(width, d));
    }
    
    state.counters["total_nodes"] = total_nodes;
    state.counters["tree_depth"] = depth;
    state.SetLabel("ops/sec");
}

// Benchmark random navigation pattern
static void BM_NavigateRandom(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_wide_tree(depth, 3);  // depth levels, branching factor 3
    zipper::Zipper<BenchNode> z{tree};
    
    std::mt19937 gen(42);  // Fixed seed for reproducibility
    std::uniform_int_distribution<> op_dist(0, 3);  // 0=up, 1=down, 2=left, 3=right
    std::uniform_int_distribution<> child_dist(0, 2);  // For down navigation
    
    for (auto _ : state) {
        auto current = z;
        int operations = 0;
        
        // Perform 100 random navigation operations
        for (int i = 0; i < 100; ++i) {
            int op = op_dist(gen);
            
            switch (op) {
                case 0:  // up
                    if (current.depth() > 0) {
                        current = current.up();
                        operations++;
                    }
                    break;
                case 1:  // down
                    if (!current.focus().children_.empty()) {
                        int child_idx = child_dist(gen) % current.focus().children_.size();
                        current = current.down(child_idx);
                        operations++;
                    }
                    break;
                case 2:  // left
                    if (current.depth() > 0) {  // Can only move left/right if not at root
                        auto old_focus = current.focus();
                        auto temp = current.left();
                        if (&temp.focus() != &old_focus) {  // Check if we actually moved
                            current = temp;
                            operations++;
                        }
                    }
                    break;
                case 3:  // right
                    if (current.depth() > 0) {  // Can only move left/right if not at root
                        auto old_focus = current.focus();
                        auto temp = current.right();
                        if (&temp.focus() != &old_focus) {  // Check if we actually moved
                            current = temp;
                            operations++;
                        }
                    }
                    break;
            }
            
            benchmark::DoNotOptimize(current);
        }
        
        state.counters["actual_ops"] = operations;
    }
    
    state.SetItemsProcessed(state.iterations() * 100);
    state.SetLabel("attempts/sec");
}

// Benchmark path tracking (index_path())
static void BM_PathTracking(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    // Navigate to various depths
    std::vector<zipper::Zipper<BenchNode>> positions;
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
        }
    }
    
    state.SetItemsProcessed(state.iterations() * positions.size());
    state.SetLabel("paths/sec");
}

// Benchmark depth() method
static void BM_DepthQuery(benchmark::State& state) {
    int max_depth = state.range(0);
    auto tree = build_linear_tree(max_depth);
    zipper::Zipper<BenchNode> z{tree};
    
    // Create zippers at various depths
    std::vector<zipper::Zipper<BenchNode>> zippers;
    for (int d = 0; d <= max_depth; ++d) {
        auto current = z;
        for (int i = 0; i < d; ++i) {
            current = current.down(0);
        }
        zippers.push_back(current);
    }
    
    for (auto _ : state) {
        for (const auto& zipper : zippers) {
            auto d = zipper.depth();
            benchmark::DoNotOptimize(d);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * zippers.size());
    state.SetLabel("queries/sec");
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// LINEAR TREE Navigation (safe for extreme depths)
BENCHMARK(BM_NavigateDown)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)->Arg(100000)
    ;

BENCHMARK(BM_NavigateUp)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)->Arg(100000)
    ;

BENCHMARK(BM_NavigateRoundTrip)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

// SIBLING Navigation (wide trees)
BENCHMARK(BM_NavigateSiblings)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)->Arg(1000)
    ;

// RANDOM Navigation (balanced trees with safe depth)
BENCHMARK(BM_NavigateRandom)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ;

// Path tracking at various depths
BENCHMARK(BM_PathTracking)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

// Depth query performance
BENCHMARK(BM_DepthQuery)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

BENCHMARK_MAIN();