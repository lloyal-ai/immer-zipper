// TransientZipper Performance Benchmarks for immer-zipper
// Tests: LeafPatch, SpineTxn, micro-beam speculation, batch operations

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <zipper/modules/transients.hpp>
#include <random>
#include <vector>
#include <optional>

// ============================================================================
// Test Node Type
// ============================================================================

struct TransientNode {
    int id;
    int value;
    immer::vector<immer::box<TransientNode>> children_;
    
    immer::vector<immer::box<TransientNode>> children() const { return children_; }
    TransientNode with_children(immer::vector<immer::box<TransientNode>> ch) const {
        return TransientNode{id, value, std::move(ch)};
    }
    
    bool operator==(const TransientNode& other) const {
        return id == other.id && value == other.value && children_ == other.children_;
    }
};

template<>
struct zipper::NodeModel<TransientNode> {
    using handle = immer::box<TransientNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TransientNode v) {
        return immer::box<TransientNode>{std::move(v)};
    }
};

// ============================================================================
// Tree Builders
// ============================================================================

immer::box<TransientNode> build_tree(int depth, int branching, int& node_counter) {
    if (depth <= 0) {
        return zipper::NodeModel<TransientNode>::make(
            TransientNode{node_counter++, depth * 100, {}}
        );
    }
    
    immer::vector<immer::box<TransientNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_tree(depth - 1, branching, node_counter);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<TransientNode>::make(
        TransientNode{node_counter++, depth * 100, children}
    );
}

// ============================================================================
// LeafPatch Benchmarks (Append-only operations)
// ============================================================================

// Benchmark pure append operations using LeafPatch strategy
static void BM_TransientAppend(benchmark::State& state) {
    int num_appends = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(3, 2, node_counter);
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        
        // Append many children without navigation (stays in LeafPatch mode)
        for (int i = 0; i < num_appends; ++i) {
            auto new_child = zipper::NodeModel<TransientNode>::make(
                TransientNode{1000 + i, i * 10, {}}
            );
            tz.append_child(new_child);
        }
        
        // Commit to get final tree
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations() * num_appends);
    state.SetLabel("appends/sec");
}

// ============================================================================
// Micro-beam Speculation Pattern (Calibrate's use case)
// ============================================================================

// Simulate Calibrate's micro-beam: evaluate 50+ candidates, keep winner
static void BM_TransientSpeculation(benchmark::State& state) {
    int num_candidates = state.range(0);  // Number of token candidates
    
    // Build a DEEP linear tree to show the real advantage
    int node_counter = 0;
    auto tree = build_tree(100, 1, node_counter);  // Deep linear tree
    zipper::Zipper<TransientNode> z{tree};
    
    // Navigate to the deepest leaf
    auto at_leaf = z;
    while (!at_leaf.focus().children_.empty()) {
        at_leaf = at_leaf.down(0);
    }
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> score_dist(0, 1000);
    
    for (auto _ : state) {
        int best_score = -1;
        std::optional<zipper::TransientZipper<zipper::Zipper<TransientNode>>> best_candidate;
        
        // Evaluate many candidates FROM THE DEEP FOCUS (not root!)
        for (int i = 0; i < num_candidates; ++i) {
            zipper::Zipper<TransientNode> z_copy = at_leaf;  // Keep deep focus!
            zipper::TransientZipper<zipper::Zipper<TransientNode>> candidate(z_copy);
            
            // Append candidate token
            auto token = zipper::NodeModel<TransientNode>::make(
                TransientNode{5000 + i, i, {}}
            );
            candidate.append_child(token);
            
            // Simulate scoring (would be LLM logit in real use)
            int score = score_dist(gen);
            
            // Keep best candidate
            if (score > best_score) {
                best_score = score;
                best_candidate = std::move(candidate);
            }
        }
        
        // Commit winner
        auto winner = best_candidate ? best_candidate->commit() : at_leaf;
        benchmark::DoNotOptimize(winner);
    }
    
    state.SetItemsProcessed(state.iterations() * num_candidates);
    state.SetLabel("candidates/sec");
    state.counters["candidates"] = num_candidates;
}

// ============================================================================
// SpineTxn Navigation Benchmarks
// ============================================================================

// Benchmark navigation without rebuild using SpineTxn
static void BM_TransientNavigation(benchmark::State& state) {
    int depth = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(depth, 2, node_counter);
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        
        // Navigate down and up without rebuilding
        for (int i = 0; i < depth - 1; ++i) {
            tz.down(0);
        }
        
        // Modify at depth
        tz.modify([](const TransientNode& n) {
            return TransientNode{n.id, 999, n.children_};
        });
        
        // Navigate back up
        for (int i = 0; i < depth - 1; ++i) {
            tz.up();
        }
        
        // Only rebuild on commit
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations() * (depth * 2));
    state.SetLabel("navigations/sec");
}

// ============================================================================
// Mode Promotion Benchmarks
// ============================================================================

// Benchmark automatic promotion from LeafPatch to SpineTxn
static void BM_TransientPromotion(benchmark::State& state) {
    int num_ops = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(3, 3, node_counter);
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        
        // Start with appends (LeafPatch mode)
        for (int i = 0; i < num_ops / 2; ++i) {
            auto child = zipper::NodeModel<TransientNode>::make(
                TransientNode{2000 + i, i, {}}
            );
            tz.append_child(child);
        }
        
        // Force promotion with navigation
        tz.down(0);  // Promotes to SpineTxn
        
        // Continue with navigation operations
        for (int i = 0; i < num_ops / 4; ++i) {
            if (i % 2 == 0) {
                tz.right();
            } else {
                tz.left();
            }
        }
        
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations() * num_ops);
}

// ============================================================================
// Batch Operations Benchmarks
// ============================================================================

// Benchmark batch modifications with single rebuild
static void BM_TransientBatch(benchmark::State& state) {
    int batch_size = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(50, 1, node_counter);  // Deep linear tree to show advantage
    
    // Pre-create children outside timing
    std::vector<immer::box<TransientNode>> children;
    children.reserve(batch_size);
    for (int i = 0; i < batch_size; ++i) {
        children.push_back(zipper::NodeModel<TransientNode>::make(
            TransientNode{3000 + i, i * 10, {}}
        ));
    }
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        
        // Navigate to a deep position
        for (int i = 0; i < 40 && !z.focus().children_.empty(); ++i) {
            z = z.down(0);
        }
        
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        
        // Pure batch operations - no navigation!
        for (int i = 0; i < batch_size; ++i) {
            if (i % 2 == 0) {
                tz.append_child(children[i]);  // Append pre-made child
            } else {
                tz.modify([i](const TransientNode& n) {  // Modify focus value
                    return TransientNode{n.id, n.value + i, n.children_};
                });
            }
        }
        
        // Single rebuild at the end
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations() * batch_size);
    state.SetLabel("ops/sec");
}

// ============================================================================
// Commit Performance Benchmarks
// ============================================================================

// Benchmark commit and rebuild performance at various depths
static void BM_TransientCommit(benchmark::State& state) {
    int depth = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(depth, 1, node_counter);  // Linear tree
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        
        // Navigate to deepest and modify
        for (int i = 0; i < depth - 1; ++i) {
            tz.down(0);
        }
        
        tz.modify([](const TransientNode& n) {
            return TransientNode{n.id, 777, n.children_};
        });
        
        // Measure commit performance (full rebuild from depth)
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("commits/sec");
    state.counters["rebuild_depth"] = depth;
}

// ============================================================================
// Comparison Benchmarks
// ============================================================================

// Compare TransientZipper vs regular Zipper for batch operations
static void BM_TransientVsImmutable_Transient(benchmark::State& state) {
    int num_ops = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(100, 1, node_counter);  // DEEP linear tree to show O(depth) difference!
    
    // Pre-create children to isolate data structure costs
    std::vector<immer::box<TransientNode>> children;
    children.reserve(num_ops);
    for (int i = 0; i < num_ops; ++i) {
        children.push_back(zipper::NodeModel<TransientNode>::make(
            TransientNode{4000 + i, i, {}}
        ));
    }
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        
        // Navigate to deep position (depth ~80)
        for (int i = 0; i < 80 && !z.focus().children_.empty(); ++i) {
            z = z.down(0);
        }
        
        state.PauseTiming();
        zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
        state.ResumeTiming();
        
        // Batch operations with transient - O(1) each, one O(depth) commit
        for (int i = 0; i < num_ops; ++i) {
            tz.append_child(children[i]);
        }
        
        auto result = tz.commit();
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations() * num_ops);
    state.SetLabel("TRANSIENT");
}

static void BM_TransientVsImmutable_Regular(benchmark::State& state) {
    int num_ops = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(100, 1, node_counter);  // DEEP linear tree - immutable will suffer!
    
    // Pre-create children to isolate data structure costs
    std::vector<immer::box<TransientNode>> children;
    children.reserve(num_ops);
    for (int i = 0; i < num_ops; ++i) {
        children.push_back(zipper::NodeModel<TransientNode>::make(
            TransientNode{4000 + i, i, {}}
        ));
    }
    
    for (auto _ : state) {
        zipper::Zipper<TransientNode> z{tree};
        
        // Navigate to deep position (depth ~80)
        for (int i = 0; i < 80 && !z.focus().children_.empty(); ++i) {
            z = z.down(0);
        }
        
        // Same operations with regular zipper - O(depth) PER OPERATION!
        for (int i = 0; i < num_ops; ++i) {
            z = z.insert_child(children[i]);
        }
        
        benchmark::DoNotOptimize(z);
    }
    
    state.SetItemsProcessed(state.iterations() * num_ops);
    state.SetLabel("IMMUTABLE");
}

// Memory efficiency comparison
static void BM_MemoryEfficiency_Transient(benchmark::State& state) {
    int tree_depth = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(tree_depth, 2, node_counter);
    
    for (auto _ : state) {
        std::vector<zipper::TransientZipper<zipper::Zipper<TransientNode>>> versions;
        
        // Create many transient versions
        for (int i = 0; i < 10; ++i) {
            zipper::Zipper<TransientNode> z{tree};
            zipper::TransientZipper<zipper::Zipper<TransientNode>> tz(z);
            tz.modify([i](const TransientNode& n) {
                return TransientNode{n.id, i * 100, n.children_};
            });
            versions.push_back(std::move(tz));
        }
        
        // All share same underlying tree until commit
        benchmark::DoNotOptimize(versions);
    }
    
    state.SetItemsProcessed(state.iterations() * 10);
    state.SetLabel("TRANSIENT_VERSIONS");
}

static void BM_MemoryEfficiency_Regular(benchmark::State& state) {
    int tree_depth = state.range(0);
    int node_counter = 0;
    auto tree = build_tree(tree_depth, 2, node_counter);
    
    for (auto _ : state) {
        std::vector<zipper::Zipper<TransientNode>> versions;
        
        // Create many immutable versions
        for (int i = 0; i < 10; ++i) {
            zipper::Zipper<TransientNode> z{tree};
            auto modified = z.modify_focus([i](const TransientNode& n) {
                return TransientNode{n.id, i * 100, n.children_};
            });
            versions.push_back(modified);
        }
        
        // Each has its own tree structure
        benchmark::DoNotOptimize(versions);
    }
    
    state.SetItemsProcessed(state.iterations() * 10);
    state.SetLabel("IMMUTABLE_VERSIONS");
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// LeafPatch append operations
BENCHMARK(BM_TransientAppend)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)->Arg(1000)
    ;

// Micro-beam speculation (Calibrate's pattern)
BENCHMARK(BM_TransientSpeculation)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(200)
    ->Unit(benchmark::kMicrosecond)
    ;

// SpineTxn navigation
BENCHMARK(BM_TransientNavigation)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(18)->Arg(20)  // Safe depths for binary trees (2^20 = ~1M nodes)
    ;

// Mode promotion
BENCHMARK(BM_TransientPromotion)
    ->Arg(20)->Arg(50)->Arg(100)->Arg(200)
    ;

// Batch operations
BENCHMARK(BM_TransientBatch)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)->Arg(1000)
    ;

// Commit performance
BENCHMARK(BM_TransientCommit)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)->Arg(1000)
    ;

// Transient vs Immutable comparison
BENCHMARK(BM_TransientVsImmutable_Transient)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)
    ;

BENCHMARK(BM_TransientVsImmutable_Regular)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)
    ;

// Memory efficiency comparison
BENCHMARK(BM_MemoryEfficiency_Transient)
    ->Arg(5)->Arg(10)->Arg(15)
    ;

BENCHMARK(BM_MemoryEfficiency_Regular)
    ->Arg(5)->Arg(10)->Arg(15)
    ;

BENCHMARK_MAIN();