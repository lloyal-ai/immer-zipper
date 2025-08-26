# Sprint 1: Core Operations Implementation

Version: 1.0  
Date: 2025-01-26  
Status: SPECIFICATION  
Sprint Duration: Days 3-10 (consolidated from original Sprint 1-3)

## 0. Sprint Scope & Philosophy

### What We're Building

1. **Navigation validation** - Test already-implemented navigation from Sprint 0
2. **Edit operations via overlay** - Insert, remove, replace, append children
3. **Commit with O(depth) rebuild** - Apply overlay and rebuild spine to root
4. **Hard performance gates** - CalSession's microsecond requirements

### What We're NOT Building (Out of Scope)

- ❌ Focus preservation algorithm (deferred to Sprint 2)
- ❌ Branching/merge operations (Sprint 4)
- ❌ Snapshots/time-travel (Sprint 5)
- ❌ Persistence to disk (Sprint 6)
- ❌ Custom memory pools beyond HotPath/Shared policies

### Core Principles from Sprint 0

1. **Memory Policy Overhead**: 99.8% measured (HotPath: 90ns, Shared: 180ns)
   - Use HotPathMemoryPolicy internally
   - Thread-safe SharedMemoryPolicy only at publication boundaries
   - "2x cost acceptable at boundaries, deadly in loops"

2. **Zero Allocations**: InlinedVector guarantees 0 allocs for depth ≤64

3. **Immer-Native Patterns**: Use box, flex_vector, structural sharing

4. **Honest Implementation**: No fake functionality, measure everything

## 1. Memory Policy Configuration

```cpp
// From Sprint 0 measurements (test_sprint0_complete.cpp)
// HotPath: 90ns per operation (unsafe refcount, no locks)
using HotPathMemoryPolicy = immer::memory_policy<
    immer::unsafe_free_list_heap_policy<immer::malloc_heap>,
    immer::unsafe_refcount_policy,
    immer::no_lock_policy
    // NO gc_transience_policy - would leak with non-GC heap!
    // Using default transience from refcount policy instead
>;

// Shared: 180ns per operation (thread-safe refcount)
using SharedMemoryPolicy = immer::memory_policy<
    immer::free_list_heap_policy<immer::malloc_heap>,
    immer::refcount_policy,
    immer::default_lock_policy
    // NO gc_transience_policy - same reason
>;

// Aliases for clarity
using HotPathMP = HotPathMemoryPolicy;
using PublishMP = SharedMemoryPolicy;  // For immer::atom publication only
```

**Rationale**: Sprint 0 proved 2x overhead unacceptable in tight loops. Commit involves O(depth) operations in a loop, so we MUST use HotPathMP internally.

## 1.5 Threading Model

Per immer's design ([sinusoid.es/immer/design.html](https://sinusoid.es/immer/design.html)):
- **Only assignment is mutating and NOT thread-safe**
- **All const methods are thread-safe** - can be shared across threads
- This is why we publish whole roots (optionally via `immer::atom`)
- Keep everything else immutable

Practical implications:
- Multiple threads can read the same Zipper safely
- Only one thread should modify a Zipper instance
- Use `immer::atom<box<Node, PublishMP>>` for thread-safe root publication
  - ⚠️ **Critical**: atom's thread safety depends on memory policy ([docs](https://public.sinusoid.es/immer/utilities.html))
  - Never use HotPathMP (unsafe_refcount) with atom - only PublishMP

## 2. Type Definitions

```cpp
template<typename Node>
class Zipper {
public:
    // Core types with HotPathMP for internal operations
    using handle = immer::box<Node, HotPathMP>;
    using children_type = immer::flex_vector<handle, HotPathMP>;
    
    // Path uses InlinedVector for zero allocation guarantee
    using Path = zipper::InlinedVector<Breadcrumb<handle>, 64>;
    
    // Edit log for overlay operations
    using EditLog = immer::flex_vector<Edit, HotPathMP>;
```

**Key Decisions**:
- `flex_vector` for children: O(log n) insert/erase required by Sprint 2 specs
- `InlinedVector` for path: Zero allocations for L1/L2 validators
- `HotPathMP` everywhere internal: Performance critical

## 3. Navigation Operations (Already Implemented)

```cpp
// From current zipper.hpp - validate these work correctly
Zipper down(size_t idx) const noexcept;  // Move to child at index
Zipper up() const noexcept;              // Move to parent
Zipper left() const noexcept;            // Move to left sibling
Zipper right() const noexcept;           // Move to right sibling
```

### Sprint 1 Validation Requirements

```cpp
// TEST: Navigation is total (no-ops at boundaries)
BM_NavigationAtBoundaries
- down(999) when only 3 children -> no-op
- up() at root -> no-op
- left() at index 0 -> no-op
- right() at last child -> no-op

// TEST: Zero allocations for depth < 64
BM_NavigationAllocations
- Navigate down 63 levels -> 0 allocations
- Navigate down 64 levels -> 0 allocations  
- Navigate down 65 levels -> 1 allocation (heap fallback)

// TEST: Performance < 100ns per op
BM_NavigationLatency
- Each operation completes in < 100ns
```

## 4. Edit Operations via Overlay

### 4.1 Overlay Structure

```cpp
struct TransientOverlay {
    // Edit operations to apply
    enum class Op { Insert, Remove, Replace, Append };
    struct Edit { 
        Op op; 
        std::size_t index;
        handle value;           // For Insert/Replace/Append
        std::size_t count = 1;  // For future range operations
    };
    
    // Edit log using flex_vector for O(log n) operations
    EditLog edits;
    
    // Optional full node replacement at focus
    std::optional<Node> modified_focus;
    
    // Bookkeeping for future focus preservation (Sprint 2)
    std::size_t original_focus_idx = 0;
    std::size_t current_focus_idx = 0;
};
```

### 4.2 Overlay Lifecycle (Builder Pattern)

```cpp
// Mutating operations on same Zipper instance
Zipper& begin_overlay();     // Start speculation (idempotent)
bool has_overlay() const;    // Check if overlay active
Zipper& discard_overlay();   // Cancel all edits

// Edit operations (record in overlay, don't apply yet)
Zipper& with_focus(const Node& n);              // Replace focus node
Zipper& insert_child(size_t idx, handle h);     // Insert before idx
Zipper& remove_child(size_t idx);               // Remove at idx
Zipper& append_child(handle h);                 // Add at end

// Apply overlay and rebuild
Zipper& commit();  // O(depth) spine rebuild
```

**Design Rationale**: 
- Builder pattern avoids creating intermediate Zippers
- Matches immer's transient pattern conceptually
- Enables fluent chaining: `z.begin_overlay().insert_child(0, a).commit();`

### 4.3 Implementation Requirements

1. **begin_overlay()**: Idempotent, creates overlay if not present
2. **Edit operations**: Append to edit log, no immediate tree changes
3. **discard_overlay()**: Clear overlay, reset tracking
4. **All operations total**: Invalid indices become no-ops

## 5. Commit Algorithm

### 5.1 Overview

Commit applies the overlay to create a new tree with:
- O(depth) spine rebuild from focus to root
- Structural sharing for unchanged subtrees
- All operations use persistent data structures

### 5.2 Helper Functions

```cpp
// Apply edit log to children vector
static children_type apply_edits(children_type kids, const EditLog& log) {
    for (const auto& e : log) {
        switch (e.op) {
            case Op::Insert:  
                kids = kids.insert(e.index, e.value);  // O(log n)
                break;
            case Op::Remove:  
                kids = kids.erase(e.index);            // O(log n)
                break;
            case Op::Replace: 
                kids = kids.set(e.index, e.value);     // O(log n)
                break;
            case Op::Append:  
                kids = kids.push_back(e.value);        // O(log n)
                break;
        }
    }
    return kids;  // New vector with structural sharing
}

// Rebuild ancestors from focus to root
handle rebuild_ancestors(handle new_focus) const {
    auto cur = new_focus;
    
    // Walk path from leaf to root (reverse iteration)
    for (std::size_t d = path_.size(); d-- > 0; ) {
        const auto& crumb = path_[d];
        
        // Rebuild parent using box::update() for immutable transformation
        auto rebuilt_parent = crumb.parent.update([&](const Node& p) {
            Node np = p;  // Copy node data
            // Use persistent set operation (structural sharing preserved)
            auto kids = np.children.set(crumb.index, cur);
            np.children = std::move(kids);
            return np;
        });
        
        cur = std::move(rebuilt_parent);
    }
    
    return cur;  // New root with only spine rebuilt
}
```

### 5.3 Commit Implementation

```cpp
Zipper& commit() {
    if (!overlay_) return *this;  // Nothing to commit
    
    // Step 1: Compute new focus node using box::update()
    auto base = focus_;  // box<Node>
    auto new_focus = base.update([&](const Node& f) {
        // Use modified_focus if provided, else copy current
        Node nf = overlay_->modified_focus ? *overlay_->modified_focus : f;
        
        // Apply child edits using persistent operations
        nf.children = apply_edits(nf.children, overlay_->edits);
        
        return nf;
    });
    
    // Step 2: Rebuild spine to root (only spine nodes copied)
    auto new_root = rebuild_ancestors(new_focus);
    
    // Step 3: Update state atomically
    root_ = new_root;
    focus_ = new_focus;  // Note: could maintain focus position here
    path_.clear();  // Focus moves to root after commit (Sprint 1 simplification)
    overlay_.reset();  // Clear overlay
    
    return *this;
}
```

### 5.4 Complexity Analysis

- **apply_edits**: O(k log n) where k = number of edits, n = children count
- **rebuild_ancestors**: O(depth) node copies
- **Total**: O(depth + k log n)
- **Structural sharing**: Only O(depth) nodes copied, rest shared

## 6. Performance Requirements

### 6.1 Navigation Performance (from Sprint 1 plan)

```cpp
BENCHMARK(BM_NavigationLatency) {
    // Requirement: < 100ns per operation
    // Based on HotPathMP overhead of 90ns
    
    for (auto _ : state) {
        benchmark::DoNotOptimize(z.down(0));
    }
    // MUST be < 100ns per op
}

BENCHMARK(BM_NavigationZeroAlloc) {
    // Requirement: 0 allocations for depth < 64
    
    for (size_t depth : {10, 32, 63, 64}) {
        // Create deep tree and navigate
        auto before = get_allocation_count();
        navigate_to_depth(z, depth);
        auto after = get_allocation_count();
        
        REQUIRE(after - before == 0);  // for depth <= 64
    }
}
```

### 6.2 Edit Performance (from Sprint 2 plan)

```cpp
BENCHMARK(BM_InsertChildMiddle) {
    // Requirement: < 1μs + n*10ns for n children
    
    for (size_t n : {10, 100, 1000}) {
        auto z = create_zipper_with_n_children(n);
        z.begin_overlay();
        
        for (auto _ : state) {
            z.insert_child(n/2, child);  // Middle insert (worst case)
        }
        
        // For n=1000: must be < 11μs total
        REQUIRE(elapsed < 1000ns + n * 10ns);
    }
}
```

### 6.3 Commit Performance (from Sprint 3 plan)

```cpp
BENCHMARK(BM_CommitAtDepth) {
    // CalSession's hard requirements
    
    for (size_t depth : {10, 100, 1000}) {
        auto z = create_tree_depth(depth);
        z.begin_overlay();
        z.insert_child(0, new_node);
        
        for (auto _ : state) {
            auto result = z.commit();
            benchmark::DoNotOptimize(result);
        }
        
        // HARD GATES (p50 latencies)
        if (depth == 10)   REQUIRE(latency < 20μs);
        if (depth == 100)  REQUIRE(latency < 80μs);
        if (depth == 1000) REQUIRE(latency < 300μs);
    }
}
```

### 6.4 Structural Sharing Validation

```cpp
BENCHMARK(BM_StructuralSharing) {
    // Requirement: 95%+ node reuse
    
    auto z = create_large_tree(1000);  // 1000 nodes
    auto original_nodes = count_unique_nodes(z.root());
    
    z.begin_overlay();
    z.insert_child(0, new_node);
    auto result = z.commit();
    
    auto shared_nodes = count_shared_nodes(z.root(), result.root());
    double sharing_ratio = shared_nodes / original_nodes;
    
    REQUIRE(sharing_ratio >= 0.95);  // 95% minimum
}
```

## 7. Testing Requirements

### 7.1 Test File Structure

```cpp
// tests/v2/test_sprint1_operations.cpp

#include <benchmark/benchmark.h>
#include <zipper/zipper.hpp>
#include "test_utils.hpp"

// Test node for all Sprint 1 tests (matches commit-spec-discussion.md)
struct TestNode {
    int value{};
    immer::flex_vector<immer::box<TestNode, HotPathMP>, HotPathMP> children{};
    
    // Required for immer containers
    bool operator==(const TestNode& other) const {
        return value == other.value && children == other.children;
    }
    bool operator!=(const TestNode& other) const { 
        return !(*this == other); 
    }
};

// Navigation tests
static void BM_NavigationLatency(benchmark::State& state) { ... }
static void BM_NavigationZeroAlloc(benchmark::State& state) { ... }
static void BM_NavigationBoundaries(benchmark::State& state) { ... }

// Edit tests  
static void BM_InsertChild(benchmark::State& state) { ... }
static void BM_RemoveChild(benchmark::State& state) { ... }
static void BM_EditChaining(benchmark::State& state) { ... }

// Commit tests
static void BM_CommitDepth10(benchmark::State& state) { ... }
static void BM_CommitDepth100(benchmark::State& state) { ... }
static void BM_CommitDepth1000(benchmark::State& state) { ... }

// Structural sharing
static void BM_StructuralSharing(benchmark::State& state) { ... }

// Register all benchmarks with appropriate ranges
BENCHMARK(BM_NavigationLatency);
BENCHMARK(BM_CommitDepth10);
// ... etc
```

### 7.2 Correctness Tests (not benchmarks)

```cpp
// Separate section for functional correctness
TEST(Correctness, NavigationTotal) {
    // Verify no-ops at boundaries
}

TEST(Correctness, OverlayIdempotent) {
    // begin_overlay twice = once
}

TEST(Correctness, EditSequence) {
    // Complex edit sequences produce correct tree
}

TEST(Correctness, CommitPreservesStructure) {
    // Tree structure correct after commit
}

TEST(Correctness, StructuralSharingPreserved) {
    // Verify untouched siblings maintain pointer identity
    auto z1 = create_tree_with_siblings();
    auto z2 = z1.begin_overlay()
                .insert_child(0, new_node)
                .commit();
    
    // Unchanged siblings should share identity (pointer equality)
    EXPECT_EQ(z1.root()->children[1].get_ptr(), 
              z2.root()->children[2].get_ptr());  // Index shifted due to insert
}
```

### 7.3 Testing Constraints

Per feedback and immer documentation:
- **Use ONLY documented flex_vector operations**: `insert`, `erase`, `set`, `push_back`
- **Verify pointer identity** for untouched siblings (structural sharing)
- **Test zero allocations** for path depth ≤64, allocations for >64
- **No transient positional ops**: flex_vector_transient lacks `insert(pos)` and `erase(pos)` ([GitHub #107](https://github.com/arximboldi/immer/issues/107))

### 7.4 JSON Export for CI

```bash
# Run Sprint 1 validation
./build/test_sprint1_operations \
    --benchmark_format=json \
    --benchmark_out=test_sprint1_results.json

# Check performance gates
python3 scripts/check_sprint1_gates.py test_sprint1_results.json
```

## 8. Implementation Checklist

### Phase 1: Update Core Types (30 min)
- [ ] Update zipper.hpp to use HotPathMemoryPolicy
- [ ] Add PublishMemoryPolicy alias
- [ ] Add Path type alias for InlinedVector
- [ ] Add EditLog type alias

### Phase 2: Implement Overlay (1 hour)
- [ ] Add TransientOverlay structure with Edit types
- [ ] Implement begin_overlay() (idempotent)
- [ ] Implement has_overlay() 
- [ ] Implement discard_overlay()
- [ ] Implement with_focus()
- [ ] Implement insert_child()
- [ ] Implement remove_child()
- [ ] Implement append_child()

### Phase 3: Implement Commit (1 hour)
- [ ] Implement apply_edits() helper
- [ ] Implement rebuild_ancestors() helper
- [ ] Implement commit() with proper sequencing
- [ ] Verify structural sharing preserved

### Phase 4: Create Tests (1 hour)
- [ ] Create test_sprint1_operations.cpp
- [ ] Add navigation benchmarks
- [ ] Add edit operation benchmarks
- [ ] Add commit benchmarks
- [ ] Add correctness tests
- [ ] Add structural sharing validation

### Phase 5: CI Integration (30 min)
- [ ] Update CMakeLists.txt
- [ ] Create check_sprint1_gates.py
- [ ] Add to CI pipeline
- [ ] Document performance results

## 9. Sprint 1 Exit Criteria

### Performance Gates (MUST PASS ALL)
1. ✅ Navigation < 100ns per operation
2. ✅ Zero allocations for depth ≤64
3. ✅ Insert/remove child < 1μs + n*10ns
4. ✅ Commit depth=10 < 20μs
5. ✅ Commit depth=100 < 80μs  
6. ✅ Commit depth=1000 < 300μs
7. ✅ Structural sharing ≥ 95%

### Functional Requirements
1. ✅ All operations are total (no crashes on invalid input)
2. ✅ Overlay is idempotent
3. ✅ Edit operations can be chained
4. ✅ Commit produces correct tree structure
5. ✅ No memory leaks (valgrind clean)

### Deliverables
1. ✅ Updated zipper.hpp with edit/commit
2. ✅ test_sprint1_operations.cpp with benchmarks
3. ✅ JSON performance results archived
4. ✅ CI gates enforced

## 10. Known Limitations & Future Work

### Sprint 1 Limitations (Acceptable)
- Focus moves to root after commit (no preservation yet)
- No edit normalization/optimization
- No transaction rollback beyond discard_overlay()
- Path stored as indices only (no parent references)

### Important: flex_vector vs Transients
Per v2.md lines 461-492, flex_vector_transient does NOT support positional operations ([GitHub #107](https://github.com/arximboldi/immer/issues/107)):
- ❌ No insert(pos, value) or erase(pos) in transients
- ✅ Use persistent flex_vector operations for all positional edits (O(log n))
- ✅ Reserve transients only for sequential building (push_back, push_front)

### Sprint 2 Will Add
- Focus preservation algorithm
- Edit log normalization
- Anchor-based remapping
- Complex edit patterns

### Not Attempting (Future Sprints)
- Branching/merge (Sprint 4)
- Snapshots (Sprint 5)
- Persistence (Sprint 6)

## Appendix A: Performance Measurement Details

### Allocation Tracking
```cpp
// Use tcmalloc or custom allocator hooks
size_t get_allocation_count() {
    return custom_allocator::allocation_count();
}
```

### Latency Measurement
- Use Google Benchmark's built-in timing
- Minimum 10ms per benchmark for stability
- Report p50, p95, p99 for critical paths

### Structural Sharing Measurement
```cpp
size_t count_shared_nodes(handle root1, handle root2) {
    // Compare pointer identity of box handles
    // Same pointer = shared node
    // Traverse and count
}
```

## Appendix B: Example Usage

```cpp
// Create zipper and navigate
imz::Zipper<TestNode> z(root);
auto z2 = z.down(0).down(1).right();

// Edit with overlay
z2.begin_overlay()
  .insert_child(0, make_node(42))
  .remove_child(3)
  .append_child(make_node(99))
  .commit();

// Result: New tree with edits applied
// Original tree unchanged (persistent)
// 95%+ nodes shared between trees
```

---

END OF SPECIFICATION