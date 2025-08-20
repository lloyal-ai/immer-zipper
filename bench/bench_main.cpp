// Main Benchmark Suite for immer-zipper
// Combines all benchmark categories into a single executable

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <zipper/core/traits.hpp>
#include <random>
#include <unordered_set>
#include <queue>
#include <sstream>
#include <cmath>

// ============================================================================
// Unified Test Node Type
// ============================================================================

struct BenchNode {
    int id;
    int value;
    std::string label;
    immer::vector<immer::box<BenchNode>> children_;
    
    immer::vector<immer::box<BenchNode>> children() const { return children_; }
    BenchNode with_children(immer::vector<immer::box<BenchNode>> ch) const {
        return BenchNode{id, value, label, std::move(ch)};
    }
    
    bool operator==(const BenchNode& other) const {
        return id == other.id && value == other.value && 
               label == other.label && children_ == other.children_;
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
    auto current = zipper::NodeModel<BenchNode>::make(
        BenchNode{depth, depth * 100, "leaf", {}}
    );
    
    for (int d = depth - 1; d >= 0; --d) {
        current = zipper::NodeModel<BenchNode>::make(
            BenchNode{d, d * 100, "node", {current}}
        );
    }
    
    return current;
}

immer::box<BenchNode> build_balanced_tree(int depth, int branching) {
    static int node_counter = 0;
    
    if (depth <= 0) {
        return zipper::NodeModel<BenchNode>::make(
            BenchNode{node_counter++, node_counter * 10, "leaf", {}}
        );
    }
    
    immer::vector<immer::box<BenchNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_balanced_tree(depth - 1, branching);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<BenchNode>::make(
        BenchNode{node_counter++, node_counter * 10, "branch", children}
    );
}

// ============================================================================
// NAVIGATION BENCHMARKS
// ============================================================================

static void BM_Navigate_Down(benchmark::State& state) {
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
    state.SetLabel("LINEAR_TREE");
}

static void BM_Navigate_Up(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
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
}

static void BM_Navigate_Siblings(benchmark::State& state) {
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
    
    auto tree = build_balanced_tree(depth, width);
    zipper::Zipper<BenchNode> z{tree};
    
    auto at_first = z.down(0);
    
    for (auto _ : state) {
        auto current = at_first;
        
        for (int i = 1; i < width; ++i) {
            current = current.right();
            benchmark::DoNotOptimize(current);
        }
        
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
}

// ============================================================================
// MODIFICATION BENCHMARKS
// ============================================================================

static void BM_Modify_Focus(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_balanced_tree(depth, 2);
    zipper::Zipper<BenchNode> z{tree};
    
    auto at_middle = z;
    for (int i = 0; i < depth / 2; ++i) {
        if (!at_middle.focus().children_.empty()) {
            at_middle = at_middle.down(0);
        }
    }
    
    int counter = 0;
    for (auto _ : state) {
        auto modified = at_middle.modify_focus([&counter](const BenchNode& n) {
            return BenchNode{n.id, n.value + counter++, n.label, n.children_};
        });
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
    
    // Add context label
    if (depth >= 20) {
        state.SetLabel("BINARY_TREE_1M_NODES");
    } else {
        state.SetLabel("BINARY_TREE");
    }
}

static void BM_Modify_DeepRebuild(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    auto at_deepest = z;
    for (int i = 0; i < depth; ++i) {
        at_deepest = at_deepest.down(0);
    }
    
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, n.value + 1, n.label, n.children_};
        });
        
        auto root = modified.root();
        benchmark::DoNotOptimize(root);
    }
    
    state.SetItemsProcessed(state.iterations());
}

static void BM_Modify_InsertChild(benchmark::State& state) {
    int initial_children = state.range(0);
    
    // Build a single-level tree with initial_children nodes
    // (root with N children, no grandchildren)
    immer::vector<immer::box<BenchNode>> children;
    for (int i = 0; i < initial_children; ++i) {
        children = children.push_back(
            zipper::NodeModel<BenchNode>::make(
                BenchNode{i, i * 10, "child", {}}
            )
        );
    }
    auto tree = zipper::NodeModel<BenchNode>::make(
        BenchNode{-1, 0, "root", children}
    );
    zipper::Zipper<BenchNode> z{tree};
    
    int node_counter = 10000;
    for (auto _ : state) {
        auto new_child = zipper::NodeModel<BenchNode>::make(
            BenchNode{node_counter++, node_counter * 10, "new", {}}
        );
        
        auto modified = z.insert_child(initial_children / 2, new_child);
        benchmark::DoNotOptimize(modified);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// STRUCTURAL SHARING BENCHMARKS
// ============================================================================

size_t count_unique_nodes(const immer::box<BenchNode>& root) {
    std::unordered_set<const BenchNode*> visited;
    std::queue<immer::box<BenchNode>> queue;
    queue.push(root);
    
    while (!queue.empty()) {
        auto node = queue.front();
        queue.pop();
        
        const BenchNode* ptr = &node.get();
        if (visited.insert(ptr).second) {
            for (const auto& child : node->children_) {
                queue.push(child);
            }
        }
    }
    
    return visited.size();
}

static void BM_Sharing_SingleMod(benchmark::State& state) {
    int depth = state.range(0);
    auto original = build_balanced_tree(depth, 3);
    zipper::Zipper<BenchNode> z{original};
    
    auto at_leaf = z;
    while (!at_leaf.focus().children_.empty()) {
        at_leaf = at_leaf.down(0);
    }
    
    for (auto _ : state) {
        auto modified = at_leaf.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, n.value + 1, n.label, n.children_};
        });
        
        auto original_count = count_unique_nodes(original);
        auto modified_count = count_unique_nodes(modified.root());
        
        benchmark::DoNotOptimize(modified_count);
        
        state.counters["original_nodes"] = original_count;
        state.counters["modified_nodes"] = modified_count;
        state.counters["new_nodes"] = depth + 1;  // Path to root
    }
}

static void BM_Sharing_CopyOnWrite(benchmark::State& state) {
    int tree_size = state.range(0);
    auto original = build_balanced_tree(tree_size, 2);
    
    for (auto _ : state) {
        zipper::Zipper<BenchNode> z1{original};
        zipper::Zipper<BenchNode> z2{original};
        zipper::Zipper<BenchNode> z3{original};
        
        auto m1 = z1.down(0).modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, 1111, n.label, n.children_};
        });
        
        auto m2 = z2.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, 2222, n.label, n.children_};
        });
        
        auto m3 = z3.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, 3333, n.label, n.children_};
        });
        
        benchmark::DoNotOptimize(m1);
        benchmark::DoNotOptimize(m2);
        benchmark::DoNotOptimize(m3);
    }
    
    state.SetItemsProcessed(state.iterations() * 3);
}

// ============================================================================
// DEEP TREE BENCHMARKS
// ============================================================================

static void BM_Deep_Navigation(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        
        for (int i = 0; i < depth; ++i) {
            current = current.down(0);
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * depth);
    state.SetComplexityN(depth);
}

static void BM_Deep_Modification(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_linear_tree(depth);
    zipper::Zipper<BenchNode> z{tree};
    
    auto at_deepest = z;
    for (int i = 0; i < depth; ++i) {
        at_deepest = at_deepest.down(0);
    }
    
    for (auto _ : state) {
        auto modified = at_deepest.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, n.value + 1, n.label, n.children_};
        });
        
        auto root = modified.root();
        benchmark::DoNotOptimize(root);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.SetComplexityN(depth);
}

// ============================================================================
// COMPLEX TREE BENCHMARKS
// ============================================================================

immer::box<BenchNode> build_complex_tree(int depth, int avg_children) {
    static int node_counter = 0;
    static std::mt19937 gen(42);
    std::uniform_int_distribution<> child_dist(1, avg_children * 2);
    
    if (depth <= 0) {
        return zipper::NodeModel<BenchNode>::make(
            BenchNode{node_counter++, node_counter * 10, "leaf", {}}
        );
    }
    
    immer::vector<immer::box<BenchNode>> children;
    int num_children = child_dist(gen);
    
    for (int i = 0; i < num_children; ++i) {
        auto child = build_complex_tree(depth - 1, avg_children);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<BenchNode>::make(
        BenchNode{node_counter++, node_counter * 10, "branch", children}
    );
}

static void BM_Complex_Navigation(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_complex_tree(depth, 3);
    zipper::Zipper<BenchNode> z{tree};
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> move_dist(0, 3);
    
    for (auto _ : state) {
        auto current = z;
        
        for (int op = 0; op < 50; ++op) {
            int move = move_dist(gen);
            
            switch (move) {
                case 0:
                    if (!current.focus().children_.empty()) {
                        current = current.down(op % current.focus().children_.size());
                    }
                    break;
                    
                case 1:
                    if (current.depth() > 0) {
                        current = current.up();
                    }
                    break;
                    
                case 2:
                    // Try to go to next sibling
                    {
                        auto temp = current.right();
                        if (temp.depth() == current.depth()) {  // Successfully moved
                            current = temp;
                        }
                    }
                    break;
                    
                case 3:
                    // Try to go to previous sibling
                    {
                        auto temp = current.left();
                        if (temp.depth() == current.depth()) {  // Successfully moved
                            current = temp;
                        }
                    }
                    break;
            }
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * 50);
}

static void BM_Complex_BatchUpdate(benchmark::State& state) {
    int num_updates = state.range(0);
    auto tree = build_complex_tree(4, 4);
    
    for (auto _ : state) {
        zipper::Zipper<BenchNode> z{tree};
        
        for (int i = 0; i < num_updates; ++i) {
            auto current = z;
            int nav_depth = (i % 3) + 1;
            
            for (int d = 0; d < nav_depth; ++d) {
                if (!current.focus().children_.empty()) {
                    current = current.down(i % current.focus().children_.size());
                }
            }
            
            if (i % 2 == 0) {
                z = current.modify_focus([i](const BenchNode& n) {
                    return BenchNode{n.id, i * 100, n.label, n.children_};
                });
            } else {
                auto new_child = zipper::NodeModel<BenchNode>::make(
                    BenchNode{5000 + i, i * 10, "new", {}}
                );
                z = current.insert_child(new_child);  // Insert at end
            }
        }
        
        benchmark::DoNotOptimize(z);
    }
    
    state.SetItemsProcessed(state.iterations() * num_updates);
}

// ============================================================================
// SUMMARY BENCHMARK
// ============================================================================

static void BM_Summary_AllOperations(benchmark::State& state) {
    int tree_size = state.range(0);
    auto tree = build_balanced_tree(tree_size, 3);
    
    for (auto _ : state) {
        zipper::Zipper<BenchNode> z{tree};
        
        // Navigate down
        auto current = z;
        for (int i = 0; i < tree_size / 2; ++i) {
            if (!current.focus().children_.empty()) {
                current = current.down(0);
            }
        }
        
        // Modify
        current = current.modify_focus([](const BenchNode& n) {
            return BenchNode{n.id, 999, n.label, n.children_};
        });
        
        // Navigate siblings
        // Try to navigate to sibling
        {
            auto temp = current.right();
            if (temp.depth() == current.depth()) {
                current = temp;
            }
        }
        
        // Insert child
        auto new_child = zipper::NodeModel<BenchNode>::make(
            BenchNode{9999, 9999, "inserted", {}}
        );
        current = current.insert_child(new_child);  // Insert at end
        
        // Navigate up
        while (current.depth() > 1) {
            current = current.up();
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// Register All Benchmarks - Configured for M2 16GB
// ============================================================================

// NAVIGATION Suite - LINEAR Trees (safe for extreme depths)
BENCHMARK(BM_Navigate_Down)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000);

BENCHMARK(BM_Navigate_Up)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000);

// NAVIGATION Suite - WIDE Trees
BENCHMARK(BM_Navigate_Siblings)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)->Arg(1000);

// MODIFICATION Suite - BINARY Trees (safe depths)
BENCHMARK(BM_Modify_Focus)
    ->Arg(5)->Arg(10)->Arg(15)->Arg(18)->Arg(20);  // Depth 20 = 1M nodes

// MODIFICATION Suite - LINEAR Trees (extreme depths)
BENCHMARK(BM_Modify_DeepRebuild)
    ->Arg(100)->Arg(1000)->Arg(10000);

// CHILD Operations
BENCHMARK(BM_Modify_InsertChild)
    ->Arg(5)->Arg(10)->Arg(50)->Arg(100)->Arg(1000);

// STRUCTURAL SHARING Suite
BENCHMARK(BM_Sharing_SingleMod)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10);

BENCHMARK(BM_Sharing_CopyOnWrite)
    ->Arg(3)->Arg(5)->Arg(7)->Arg(10);

// DEEP TREE Suite - LINEAR (safe for 100k+ depths with sufficient stack)
// Note: Depth 100k may segfault with default 8MB stack due to recursive destruction
// Set ulimit -s 65536 or compile with -DZIPPER_USE_GC_MEMORY=1 for extreme depths
BENCHMARK(BM_Deep_Navigation)
    ->Arg(100)->Arg(1000)->Arg(10000)
    // ->Arg(100000)  // Uncomment only with increased stack or GC memory
    ->Complexity(benchmark::oN);

BENCHMARK(BM_Deep_Modification)
    ->Arg(100)->Arg(1000)->Arg(10000)
    ->Complexity(benchmark::oN);

// COMPLEX TREE Suite - Real-world patterns
BENCHMARK(BM_Complex_Navigation)
    ->Arg(4)->Arg(6)->Arg(8)->Arg(10);

BENCHMARK(BM_Complex_BatchUpdate)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500);

// SUMMARY - All operations
BENCHMARK(BM_Summary_AllOperations)
    ->Arg(4)->Arg(6)->Arg(8)->Arg(10);

BENCHMARK_MAIN();