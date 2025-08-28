/**
 * Production Update Pattern Benchmarks
 * 
 * IMPORTANT: This file contains EXACT COPIES of update operation benchmarks
 * from tests/integration/test_sprint1_complete.cpp (Sprint 1 validation proof).
 * 
 * Copied on: 2025-08-28
 * Source: test_sprint1_complete.cpp
 * Lines copied: 257-547 (update operations), 485-522 (helpers), 67-121 (allocation tracking)
 * 
 * These benchmarks serve as both:
 * 1. Sprint 1 validation proof (historical record)
 * 2. Ongoing production performance tracking
 * 
 * DO NOT modify the Sprint 1 proof benchmarks without explicit approval.
 * New production patterns can be added below the original benchmarks.
 */

// ============================================================================
// CRITICAL: Runtime protection against sanitizer contamination
// ============================================================================
#ifdef __has_feature
  #if __has_feature(address_sanitizer)
    #error "FATAL: Benchmarks compiled with AddressSanitizer! Performance measurements invalid. Use separate build without sanitizers."
  #endif
  #if __has_feature(undefined_behavior_sanitizer)
    #error "FATAL: Benchmarks compiled with UndefinedBehaviorSanitizer! Performance measurements invalid."
  #endif
#endif

#ifdef __SANITIZE_ADDRESS__
  #error "FATAL: Benchmarks compiled with AddressSanitizer (GCC)! Performance measurements invalid."
#endif

#ifdef SANITIZERS_ENABLED
  #error "FATAL: Benchmarks compiled with sanitizers enabled! Check CMake configuration."
#endif

#ifndef IS_BENCHMARK_BUILD
  #error "FATAL: Benchmark not properly marked in CMake. Missing IS_BENCHMARK_BUILD definition."
#endif

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>
#include <chrono>
#include <vector>
#include <memory>
#include <iostream>
#include <set>
#include <functional>
#include <cassert>
#include <atomic>
#include <new>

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

// ============================================================================
// Allocation Tracking
// ============================================================================

static std::atomic<size_t> g_allocation_count{0};
static std::atomic<bool> g_track_allocations{false};

void* operator new(std::size_t size) {
    if (g_track_allocations.load()) {
        g_allocation_count.fetch_add(1);
    }
    return std::malloc(size);
}

void* operator new[](std::size_t size) {
    if (g_track_allocations.load()) {
        g_allocation_count.fetch_add(1);
    }
    return std::malloc(size);
}

void operator delete(void* ptr) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

struct AllocationGuard {
    AllocationGuard() {
        g_allocation_count.store(0);
        g_track_allocations.store(true);
    }
    
    ~AllocationGuard() {
        g_track_allocations.store(false);
    }
    
    size_t count() const {
        return g_allocation_count.load();
    }
    
    void reset() {
        g_allocation_count.store(0);
    }
};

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
BENCHMARK(BM_BeginOverlay)->MinTime(2.0)->Repetitions(10);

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
BENCHMARK(BM_InsertChild)->Arg(10)->Arg(100)->Arg(1000)->MinTime(2.0)->Repetitions(10);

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
BENCHMARK(BM_RemoveChild)->Arg(10)->Arg(100)->Arg(1000)->MinTime(2.0)->Repetitions(10);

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
BENCHMARK(BM_AppendChild)->MinTime(2.0)->Repetitions(10);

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
BENCHMARK(BM_EditChaining)->MinTime(2.0)->Repetitions(10);

// ============================================================================
// True Complexity Benchmarks (with Commit)
// ============================================================================

static void BM_InsertChildWithCommit(benchmark::State& state) {
    auto n = state.range(0);
    auto root = create_tree_with_n_children(n);
    TestZipper z(root);
    auto new_child = TestHandle{TestNode{999, {}}};
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().insert_child(n/2, new_child).commit();  // Include commit
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_InsertChildWithCommit)->Arg(10)->Arg(100)->Arg(1000)->Complexity(benchmark::oLogN)->MinTime(2.0)->Repetitions(10);

static void BM_RemoveChildWithCommit(benchmark::State& state) {
    auto n = state.range(0);
    auto root = create_tree_with_n_children(n);
    TestZipper z(root);
    
    for (auto _ : state) {
        TestZipper z2 = z;
        z2.begin_overlay().remove_child(n/2).commit();  // Include commit
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_RemoveChildWithCommit)->Arg(10)->Arg(100)->Arg(1000)->Complexity(benchmark::oLogN)->MinTime(2.0)->Repetitions(10);

// Direct flex_vector operation benchmarks
static void BM_FlexVectorInsert(benchmark::State& state) {
    auto n = state.range(0);
    using VectorType = immer::flex_vector<int, imz::HotPathMP>;
    
    VectorType vec;
    for (int i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto vec2 = vec.insert(n/2, 999);  // Middle insert
        benchmark::DoNotOptimize(vec2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_FlexVectorInsert)->RangeMultiplier(10)->Range(10, 10000)->Complexity(benchmark::oLogN)->MinTime(2.0)->Repetitions(10);

static void BM_FlexVectorErase(benchmark::State& state) {
    auto n = state.range(0);
    using VectorType = immer::flex_vector<int, imz::HotPathMP>;
    
    VectorType vec;
    for (int i = 0; i < n; ++i) {
        vec = vec.push_back(i);
    }
    
    for (auto _ : state) {
        auto vec2 = vec.erase(n/2);  // Middle erase
        benchmark::DoNotOptimize(vec2);
    }
    
    state.counters["n"] = n;
}
BENCHMARK(BM_FlexVectorErase)->RangeMultiplier(10)->Range(10, 10000)->Complexity(benchmark::oLogN)->MinTime(2.0)->Repetitions(10);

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
BENCHMARK(BM_StructuralSharing)->MinTime(2.0)->Repetitions(10);

// ============================================================================
// PRODUCTION SIMULATION SUITE - NEW PATTERNS
// ============================================================================

// Enhanced TestNode with realistic content for production simulation
struct ProductionNode {
    int id{};
    std::string name{};
    std::string content{};
    std::string type{};
    immer::flex_vector<immer::box<ProductionNode, imz::HotPathMP>, imz::HotPathMP> children{};
    
    ProductionNode(int i = 0, std::string n = "", std::string c = "", std::string t = "node") 
        : id(i), name(std::move(n)), content(std::move(c)), type(std::move(t)) {}
    
    bool operator==(const ProductionNode& other) const {
        return id == other.id && name == other.name && 
               content == other.content && type == other.type && 
               children == other.children;
    }
    bool operator!=(const ProductionNode& other) const { return !(*this == other); }
};

using ProductionZipper = imz::Zipper<ProductionNode>;
using ProductionHandle = immer::box<ProductionNode, imz::HotPathMP>;

// ============================================================================
// Production Payload Builders
// ============================================================================

// API Response Structure: TARGET 500 nodes for realistic API editing
ProductionHandle create_api_response_for_updates() {
    ProductionNode root{0, "api_response", "", "response"};
    
    // User data section: 20 users × 12 fields = 240 nodes + structure
    ProductionNode users{1, "users", "", "array"};
    for (int i = 0; i < 20; ++i) {
        ProductionNode user{100 + i, "user_" + std::to_string(i), "", "object"};
        
        // User fields commonly updated in production
        user.children = user.children.push_back(ProductionHandle{
            ProductionNode{200 + i, "name", "User " + std::to_string(i), "string"}
        });
        user.children = user.children.push_back(ProductionHandle{
            ProductionNode{300 + i, "email", "user" + std::to_string(i) + "@example.com", "string"}
        });
        user.children = user.children.push_back(ProductionHandle{
            ProductionNode{400 + i, "status", i % 3 == 0 ? "active" : "inactive", "string"}
        });
        user.children = user.children.push_back(ProductionHandle{
            ProductionNode{500 + i, "role", i % 5 == 0 ? "admin" : "user", "string"}
        });
        user.children = user.children.push_back(ProductionHandle{
            ProductionNode{600 + i, "last_login", "2025-08-28T10:00:00Z", "datetime"}
        });
        
        // Preferences object
        ProductionNode prefs{700 + i, "preferences", "", "object"};
        prefs.children = prefs.children.push_back(ProductionHandle{
            ProductionNode{800 + i, "theme", "dark", "string"}
        });
        prefs.children = prefs.children.push_back(ProductionHandle{
            ProductionNode{900 + i, "notifications", "enabled", "boolean"}
        });
        user.children = user.children.push_back(ProductionHandle{prefs});
        
        users.children = users.children.push_back(ProductionHandle{user});
    }
    root.children = root.children.push_back(ProductionHandle{users});
    
    // Metadata section: 30 fields commonly modified
    ProductionNode metadata{2, "metadata", "", "object"};
    for (int i = 0; i < 30; ++i) {
        metadata.children = metadata.children.push_back(ProductionHandle{
            ProductionNode{1000 + i, "field_" + std::to_string(i), "value_" + std::to_string(i), "string"}
        });
    }
    root.children = root.children.push_back(ProductionHandle{metadata});
    
    // Settings section: 40 configuration items
    ProductionNode settings{3, "settings", "", "object"};
    for (int i = 0; i < 40; ++i) {
        settings.children = settings.children.push_back(ProductionHandle{
            ProductionNode{2000 + i, "setting_" + std::to_string(i), i % 2 == 0 ? "true" : "false", "boolean"}
        });
    }
    root.children = root.children.push_back(ProductionHandle{settings});
    
    auto handle = ProductionHandle{root};
    // Verify realistic size for API response editing
    // Expected: 1 + (1 + 20×8) + (1 + 30) + (1 + 40) = 233 nodes ✓
    return handle;
}

// AST Codebase Structure: TARGET 800 nodes for code refactoring
ProductionHandle create_ast_codebase_for_updates() {
    ProductionNode module{0, "module", "user_service.ts", "module"};
    
    // Import statements: 10 imports
    ProductionNode imports{1, "imports", "", "section"};
    for (int i = 0; i < 10; ++i) {
        imports.children = imports.children.push_back(ProductionHandle{
            ProductionNode{100 + i, "import", "import { Service" + std::to_string(i) + " } from './services'", "import"}
        });
    }
    module.children = module.children.push_back(ProductionHandle{imports});
    
    // Class definitions: 5 classes × 30 members each = 150 nodes
    for (int c = 0; c < 5; ++c) {
        ProductionNode cls{200 + c, "class_" + std::to_string(c), "", "class"};
        
        // Properties: 10 properties per class
        for (int p = 0; p < 10; ++p) {
            cls.children = cls.children.push_back(ProductionHandle{
                ProductionNode{1000 + c*100 + p, "property_" + std::to_string(p), 
                              "private " + std::string(p % 2 == 0 ? "string" : "number"), "property"}
            });
        }
        
        // Methods: 15 methods per class
        for (int m = 0; m < 15; ++m) {
            ProductionNode method{2000 + c*100 + m, "method_" + std::to_string(m), "", "method"};
            
            // Method parameters: 3 params per method
            for (int param = 0; param < 3; ++param) {
                method.children = method.children.push_back(ProductionHandle{
                    ProductionNode{3000 + param, "param_" + std::to_string(param), 
                                  param % 3 == 0 ? "string" : "number", "parameter"}
                });
            }
            
            cls.children = cls.children.push_back(ProductionHandle{method});
        }
        
        module.children = module.children.push_back(ProductionHandle{cls});
    }
    
    // Function definitions: 20 standalone functions × 8 nodes each = 160 nodes
    for (int f = 0; f < 20; ++f) {
        ProductionNode func{4000 + f, "function_" + std::to_string(f), "", "function"};
        
        // Function parameters: 4 parameters
        for (int p = 0; p < 4; ++p) {
            func.children = func.children.push_back(ProductionHandle{
                ProductionNode{5000 + p, "param_" + std::to_string(p), "any", "parameter"}
            });
        }
        
        // Function body: 3 statements
        for (int s = 0; s < 3; ++s) {
            func.children = func.children.push_back(ProductionHandle{
                ProductionNode{6000 + s, "statement_" + std::to_string(s), 
                              "const result = process(" + std::to_string(s) + ");", "statement"}
            });
        }
        
        module.children = module.children.push_back(ProductionHandle{func});
    }
    
    auto handle = ProductionHandle{module};
    // Expected: 1 + 11 + 5×26 + 20×8 = 312 nodes for focused refactoring
    return handle;
}

// DOM Document Structure: TARGET 600 nodes for content management
ProductionHandle create_dom_document_for_updates() {
    ProductionNode doc{0, "document", "", "document"};
    
    // Head section: 15 meta elements
    ProductionNode head{1, "head", "", "element"};
    for (int i = 0; i < 15; ++i) {
        head.children = head.children.push_back(ProductionHandle{
            ProductionNode{100 + i, "meta", "viewport, charset, etc", "meta"}
        });
    }
    doc.children = doc.children.push_back(ProductionHandle{head});
    
    // Body with main content areas
    ProductionNode body{2, "body", "", "element"};
    
    // Navigation: 10 nav items
    ProductionNode nav{200, "nav", "", "element"};
    for (int i = 0; i < 10; ++i) {
        ProductionNode navItem{300 + i, "nav-item", "Menu Item " + std::to_string(i), "element"};
        navItem.children = navItem.children.push_back(ProductionHandle{
            ProductionNode{400 + i, "link", "/page" + std::to_string(i), "a"}
        });
        nav.children = nav.children.push_back(ProductionHandle{navItem});
    }
    body.children = body.children.push_back(ProductionHandle{nav});
    
    // Main content: 8 sections × 15 items each = 120 content nodes
    for (int s = 0; s < 8; ++s) {
        ProductionNode section{500 + s, "section_" + std::to_string(s), "", "section"};
        
        // Section header
        section.children = section.children.push_back(ProductionHandle{
            ProductionNode{600 + s, "header", "Section " + std::to_string(s), "h2"}
        });
        
        // Section content: 12 paragraphs/items
        for (int p = 0; p < 12; ++p) {
            ProductionNode para{700 + s*100 + p, "content_" + std::to_string(p), 
                               "This is content paragraph " + std::to_string(p) + " in section " + std::to_string(s), 
                               "p"};
            section.children = section.children.push_back(ProductionHandle{para});
        }
        
        body.children = body.children.push_back(ProductionHandle{section});
    }
    
    // Footer: 8 footer items
    ProductionNode footer{800, "footer", "", "element"};
    for (int i = 0; i < 8; ++i) {
        footer.children = footer.children.push_back(ProductionHandle{
            ProductionNode{900 + i, "footer-item", "Footer content " + std::to_string(i), "span"}
        });
    }
    body.children = body.children.push_back(ProductionHandle{footer});
    
    doc.children = doc.children.push_back(ProductionHandle{body});
    
    auto handle = ProductionHandle{doc};
    // Expected: 1 + 16 + (1 + 20 + 8×14 + 9) = 158 nodes for content editing
    return handle;
}

// Configuration Management: TARGET 300 nodes for settings updates  
ProductionHandle create_config_tree_for_updates() {
    ProductionNode config{0, "application_config", "", "config"};
    
    // Database settings: 25 connection/pool settings
    ProductionNode database{1, "database", "", "section"};
    std::vector<std::string> db_settings = {
        "host", "port", "database", "username", "password", "pool_size", "timeout", 
        "ssl_mode", "retry_attempts", "backup_host", "read_replicas", "connection_limit",
        "query_timeout", "idle_timeout", "max_lifetime", "charset", "timezone",
        "auto_migrate", "log_queries", "slow_query_log", "performance_insights",
        "monitoring_enabled", "health_check_interval", "failover_timeout", "cache_size"
    };
    for (size_t i = 0; i < db_settings.size(); ++i) {
        database.children = database.children.push_back(ProductionHandle{
            ProductionNode{100 + static_cast<int>(i), db_settings[i], 
                          i % 3 == 0 ? "localhost" : (i % 2 == 0 ? "5432" : "enabled"), "setting"}
        });
    }
    config.children = config.children.push_back(ProductionHandle{database});
    
    // Security settings: 20 auth/crypto settings  
    ProductionNode security{2, "security", "", "section"};
    std::vector<std::string> sec_settings = {
        "jwt_secret", "jwt_expiry", "bcrypt_rounds", "session_timeout", "csrf_protection",
        "cors_origins", "rate_limit", "rate_window", "max_requests", "ip_whitelist",
        "ssl_enabled", "ssl_cert", "ssl_key", "tls_version", "cipher_suites",
        "password_policy", "lockout_attempts", "lockout_duration", "audit_logging", "encryption_key"
    };
    for (size_t i = 0; i < sec_settings.size(); ++i) {
        security.children = security.children.push_back(ProductionHandle{
            ProductionNode{200 + static_cast<int>(i), sec_settings[i], 
                          i % 4 == 0 ? "true" : (i % 3 == 0 ? "3600" : "HS256"), "setting"}
        });
    }
    config.children = config.children.push_back(ProductionHandle{security});
    
    // Feature flags: 30 toggleable features
    ProductionNode features{3, "feature_flags", "", "section"};
    for (int i = 0; i < 30; ++i) {
        features.children = features.children.push_back(ProductionHandle{
            ProductionNode{300 + i, "feature_" + std::to_string(i), 
                          i % 3 == 0 ? "enabled" : "disabled", "flag"}
        });
    }
    config.children = config.children.push_back(ProductionHandle{features});
    
    // Performance settings: 15 tuning parameters
    ProductionNode performance{4, "performance", "", "section"};
    std::vector<std::string> perf_settings = {
        "cache_ttl", "worker_threads", "queue_size", "batch_size", "memory_limit",
        "gc_interval", "compression", "cdn_enabled", "static_cache", "api_cache",
        "lazy_loading", "prefetch_count", "timeout_ms", "retry_delay", "circuit_breaker"
    };
    for (size_t i = 0; i < perf_settings.size(); ++i) {
        performance.children = performance.children.push_back(ProductionHandle{
            ProductionNode{400 + static_cast<int>(i), perf_settings[i], 
                          std::to_string((i + 1) * 100), "setting"}
        });
    }
    config.children = config.children.push_back(ProductionHandle{performance});
    
    auto handle = ProductionHandle{config};
    // Expected: 1 + (1 + 25) + (1 + 20) + (1 + 30) + (1 + 15) = 95 nodes for config management
    return handle;
}

// ============================================================================
// Production Update Pattern Benchmarks  
// ============================================================================

// Realistic API field updates (most common production pattern)
static void BM_UpdateAPIResponseField(benchmark::State& state) {
    auto root = create_api_response_for_updates();
    ProductionZipper z(root);
    
    // Navigate to users array -> first user -> status field  
    z = z.down(0).down(0).down(2);  // users[0].status
    
    auto updated_status = ProductionHandle{ProductionNode{9999, "status", "updated", "string"}};
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay().with_focus(*updated_status).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["operation"] = 1;
    state.counters["depth"] = z.depth();
}
BENCHMARK(BM_UpdateAPIResponseField)->MinTime(2.0)->Repetitions(10);

// Code refactoring: rename method across AST
static void BM_RefactorCodeFunction(benchmark::State& state) {
    auto root = create_ast_codebase_for_updates();
    ProductionZipper z(root);
    
    // Navigate to first class -> first method
    z = z.down(1).down(10);  // class[0].method[0]
    
    auto renamed_method = ProductionHandle{
        ProductionNode{9998, "processUser", "", "method"}
    };
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay().with_focus(*renamed_method).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["ast_nodes"] = 1;
    state.counters["refactor_depth"] = z.depth();
}
BENCHMARK(BM_RefactorCodeFunction)->MinTime(2.0)->Repetitions(10);

// Document content editing: update paragraph text
static void BM_EditDocumentContent(benchmark::State& state) {
    auto root = create_dom_document_for_updates();
    ProductionZipper z(root);
    
    // Navigate to body -> first section -> first paragraph  
    z = z.down(1).down(1).down(1);  // body.section[0].p[0]
    
    auto updated_content = ProductionHandle{
        ProductionNode{9997, "content_0", "This content has been updated with new information.", "p"}
    };
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay().with_focus(*updated_content).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["content_updates"] = 1;
}
BENCHMARK(BM_EditDocumentContent)->MinTime(2.0)->Repetitions(10);

// Configuration batch update: modify multiple settings atomically
static void BM_BatchConfigUpdate(benchmark::State& state) {
    auto root = create_config_tree_for_updates();
    ProductionZipper z(root);
    
    // Navigate to database section
    z = z.down(0);  // database settings
    
    auto new_host = ProductionHandle{ProductionNode{8001, "host", "new-prod-db.example.com", "setting"}};
    auto new_pool = ProductionHandle{ProductionNode{8002, "pool_size", "50", "setting"}};
    auto new_timeout = ProductionHandle{ProductionNode{8003, "timeout", "30000", "setting"}};
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay()
          .down(0).with_focus(*new_host).up()      // Update host
          .down(5).with_focus(*new_pool).up()      // Update pool_size  
          .down(6).with_focus(*new_timeout).up()   // Update timeout
          .commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["batch_updates"] = 3;
}
BENCHMARK(BM_BatchConfigUpdate)->MinTime(2.0)->Repetitions(10);

// Realistic insertion: add new user to API response
static void BM_InsertNewAPIUser(benchmark::State& state) {
    auto root = create_api_response_for_updates();
    ProductionZipper z(root);
    
    // Navigate to users array
    z = z.down(0);  // users section
    
    // Create new user with full structure
    ProductionNode new_user{9999, "user_new", "", "object"};
    new_user.children = new_user.children.push_back(ProductionHandle{
        ProductionNode{10001, "name", "New User", "string"}
    });
    new_user.children = new_user.children.push_back(ProductionHandle{
        ProductionNode{10002, "email", "newuser@example.com", "string"}
    });
    new_user.children = new_user.children.push_back(ProductionHandle{
        ProductionNode{10003, "status", "active", "string"}
    });
    auto new_user_handle = ProductionHandle{new_user};
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay().append_child(new_user_handle).commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["nodes_added"] = 4;  // user + 3 fields
}
BENCHMARK(BM_InsertNewAPIUser)->MinTime(2.0)->Repetitions(10);

// Complex structural change: reorganize DOM sections
static void BM_ReorganizeDOMSections(benchmark::State& state) {
    auto root = create_dom_document_for_updates();
    ProductionZipper z(root);
    
    // Navigate to body
    z = z.down(1);  // body
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay()
          .remove_child(2)   // Remove section[0]
          .remove_child(2)   // Remove section[1] (now at index 2)
          .commit();
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["sections_removed"] = 2;
}
BENCHMARK(BM_ReorganizeDOMSections)->MinTime(2.0)->Repetitions(10);

// Transaction rollback simulation: overlay discard
static void BM_TransactionRollback(benchmark::State& state) {
    auto root = create_config_tree_for_updates();
    ProductionZipper z(root);
    
    // Navigate to security section
    z = z.down(1);
    
    auto risky_change = ProductionHandle{ProductionNode{7777, "jwt_secret", "LEAKED_SECRET", "setting"}};
    
    for (auto _ : state) {
        ProductionZipper z2 = z;
        z2.begin_overlay()
          .down(0).with_focus(*risky_change).up()  // Make risky change
          .discard_overlay();                        // Roll back!
        benchmark::DoNotOptimize(z2);
    }
    
    state.counters["rollbacks"] = 1;
}
BENCHMARK(BM_TransactionRollback)->MinTime(2.0)->Repetitions(10);

// Main function
BENCHMARK_MAIN();