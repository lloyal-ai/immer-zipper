// Complex Tree Performance Benchmarks for immer-zipper
// Tests: Dense hierarchies, multiple siblings, real-world patterns

#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>
#include <random>
#include <sstream>
#include <functional>

// ============================================================================
// Test Node Type
// ============================================================================

struct ComplexNode {
    std::string id;
    int value;
    immer::vector<immer::box<ComplexNode>> children_;
    
    immer::vector<immer::box<ComplexNode>> children() const { return children_; }
    ComplexNode with_children(immer::vector<immer::box<ComplexNode>> ch) const {
        return ComplexNode{id, value, std::move(ch)};
    }
};

template<>
struct zipper::NodeModel<ComplexNode> {
    using handle = immer::box<ComplexNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(ComplexNode v) {
        return immer::box<ComplexNode>{std::move(v)};
    }
};

// ============================================================================
// Complex Tree Builders
// ============================================================================

// Build a tree resembling a file system hierarchy
immer::box<ComplexNode> build_filesystem_tree(int depth, int files_per_dir) {
    static int node_counter = 0;
    
    if (depth <= 0) {
        // Leaf file
        std::stringstream ss;
        ss << "file_" << node_counter++;
        return zipper::NodeModel<ComplexNode>::make(
            ComplexNode{ss.str(), node_counter * 10, {}}
        );
    }
    
    immer::vector<immer::box<ComplexNode>> children;
    
    // Add subdirectories (recursive)
    int num_subdirs = (depth > 2) ? 2 : 4;  // Fewer subdirs at deeper levels
    for (int i = 0; i < num_subdirs; ++i) {
        std::stringstream ss;
        ss << "dir_" << depth << "_" << i;
        auto subdir = build_filesystem_tree(depth - 1, files_per_dir);
        children = children.push_back(subdir);
    }
    
    // Add files (leaves)
    for (int i = 0; i < files_per_dir; ++i) {
        std::stringstream ss;
        ss << "file_" << node_counter++;
        auto file = zipper::NodeModel<ComplexNode>::make(
            ComplexNode{ss.str(), node_counter * 10, {}}
        );
        children = children.push_back(file);
    }
    
    std::stringstream ss;
    ss << "root_" << depth;
    return zipper::NodeModel<ComplexNode>::make(
        ComplexNode{ss.str(), depth * 1000, children}
    );
}

// Build a tree resembling a DOM/UI component hierarchy
immer::box<ComplexNode> build_ui_tree(int depth, int avg_children) {
    static const std::vector<std::string> component_types = {
        "div", "span", "button", "input", "list", "item", "header", "footer"
    };
    static int component_counter = 0;
    static std::mt19937 gen(42);
    std::uniform_int_distribution<> type_dist(0, component_types.size() - 1);
    std::uniform_int_distribution<> child_dist(1, avg_children * 2);
    
    if (depth <= 0) {
        return zipper::NodeModel<ComplexNode>::make(
            ComplexNode{component_types[type_dist(gen)], component_counter++, {}}
        );
    }
    
    immer::vector<immer::box<ComplexNode>> children;
    int num_children = (depth == 1) ? 0 : child_dist(gen);
    
    for (int i = 0; i < num_children; ++i) {
        auto child = build_ui_tree(depth - 1, avg_children);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<ComplexNode>::make(
        ComplexNode{component_types[type_dist(gen)], component_counter++, children}
    );
}

// Build an organization chart tree
immer::box<ComplexNode> build_org_tree(int levels, int reports_per_manager) {
    if (levels <= 0) {
        return zipper::NodeModel<ComplexNode>::make(
            ComplexNode{"employee", levels * 100, {}}
        );
    }
    
    immer::vector<immer::box<ComplexNode>> reports;
    for (int i = 0; i < reports_per_manager; ++i) {
        auto report = build_org_tree(levels - 1, reports_per_manager);
        reports = reports.push_back(report);
    }
    
    return zipper::NodeModel<ComplexNode>::make(
        ComplexNode{"manager", levels * 1000, reports}
    );
}

// ============================================================================
// Complex Navigation Benchmarks
// ============================================================================

// Benchmark navigating a filesystem-like tree
static void BM_NavigateFilesystem(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_filesystem_tree(depth, 5);
    zipper::Zipper<ComplexNode> z{tree};
    
    for (auto _ : state) {
        auto current = z;
        int operations = 0;
        
        // Simulate browsing through directories
        for (int level = 0; level < depth; ++level) {
            if (!current.focus().children_.empty()) {
                // Enter first subdirectory
                current = current.down(0);
                operations++;
                
                // Browse siblings (other dirs and files)
                auto current_idx = current.breadcrumbs().empty() ? 0 : current.breadcrumbs().back().idx;
                auto parent_child_count = current.breadcrumbs().empty() ? 
                    current.focus().children_.size() : 
                    current.up().focus().children_.size();
                for (int i = 0; i < 3 && current_idx < parent_child_count - 1; ++i) {
                    current = current.right();
                    operations++;
                }
            }
        }
        
        // Navigate back up
        while (current.depth() > 0) {
            current = current.up();
            operations++;
        }
        
        benchmark::DoNotOptimize(current);
        state.counters["nav_ops"] = operations;
    }
    
    state.SetItemsProcessed(state.iterations());
}

// Benchmark navigating a UI component tree
static void BM_NavigateUITree(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_ui_tree(depth, 4);
    zipper::Zipper<ComplexNode> z{tree};
    
    std::mt19937 gen(42);
    std::uniform_int_distribution<> move_dist(0, 3);
    
    for (auto _ : state) {
        auto current = z;
        
        // Simulate UI traversal (e.g., for rendering or event handling)
        for (int op = 0; op < 50; ++op) {
            int move = move_dist(gen);
            
            switch (move) {
                case 0:  // Go deeper
                    if (!current.focus().children_.empty()) {
                        int child_idx = op % current.focus().children_.size();
                        current = current.down(child_idx);
                    }
                    break;
                    
                case 1:  // Go up
                    if (current.depth() > 0) {
                        current = current.up();
                    }
                    break;
                    
                case 2:  // Next sibling
                    {
                        auto idx = current.breadcrumbs().empty() ? 0 : current.breadcrumbs().back().idx;
                        auto count = current.breadcrumbs().empty() ?
                            current.focus().children_.size() :
                            current.up().focus().children_.size();
                        if (idx < count - 1) {
                            current = current.right();
                        }
                    }
                    break;
                    
                case 3:  // Previous sibling
                    {
                        auto idx = current.breadcrumbs().empty() ? 0 : current.breadcrumbs().back().idx;
                        if (idx > 0) {
                            current = current.left();
                        }
                    }
                    break;
            }
        }
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations() * 50);
}

// ============================================================================
// Complex Modification Benchmarks
// ============================================================================

// Benchmark batch updates in filesystem tree
static void BM_FilesystemBatchUpdate(benchmark::State& state) {
    int num_updates = state.range(0);
    auto tree = build_filesystem_tree(4, 5);
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{tree};
        
        // Simulate batch file operations
        for (int i = 0; i < num_updates; ++i) {
            // Navigate to a specific location
            auto current = z;
            int nav_depth = (i % 3) + 1;
            
            for (int d = 0; d < nav_depth; ++d) {
                if (!current.focus().children_.empty()) {
                    current = current.down(i % current.focus().children_.size());
                }
            }
            
            // Perform operation
            if (i % 3 == 0) {
                // Add file
                auto new_file = zipper::NodeModel<ComplexNode>::make(
                    ComplexNode{"new_file", i * 10, {}}
                );
                z = current.insert_child(new_file);
            } else if (i % 3 == 1) {
                // Modify metadata
                z = current.modify_focus([i](const ComplexNode& n) {
                    return ComplexNode{n.id, i * 100, n.children_};
                });
            } else {
                // Remove file (if safe)
                if (current.focus().children_.size() > 2) {
                    z = current.remove_child(0);
                }
            }
        }
        
        benchmark::DoNotOptimize(z);
    }
    
    state.SetItemsProcessed(state.iterations() * num_updates);
}

// Benchmark UI tree updates (e.g., React-like reconciliation)
static void BM_UITreeReconciliation(benchmark::State& state) {
    int tree_size = state.range(0);
    auto old_tree = build_ui_tree(tree_size, 3);
    auto new_tree = build_ui_tree(tree_size, 3);  // Slightly different tree
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{old_tree};
        
        // Simulate reconciliation process
        std::vector<zipper::Zipper<ComplexNode>> work_queue;
        work_queue.push_back(z);
        
        int updates = 0;
        while (!work_queue.empty() && updates < 20) {
            auto current = work_queue.back();
            work_queue.pop_back();
            
            // Check if update needed (simplified)
            if (current.focus().value % 3 == 0) {
                current = current.modify_focus([](const ComplexNode& n) {
                    return ComplexNode{n.id + "_updated", n.value + 1, n.children_};
                });
                updates++;
            }
            
            // Add children to work queue
            for (size_t i = 0; i < current.focus().children_.size() && work_queue.size() < 50; ++i) {
                work_queue.push_back(current.down(i));
            }
        }
        
        benchmark::DoNotOptimize(work_queue);
        state.counters["updates"] = updates;
    }
}

// ============================================================================
// Real-world Pattern Benchmarks
// ============================================================================

// Benchmark organization chart operations
static void BM_OrgChartRestructure(benchmark::State& state) {
    int org_levels = state.range(0);
    auto org = build_org_tree(org_levels, 5);
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{org};
        
        // Simulate organizational restructuring
        // 1. Find a middle manager
        auto manager = z;
        for (int i = 0; i < org_levels / 2; ++i) {
            if (!manager.focus().children_.empty()) {
                manager = manager.down(2 % manager.focus().children_.size());
            }
        }
        
        // 2. Move some reports to different manager
        if (manager.focus().children_.size() > 2) {
            auto report = manager.focus().children_[0];
            manager = manager.remove_child(0);
            
            // Navigate to sibling manager
            {
                auto idx = manager.breadcrumbs().empty() ? 0 : manager.breadcrumbs().back().idx;
                auto count = manager.breadcrumbs().empty() ?
                    manager.focus().children_.size() :
                    manager.up().focus().children_.size();
                if (idx < count - 1) {
                    auto sibling = manager.right();
                    sibling = sibling.insert_child(report);
                }
            }
        }
        
        // 3. Add new report
        auto new_report = zipper::NodeModel<ComplexNode>::make(
            ComplexNode{"new_employee", 500, {}}
        );
        manager = manager.insert_child(new_report);
        
        benchmark::DoNotOptimize(manager);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// Benchmark searching in complex tree
static void BM_ComplexTreeSearch(benchmark::State& state) {
    int tree_depth = state.range(0);
    auto tree = build_filesystem_tree(tree_depth, 10);
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{tree};
        std::vector<zipper::Zipper<ComplexNode>> found;
        std::vector<zipper::Zipper<ComplexNode>> queue;
        queue.push_back(z);
        
        // Breadth-first search for specific nodes
        while (!queue.empty() && found.size() < 10) {
            auto current = queue.front();
            queue.erase(queue.begin());
            
            // Check if this node matches criteria
            if (current.focus().value > 500 && current.focus().value < 2000) {
                found.push_back(current);
            }
            
            // Add children to queue
            for (size_t i = 0; i < current.focus().children_.size(); ++i) {
                queue.push_back(current.down(i));
            }
        }
        
        benchmark::DoNotOptimize(found);
        state.counters["found"] = found.size();
    }
}

// Benchmark tree transformation
static void BM_TreeTransformation(benchmark::State& state) {
    int tree_size = state.range(0);
    auto source = build_ui_tree(tree_size, 3);
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{source};
        
        // Transform tree (e.g., apply styling, filter nodes)
        std::function<zipper::Zipper<ComplexNode>(zipper::Zipper<ComplexNode>)> transform;
        transform = [&transform](zipper::Zipper<ComplexNode> node) {
            // Transform current node
            auto transformed = node.modify_focus([](const ComplexNode& n) {
                return ComplexNode{n.id + "_styled", n.value * 2, n.children_};
            });
            
            // Recursively transform children (simplified - just first 2)
            for (size_t i = 0; i < std::min(size_t(2), transformed.focus().children_.size()); ++i) {
                auto child = transformed.down(i);
                child = transform(child);
                transformed = child.up();
            }
            
            return transformed;
        };
        
        auto result = transform(z);
        benchmark::DoNotOptimize(result);
    }
}

// ============================================================================
// Memory and Sharing Benchmarks
// ============================================================================

// Benchmark memory efficiency with many siblings
static void BM_ManySiblings(benchmark::State& state) {
    int num_siblings = state.range(0);
    
    // Build flat tree with many siblings
    immer::vector<immer::box<ComplexNode>> children;
    for (int i = 0; i < num_siblings; ++i) {
        std::stringstream ss;
        ss << "sibling_" << i;
        auto child = zipper::NodeModel<ComplexNode>::make(
            ComplexNode{ss.str(), i * 10, {}}
        );
        children = children.push_back(child);
    }
    
    auto root = zipper::NodeModel<ComplexNode>::make(
        ComplexNode{"root", 0, children}
    );
    
    for (auto _ : state) {
        zipper::Zipper<ComplexNode> z{root};
        
        // Navigate through all siblings
        auto current = z.down(0);
        for (int i = 1; i < num_siblings; ++i) {
            current = current.right();
        }
        
        // Modify one in the middle
        for (int i = num_siblings - 1; i > num_siblings / 2; --i) {
            current = current.left();
        }
        
        current = current.modify_focus([](const ComplexNode& n) {
            return ComplexNode{n.id, 99999, n.children_};
        });
        
        benchmark::DoNotOptimize(current);
    }
    
    state.SetItemsProcessed(state.iterations());
    state.counters["siblings"] = num_siblings;
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// FILESYSTEM Navigation (realistic depths)
BENCHMARK(BM_NavigateFilesystem)
    ->Arg(3)->Arg(4)->Arg(5)->Arg(6)
    ;

// UI TREE Navigation (component hierarchies)
BENCHMARK(BM_NavigateUITree)
    ->Arg(4)->Arg(6)->Arg(8)->Arg(10)
    ;

// FILESYSTEM Batch Updates (number of operations)
BENCHMARK(BM_FilesystemBatchUpdate)
    ->Arg(10)->Arg(50)->Arg(100)->Arg(500)
    ;

// UI Tree Reconciliation (tree depth)
BENCHMARK(BM_UITreeReconciliation)
    ->Arg(4)->Arg(5)->Arg(6)->Arg(8)
    ;

// ORG CHART Operations (hierarchy levels)
BENCHMARK(BM_OrgChartRestructure)
    ->Arg(3)->Arg(4)->Arg(5)->Arg(6)
    ;

// SEARCH Operations (tree depth)
BENCHMARK(BM_ComplexTreeSearch)
    ->Arg(3)->Arg(4)->Arg(5)->Arg(6)
    ;

// TREE Transformation (depth)
BENCHMARK(BM_TreeTransformation)
    ->Arg(3)->Arg(4)->Arg(5)->Arg(6)
    ;

// MANY SIBLINGS Memory Test
BENCHMARK(BM_ManySiblings)
    ->Arg(10)->Arg(100)->Arg(1000)->Arg(10000)
    ;

BENCHMARK_MAIN();