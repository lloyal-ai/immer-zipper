// Modification Performance Benchmarks for immer-zipper
// Tests: modify_focus(), insert_child(), remove_child(), append_child()

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <random>

// ============================================================================
// Test Node Type
// ============================================================================

struct ModNode {
    int id;
    int value;
    immer::vector<immer::box<ModNode>> children_;
    
    immer::vector<immer::box<ModNode>> children() const { return children_; }
    ModNode with_children(immer::vector<immer::box<ModNode>> ch) const {
        return ModNode{id, value, std::move(ch)};
    }
    
    bool operator==(const ModNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
    bool operator!=(const ModNode& other) const {
        return !(*this == other);
    }
};

template<>
struct zipper::NodeModel<ModNode> {
    using handle = immer::box<ModNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(ModNode v) {
        return immer::box<ModNode>{std::move(v)};
    }
};

// ============================================================================
// Tree Builders
// ============================================================================

immer::box<ModNode> build_tree(int depth, int branching) {
    static int node_id = 0;
    
    if (depth <= 0) {
        return zipper::NodeModel<ModNode>::make(ModNode{node_id++, depth * 100, {}});
    }
    
    immer::vector<immer::box<ModNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_tree(depth - 1, branching);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<ModNode>::make(ModNode{node_id++, depth * 100, children});
}

// ============================================================================
// Modification Benchmarks
// ============================================================================

// Benchmark modify_focus at various depths
static void BM_ModifyFocus(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);  // Binary tree
    zipper::Zipper<ModNode> z{tree};
    
    // Navigate to middle depth
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_middle.modify_focus([&counter](const ModNode& n) {
            return ModNode{n.id, n.value + counter++, n.children_};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
}

// Benchmark modify_focus at deepest level
static void BM_ModifyDeepest(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 1);  // Linear tree for maximum depth
    zipper::Zipper<ModNode> z{tree};
    
    // Navigate to deepest node
    auto at_deepest = z;
    while (!at_deepest.focus().children_.empty()) {
        at_deepest = at_deepest.down(0);
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([&counter](const ModNode& n) {
            return ModNode{n.id, n.value + counter++, n.children_};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
    state.counters["depth"] = at_deepest.depth();
}

// Benchmark insert_child operations
static void BM_InsertChild(benchmark::State& state) {
    int initial_children = state.range(0);
    auto tree = build_tree(3, initial_children);
    zipper::Zipper<ModNode> z{tree};
    
    int node_counter = 10000;
    for (auto _ : state) {
        auto new_child = zipper::NodeModel<ModNode>::make(
            ModNode{node_counter++, node_counter * 10, {}}
        );
        
        // Insert at middle position
        int insert_pos = initial_children / 2;
        auto modified = z.insert_child(insert_pos, new_child);
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("inserts/sec");
}

// Benchmark insert_child operations
static void BM_InsertChild_AtRoot(benchmark::State& state) {
    int initial_children = state.range(0);
    auto tree = build_tree(3, initial_children);
    zipper::Zipper<ModNode> z{tree};
    
    int node_counter = 10000;
    for (auto _ : state) {
        auto new_child = zipper::NodeModel<ModNode>::make(
            ModNode{node_counter++, node_counter * 10, {}}
        );
        
        auto modified = z.insert_child(new_child);
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("inserts/sec");
}

// Benchmark remove_child operations
static void BM_RemoveChild(benchmark::State& state) {
    int num_children = state.range(0);
    
    for (auto _ : state) {
        state.PauseTiming();
        // Rebuild tree each iteration since we're removing children
        auto tree = build_tree(3, num_children);
        zipper::Zipper<ModNode> z{tree};
        state.ResumeTiming();
        
        // Remove from middle position
        int remove_pos = num_children / 2;
        auto modified = z.remove_child(remove_pos);
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("removes/sec");
}

// Benchmark multiple modifications in sequence
static void BM_ChainedModifications(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 3);
    zipper::Zipper<ModNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        
        // Chain of modifications at different levels
        for (int level = 0; level < std::min(3, depth); ++level) {
            if (!current.focus().children_.empty()) {
                current = current.down(0);
                current = current.modify_focus([level](const ModNode& n) {
                    return ModNode{n.id, n.value + level, n.children_};
                });
            }
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * std::min(3, depth));
    state.SetLabel("mods/sec");
}

// Benchmark modify with child replacement
static void BM_ModifyWithChildren(benchmark::State& state) {
    int num_children = state.range(0);
    auto tree = build_tree(3, num_children);
    zipper::Zipper<ModNode> z{tree};
    
    // Pre-create replacement children
    immer::vector<immer::box<ModNode>> new_children;
    for (int i = 0; i < num_children; ++i) {
        new_children = new_children.push_back(
            zipper::NodeModel<ModNode>::make(ModNode{9000 + i, i * 100, {}})
        );
    }
    
    for (auto _ : state) {
        auto modified = z.modify_focus([&new_children](const ModNode& n) {
            return ModNode{n.id, n.value + 1, new_children};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("mods/sec");
}

// Benchmark bulk child operations
static void BM_BulkChildOperations(benchmark::State& state) {
    int num_ops = state.range(0);
    auto tree = build_tree(3, 10);  // Start with 10 children
    zipper::Zipper<ModNode> z{tree};
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> op_dist(0, 2);  // 0=insert, 1=remove, 2=modify
    
    for (auto _ : state) {
        auto current = z;
        
        for (int i = 0; i < num_ops; ++i) {
            int op = op_dist(gen);
            int num_children = current.focus().children_.size();
            
            switch (op) {
                case 0:  // Insert
                    if (num_children < 20) {  // Cap at 20 children
                        auto new_child = zipper::NodeModel<ModNode>::make(
                            ModNode{5000 + i, i * 10, {}}
                        );
                        current = current.insert_child(num_children / 2, new_child);
                    }
                    break;
                    
                case 1:  // Remove
                    if (num_children > 2) {  // Keep at least 2 children
                        current = current.remove_child(num_children / 2);
                    }
                    break;
                    
                case 2:  // Modify
                    current = current.modify_focus([i](const ModNode& n) {
                        return ModNode{n.id, n.value + i, n.children_};
                    });
                    break;
            }
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * num_ops);
    state.SetLabel("ops/sec");
}

// Benchmark rebuilding from deep modification
static void BM_DeepRebuild(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 1);  // Linear tree
    zipper::Zipper<ModNode> z{tree};
    
    // Navigate to deepest
    auto at_deepest = z;
    for (int i = 0; i < depth - 1; ++i) {
        if (!at_deepest.focus().children_.empty()) {
            at_deepest = at_deepest.down(0);
        }
    }
    
    for (auto _ : state) {
        // Modify deepest node - forces rebuild of entire path
        auto modified = at_deepest.modify_focus([](const ModNode& n) {
            return ModNode{n.id, n.value + 1, n.children_};
        });
        
        // Access root to ensure full rebuild
        auto root = modified.root();
        benchmark::DoNotOptimize(root);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("rebuilds/sec");
    state.counters["path_length"] = depth;
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// BINARY TREE Modifications (safe depths to prevent memory explosion)
BENCHMARK(BM_ModifyFocus)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(18)->Arg(20)
    ;

// LINEAR TREE Deep Modifications (safe for extreme depths)
BENCHMARK(BM_ModifyDeepest)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

// Child operations (number of children)
BENCHMARK(BM_InsertChild)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)->Arg(1000)
    ;

BENCHMARK(BM_InsertChild_AtRoot)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)->Arg(1000)
    ;

BENCHMARK(BM_RemoveChild)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(1000)
    ;

// Complex patterns (safe tree depths)
BENCHMARK(BM_ChainedModifications)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ;

BENCHMARK(BM_ModifyWithChildren)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)
    ;

BENCHMARK(BM_BulkChildOperations)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)
    ;

// Deep rebuild (LINEAR trees for extreme depths)
BENCHMARK(BM_DeepRebuild)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

BENCHMARK_MAIN();