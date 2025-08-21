// ImmerZipper Facade Performance Benchmarks
// Tests: Session semantics, fork operations, version tracking, structural equality

#include <benchmark/benchmark.h>
#include <zipper/facade/immer_zipper.hpp>  // Use full ImmerZipper facade
#include <random>
#include <thread>
#include <chrono>

// ============================================================================
// Test Node Type with Structural Equality Support
// ============================================================================

struct FacadeNode {
    int id;
    int value;
    std::string label;
    immer::vector<immer::box<FacadeNode>> children_;
    
    immer::vector<immer::box<FacadeNode>> children() const { return children_; }
    FacadeNode with_children(immer::vector<immer::box<FacadeNode>> ch) const {
        return FacadeNode{id, value, label, std::move(ch)};
    }
    
    bool operator==(const FacadeNode& other) const {
        return id == other.id && value == other.value && 
               label == other.label && children_ == other.children_;
    }
    bool operator!=(const FacadeNode& other) const {
        return !(*this == other);
    }
};

// NodeModel specialization
namespace zipper {
template<>
struct NodeModel<FacadeNode> {
    using handle = immer::box<FacadeNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(FacadeNode v) {
        return immer::box<FacadeNode>{std::move(v)};
    }
};

// NodeTraits for structural equality support
template<>
struct NodeTraits<FacadeNode> {
    using model = NodeModel<FacadeNode>;
    
    static constexpr bool has_structural_equality = true;
    static constexpr bool supports_pointer_identity = true;
    static constexpr bool has_id = true;
    
    static std::optional<std::string> get_id(const FacadeNode& n) {
        return std::to_string(n.id);
    }
    
    static size_t get_structural_hash(const FacadeNode& n) {
        size_t hash = 0;
        hash ^= std::hash<int>{}(n.id) + 0x9e3779b9;
        hash ^= std::hash<int>{}(n.value) + 0x9e3779b9;
        hash ^= std::hash<std::string>{}(n.label) + 0x9e3779b9;
        return hash;
    }
    
    static bool structurally_equal(const FacadeNode& a, const FacadeNode& b) {
        return a.id == b.id && a.value == b.value && a.label == b.label;
    }
};
}

// Use the full ImmerZipper facade from immer_zipper.hpp which has all methods
// Note: ImmutableImmerZipper doesn't have version(), share(), etc.
using IZ = zipper::ImmerZipper<FacadeNode>;

// ============================================================================
// Tree Builders
// ============================================================================

immer::box<FacadeNode> build_tree(int depth, int branching) {
    static int node_id = 0;
    
    if (depth <= 0) {
        return zipper::NodeModel<FacadeNode>::make(
            FacadeNode{node_id++, depth * 100, "leaf", {}}
        );
    }
    
    immer::vector<immer::box<FacadeNode>> children;
    for (int i = 0; i < branching; ++i) {
        auto child = build_tree(depth - 1, branching);
        children = children.push_back(child);
    }
    
    return zipper::NodeModel<FacadeNode>::make(
        FacadeNode{node_id++, depth * 100, "branch", children}
    );
}

// ============================================================================
// Session Semantics Benchmarks
// ============================================================================

// Benchmark session creation overhead
static void BM_SessionCreation(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    
    for (auto _ : state) {
        auto session = IZ::from_root(tree);
        benchmark::DoNotOptimize(session);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// Benchmark session sharing (copy semantics)
static void BM_SessionSharing(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto original = IZ::from_root(tree);
    
    for (auto _ : state) {
        auto shared1 = original;  // Share session
        auto shared2 = original;  // Share again
        auto shared3 = shared1;   // Share from shared
        
        benchmark::DoNotOptimize(shared1);
        benchmark::DoNotOptimize(shared2);
        benchmark::DoNotOptimize(shared3);
    }
    
    state.SetItemsProcessed(state.iterations() * 3);
}

// Benchmark fork_value vs fork_session
static void BM_ForkValue(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    // Navigate to middle
    for (int i = 0; i < depth / 2; ++i) {
        if (session.can_down()) {
            session = session.down();
        }
    }
    
    for (auto _ : state) {
        auto forked = session.fork_value();  // Returns Z not ImmerZipper
        benchmark::DoNotOptimize(forked);
    }
    
    state.SetItemsProcessed(state.iterations());
}

static void BM_ForkSession(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    // Navigate to middle
    for (int i = 0; i < depth / 2; ++i) {
        if (session.can_down()) {
            session = session.down();
        }
    }
    
    for (auto _ : state) {
        auto forked = session.fork_session();
        benchmark::DoNotOptimize(forked);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// Version Tracking Benchmarks
// ============================================================================

// Benchmark version tracking overhead
static void BM_VersionTracking(benchmark::State& state) {
    int num_mods = state.range(0);
    auto tree = build_tree(5, 3);
    auto session = IZ::from_root(tree);
    
    for (auto _ : state) {
        auto current = session;
        
        for (int i = 0; i < num_mods; ++i) {
            current = current.modify_focus([i](const FacadeNode& n) {
                return FacadeNode{n.id, n.value + i, n.label, n.children_};
            });
            
            auto version = current.version();
            benchmark::DoNotOptimize(version);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * num_mods);
}

// Benchmark no-op detection with structural equality
static void BM_NoOpDetection(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    session = session.down();  // Navigate to child
    
    for (auto _ : state) {
        // Modify to same structural value (should be no-op)
        auto modified = session.modify_focus([](const FacadeNode& n) {
            return FacadeNode{n.id, n.value, n.label, n.children_};
        });
        
        // Check if version changed (it shouldn't)
        bool is_noop = (modified.version() == session.version());
        benchmark::DoNotOptimize(is_noop);
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// Structural Equality Benchmarks
// ============================================================================

// Benchmark structural equality comparison
static void BM_StructuralEquality(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    // Create variations
    auto same_session = session.share();  // Same SharedState
    auto different = session.modify_focus([](const FacadeNode& n) {
        return FacadeNode{n.id, n.value + 1, n.label, n.children_};
    });
    
    for (auto _ : state) {
        // Version comparison between sessions
        bool eq1 = (session.version() == same_session.version());  // Should be true
        bool eq2 = (session.version() == different.version());     // Should be false
        
        // Also test structural equality via NodeTraits
        auto v1 = session.focus_value();
        auto v2 = different.focus_value();
        bool eq3 = zipper::NodeTraits<FacadeNode>::structurally_equal(v1, v2);
        
        benchmark::DoNotOptimize(eq1);
        benchmark::DoNotOptimize(eq2);
        benchmark::DoNotOptimize(eq3);
    }
    
    state.SetItemsProcessed(state.iterations() * 3);
}

// ============================================================================
// Focus Access Benchmarks
// ============================================================================

// Benchmark focus_handle vs focus_value
static void BM_FocusHandle(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    // Navigate to various depths
    std::vector<IZ> sessions;
    for (int d = 0; d <= depth; ++d) {
        auto s = session;
        for (int i = 0; i < d; ++i) {
            if (s.can_down()) {
                s = s.down();
            }
        }
        sessions.push_back(s);
    }
    
    for (auto _ : state) {
        for (const auto& s : sessions) {
            auto handle = s.focus_handle();
            benchmark::DoNotOptimize(handle);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * sessions.size());
}

static void BM_FocusValue(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    // Navigate to various depths
    std::vector<IZ> sessions;
    for (int d = 0; d <= depth; ++d) {
        auto s = session;
        for (int i = 0; i < d; ++i) {
            if (s.can_down()) {
                s = s.down();
            }
        }
        sessions.push_back(s);
    }
    
    for (auto _ : state) {
        for (const auto& s : sessions) {
            auto value = s.focus_value();
            benchmark::DoNotOptimize(value);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * sessions.size());
}

// ============================================================================
// History Operations Benchmarks
// ============================================================================

// Benchmark history operations (undo/redo)
static void BM_HistoryUndo(benchmark::State& state) {
    int history_depth = state.range(0);
    auto tree = build_tree(5, 2);
    auto session = IZ::from_root(tree);
    
    // Build up history
    for (int i = 0; i < history_depth; ++i) {
        session = session.modify_focus([i](const FacadeNode& n) {
            return FacadeNode{n.id, n.value + i, n.label, n.children_};
        });
    }
    
    for (auto _ : state) {
        auto current = session;
        
        // Undo all the way
        for (int i = 0; i < history_depth; ++i) {
            auto undone = current.undo();
            if (undone) {
                current = *undone;
            }
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * history_depth);
}

static void BM_HistoryRedo(benchmark::State& state) {
    int history_depth = state.range(0);
    auto tree = build_tree(5, 2);
    auto session = IZ::from_root(tree);
    
    // Build up history
    for (int i = 0; i < history_depth; ++i) {
        session = session.modify_focus([i](const FacadeNode& n) {
            return FacadeNode{n.id, n.value + i, n.label, n.children_};
        });
    }
    
    // Undo all
    for (int i = 0; i < history_depth; ++i) {
        auto undone = session.undo();
        if (undone) {
            session = *undone;
        }
    }
    
    for (auto _ : state) {
        auto current = session;
        
        // Redo all the way
        for (int i = 0; i < history_depth; ++i) {
            auto redone = current.redo();
            if (redone) {
                current = *redone;
            }
            benchmark::DoNotOptimize(current);
        }
    }
    
    state.SetItemsProcessed(state.iterations() * history_depth);
}

// ============================================================================
// Change Detection Benchmarks
// ============================================================================

// Benchmark wait_for_change (blocking change detection)
static void BM_WaitForChange(benchmark::State& state) {
    int depth = state.range(0);
    auto tree = build_tree(depth, 2);
    auto session = IZ::from_root(tree);
    
    for (auto _ : state) {
        auto initial_version = session.version();
        
        // Simulate immediate timeout (0ms) - should return nullopt
        auto result = session.wait_for_change(
            initial_version,
            std::chrono::milliseconds(0)
        );
        
        benchmark::DoNotOptimize(result);
        benchmark::DoNotOptimize(result.has_value());  // Should be false
    }
    
    state.SetItemsProcessed(state.iterations());
}

// ============================================================================
// Concurrent Session Benchmarks
// ============================================================================

// Benchmark concurrent session modifications
static void BM_ConcurrentSessions(benchmark::State& state) {
    int num_sessions = state.range(0);
    auto tree = build_tree(5, 3);
    auto original = IZ::from_root(tree);
    
    for (auto _ : state) {
        std::vector<IZ> sessions;
        
        // Create multiple sessions
        for (int i = 0; i < num_sessions; ++i) {
            sessions.push_back(original);  // All share same state
        }
        
        // Each modifies independently
        for (int i = 0; i < num_sessions; ++i) {
            sessions[i] = sessions[i].modify_focus([i](const FacadeNode& n) {
                return FacadeNode{n.id, n.value + i, n.label, n.children_};
            });
        }
        
        benchmark::DoNotOptimize(sessions);
    }
    
    state.SetItemsProcessed(state.iterations() * num_sessions);
}

// ============================================================================
// Register Benchmarks
// ============================================================================

// Session operations
BENCHMARK(BM_SessionCreation)->Arg(5)->Arg(10)->Arg(15)->Arg(20);
BENCHMARK(BM_SessionSharing)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// Fork operations
BENCHMARK(BM_ForkValue)->Arg(5)->Arg(10)->Arg(15)->Arg(20);
BENCHMARK(BM_ForkSession)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// Version tracking
BENCHMARK(BM_VersionTracking)->Arg(10)->Arg(50)->Arg(100)->Arg(500);
BENCHMARK(BM_NoOpDetection)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// Structural equality
BENCHMARK(BM_StructuralEquality)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// Focus access
BENCHMARK(BM_FocusHandle)->Arg(5)->Arg(10)->Arg(15)->Arg(20);
BENCHMARK(BM_FocusValue)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// History operations
BENCHMARK(BM_HistoryUndo)->Arg(5)->Arg(10)->Arg(20)->Arg(50);
BENCHMARK(BM_HistoryRedo)->Arg(5)->Arg(10)->Arg(20)->Arg(50);

// Change detection
BENCHMARK(BM_WaitForChange)->Arg(5)->Arg(10)->Arg(15)->Arg(20);

// Concurrent sessions
BENCHMARK(BM_ConcurrentSessions)->Arg(2)->Arg(5)->Arg(10)->Arg(20);

BENCHMARK_MAIN();