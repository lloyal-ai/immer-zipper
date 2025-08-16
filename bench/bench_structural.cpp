// Structural Sharing Performance Benchmarks for immer-zipper
// Tests: Memory efficiency, sharing percentage, copy-on-write performance

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <zipper/core/traits.hpp>
#include <unordered_set>
#include <queue>

// ============================================================================
// Test Node Type with ID tracking
// ============================================================================

struct ShareNode {
    int id;
    int value;
    immer::vector<immer::box<ShareNode>> children_;
    
    immer::vector<immer::box<ShareNode>> children() const { return children_; }
    ShareNode with_children(immer::vector<immer::box<ShareNode>> ch) const {
        return ShareNode{id, value, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<ShareNode> {
    using handle = immer::box<ShareNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(ShareNode v) {
        return immer::box<ShareNode>{std::move(v)};
    }
};

// ============================================================================
// Sharing Analysis Utilities
// ============================================================================

struct SharingStats {
    size_t total_nodes = 0;
    size_t shared_nodes = 0;
    size_t unique_nodes = 0;
    double sharing_percentage = 0.0;
};

// Count unique node pointers in a tree
size_t count_unique_nodes(const immer::box<ShareNode>& root) {
    std::unordered_set<const ShareNode*> visited;
    std::queue<immer::box<ShareNode>> queue;
    queue.push(root);
    
    while (!queue.empty()) {
        auto node = queue.front();
        queue.pop();
        
        const ShareNode* ptr = &node.get();
        if (visited.insert(ptr).second) {
            for (const auto& child : node->children_) {
                queue.push(child);
            }
        }
    }
    
    return visited.size();
}

// Compare two trees and calculate sharing
SharingStats analyze_sharing(const immer::box<ShareNode>& original,
                            const immer::box<ShareNode>& modified) {
    SharingStats stats;
    
    std::unordered_set<const ShareNode*> original_nodes;
    std::unordered_set<const ShareNode*> modified_nodes;
    
    // Collect all node pointers from original tree
    std::queue<immer::box<ShareNode>> queue;
    queue.push(original);
    
    while (!queue.empty()) {
        auto node = queue.front();
        queue.pop();
        
        const ShareNode* ptr = &node.get();
        if (original_nodes.insert(ptr).second) {
            for (const auto& child : node->children_) {
                queue.push(child);
            }
        }
    }
    
    // Collect all node pointers from modified tree and check sharing
    queue.push(modified);
    
    while (!queue.empty()) {
        auto node = queue.front();
        queue.pop();
        
        const ShareNode* ptr = &node.get();
        if (modified_nodes.insert(ptr).second) {
            stats.total_nodes++;
            
            if (original_nodes.count(ptr) > 0) {
                stats.shared_nodes++;
            } else {
                stats.unique_nodes++;
            }
            
            for (const auto& child : node->children_) {
                queue.push(child);
            }
        }
    }
    
    stats.sharing_percentage = (stats.shared_nodes * 100.0) / stats.total_nodes;
    return stats;
}

// ============================================================================
// Tree Builders
// ============================================================================

immer::box<ShareNode> build_balanced_tree(int depth, int branching, int& node_counter) {
    if (depth <= 0) {
        return zipper::NodeModel<ShareNode>::make(
            ShareNode{node_counter++, node_counter * 10, {}}
        );
    }
    
    immer::vector<immer::box<ShareNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_balanced_tree(depth - 1, branching, node_counter);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<ShareNode>::make(
        ShareNode{node_counter++, node_counter * 10, children}
    );
}

// ============================================================================
// Structural Sharing Benchmarks
// ============================================================================

// Benchmark sharing percentage after single modification
static void BM_SharingSingleModification(benchmark::State& state) {
    int depth = state.range(0);
    int node_counter = 0;
    auto original = build_balanced_tree(depth, 3, node_counter);
    zipper::Zipper<ShareNode> z{original};
    
    // Navigate to a leaf node
    auto at_leaf = z;
    while (!at_leaf.focus().children_.empty()) {
        at_leaf = at_leaf.down(0);
    }
    
    for (auto _ : state) {
        auto modified = at_leaf.modify_focus([](const ShareNode& n) {
            return ShareNode{n.id, n.value + 1, n.children_};
        });
        
        auto stats = analyze_sharing(original, modified.root());
        benchmark::DoNotOptimize(stats);
        
        state.counters["sharing_pct"] = stats.sharing_percentage;
        state.counters["shared_nodes"] = stats.shared_nodes;
        state.counters["new_nodes"] = stats.unique_nodes;
    }
}

// Benchmark sharing with multiple modifications at different depths
static void BM_SharingMultipleModifications(benchmark::State& state) {
    int num_mods = state.range(0);
    int node_counter = 0;
    auto original = build_balanced_tree(5, 3, node_counter);  // Fixed depth 5
    
    for (auto _ : state) {
        zipper::Zipper<ShareNode> z{original};
        
        // Perform multiple modifications at different locations
        for (int i = 0; i < num_mods; ++i) {
            // Navigate to different positions based on i
            auto current = z;
            int nav_steps = i % 3;
            for (int j = 0; j < nav_steps; ++j) {
                if (!current.focus().children_.empty()) {
                    current = current.down(i % current.focus().children_.size());
                }
            }
            
            z = current.modify_focus([i](const ShareNode& n) {
                return ShareNode{n.id, n.value + i, n.children_};
            });
        }
        
        auto stats = analyze_sharing(original, z.root());
        benchmark::DoNotOptimize(stats);
        
        state.counters["sharing_pct"] = stats.sharing_percentage;
        state.counters["shared_nodes"] = stats.shared_nodes;
        state.counters["new_nodes"] = stats.unique_nodes;
    }
}

// Benchmark copy-on-write performance
static void BM_CopyOnWrite(benchmark::State& state) {
    int tree_size = state.range(0);
    int node_counter = 0;
    auto original = build_balanced_tree(tree_size, 2, node_counter);
    
    for (auto _ : state) {
        // Create multiple independent modifications
        zipper::Zipper<ShareNode> z1{original};
        zipper::Zipper<ShareNode> z2{original};
        zipper::Zipper<ShareNode> z3{original};
        
        // Each modifies a different part
        auto m1 = z1.down(0).modify_focus([](const ShareNode& n) {
            return ShareNode{n.id, 1111, n.children_};
        });
        
        auto m2 = z2.down(std::min(1, (int)z2.focus().children_.size() - 1))
            .modify_focus([](const ShareNode& n) {
                return ShareNode{n.id, 2222, n.children_};
            });
        
        auto m3 = z3.modify_focus([](const ShareNode& n) {
            return ShareNode{n.id, 3333, n.children_};
        });
        
        benchmark::DoNotOptimize(m1);
        benchmark::DoNotOptimize(m2);
        benchmark::DoNotOptimize(m3);
    }
    
    state.SetItemsProcessed(state.iterations() * 3);
}

// Benchmark structural hash comparison
static void BM_StructuralHash(benchmark::State& state) {
    int tree_size = state.range(0);
    int node_counter = 0;
    auto tree = build_balanced_tree(tree_size, 3, node_counter);
    
    using Traits = zipper::NodeTraits<ShareNode>;
    
    for (auto _ : state) {
        auto hash = Traits::get_structural_hash(tree.get());
        benchmark::DoNotOptimize(hash);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetLabel("hashes/sec");
}

// Benchmark memory efficiency of bulk operations
static void BM_BulkOperationSharing(benchmark::State& state) {
    int num_operations = state.range(0);
    int node_counter = 0;
    auto original = build_balanced_tree(4, 4, node_counter);  // 4x4 tree
    
    for (auto _ : state) {
        state.PauseTiming();
        std::vector<zipper::Zipper<ShareNode>> versions;
        versions.reserve(num_operations);
        state.ResumeTiming();
        
        zipper::Zipper<ShareNode> current{original};
        
        // Create many versions with small modifications
        for (int i = 0; i < num_operations; ++i) {
            // Navigate to different leaf each time
            auto at_pos = current;
            int path = i % 16;  // 16 possible paths in 4x4 tree depth 2
            
            if (!at_pos.focus().children_.empty()) {
                at_pos = at_pos.down(path % at_pos.focus().children_.size());
                if (!at_pos.focus().children_.empty()) {
                    at_pos = at_pos.down(path / 4 % at_pos.focus().children_.size());
                }
            }
            
            current = at_pos.modify_focus([i](const ShareNode& n) {
                return ShareNode{n.id, n.value + i, n.children_};
            });
            
            versions.push_back(current);
        }
        
        benchmark::DoNotOptimize(versions);
        
        // Calculate average sharing across all versions
        double total_sharing = 0;
        for (size_t i = 1; i < versions.size(); ++i) {
            auto stats = analyze_sharing(versions[0].root(), versions[i].root());
            total_sharing += stats.sharing_percentage;
        }
        
        state.counters["avg_sharing_pct"] = total_sharing / (versions.size() - 1);
    }
}

// Benchmark parallel modification scenarios
static void BM_ParallelModifications(benchmark::State& state) {
    int tree_depth = state.range(0);
    int node_counter = 0;
    auto original = build_balanced_tree(tree_depth, 2, node_counter);
    
    for (auto _ : state) {
        // Simulate parallel modifications to same tree
        std::vector<zipper::Zipper<ShareNode>> workers;
        
        // 4 "workers" modifying different branches
        for (int worker = 0; worker < 4; ++worker) {
            zipper::Zipper<ShareNode> z{original};
            
            // Each worker modifies a different subtree
            if (!z.focus().children_.empty()) {
                auto at_branch = z.down(worker % z.focus().children_.size());
                
                // Make 5 modifications in that subtree
                for (int mod = 0; mod < 5; ++mod) {
                    at_branch = at_branch.modify_focus([worker, mod](const ShareNode& n) {
                        return ShareNode{n.id, worker * 1000 + mod, n.children_};
                    });
                    
                    if (!at_branch.focus().children_.empty()) {
                        at_branch = at_branch.down(mod % at_branch.focus().children_.size());
                    }
                }
                
                workers.push_back(at_branch);
            }
        }
        
        benchmark::DoNotOptimize(workers);
        
        // Analyze sharing between workers
        if (workers.size() >= 2) {
            auto stats = analyze_sharing(workers[0].root(), workers[1].root());
            state.counters["inter_worker_sharing"] = stats.sharing_percentage;
        }
    }
}

// Benchmark node reuse in rebuild operations
static void BM_RebuildNodeReuse(benchmark::State& state) {
    int depth = state.range(0);
    int node_counter = 0;
    auto tree = build_balanced_tree(depth, 2, node_counter);
    zipper::Zipper<ShareNode> z{tree};
    
    // Navigate to middle depth
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    for (auto _ : state) {
        // Modify and rebuild
        auto modified = at_middle.modify_focus([](const ShareNode& n) {
            return ShareNode{n.id, n.value + 1, n.children_};
        });
        
        // Force rebuild by accessing root
        auto new_root = modified.root();
        
        // Measure nodes reused
        auto stats = analyze_sharing(tree, new_root);
        benchmark::DoNotOptimize(stats);
        
        state.counters["reuse_pct"] = stats.sharing_percentage;
    }
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// Single modification sharing (balanced trees, safe depths)
BENCHMARK(BM_SharingSingleModification)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10)
    ;

// Multiple modifications (number of mods)
BENCHMARK(BM_SharingMultipleModifications)
    ->Arg(1)->Arg(5)->Arg(10)->Arg(20)->Arg(50)
    ;

// Copy-on-write (binary trees, safe depths)
BENCHMARK(BM_CopyOnWrite)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10)
    ;

// Structural hash (balanced trees)
BENCHMARK(BM_StructuralHash)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10)->Arg(12)
    ;

// Bulk operations (number of operations)
BENCHMARK(BM_BulkOperationSharing)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)
    ;

// Parallel modifications (binary trees)
BENCHMARK(BM_ParallelModifications)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10)
    ;

// Rebuild node reuse (tree depth)
BENCHMARK(BM_RebuildNodeReuse)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(20)
    ;

BENCHMARK_MAIN();