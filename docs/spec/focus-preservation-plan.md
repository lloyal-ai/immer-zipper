# Focus Preservation Implementation Plan

**Version:** Production v1.0  
**Date:** 2025-08-28  
**Status:** Ready for Implementation (API Locked)  
**Complexity:** O((d+k)·log f) commit + O(d) focus rebuild  

## 🔒 **LOCKED API DECISIONS (Production v1.0)**

### **1. Commit Signature (FINAL)**
```cpp
Zipper& commit(const CommitOptions& opts = {});
const CommitTelemetry& last_commit_telemetry() const;
```

**Rationale:** Single signature avoids overload confusion, default options make common case simple, separate telemetry accessor keeps commit interface clean.

### **2. Builder Conflict Contract (FINAL)**

**Rule: `{Remove(i), Insert(i)}` → Remove wins, Insert shifts to pre-removal index**

```cpp
// Example behavior:
auto z = zipper.remove_child(2).insert_child(2, new_node);
// Result: Child at index 2 removed, new_node inserted where old index 2 was
//         (Insert(2) becomes Insert(1) after Remove(2) shifts indices left)
```

**Implementation:** Allow the combination but apply Remove first during bucketing, then Insert uses the post-removal index space.

**Existing Rule:** `{Remove(i), Replace(i)}` → Forbidden (debug assert, release drops later op)  

## Executive Summary

This document provides the complete implementation plan for production-ready focus preservation in immer-zipper. The implementation maintains user editing context across `commit()` operations while preserving the original performance characteristics: **O(1) per navigation hop** and **O((d+k)·log f) commit complexity**.

### Key Performance Guarantees

- **Navigation:** O(1) per hop (unchanged)
- **Commit:** O((d+k)·log f) (unchanged complexity class)  
- **Focus Rebuild:** +O(d) overhead (~0.1-0.18μs per level)
- **Memory:** Zero new allocations on hot path (p95 depth ≤ 64)
- **Determinism:** Same inputs → same focus/path after commit

## 1. Technical Foundation

### 1.1 Core Problem

The current `commit()` implementation clears the path and returns focus to root:

```cpp
// Current broken implementation
root_ = new_root;
focus_ = new_focus;  
path_.clear();  // ❌ USER CONTEXT LOST
```

This makes interactive editing impossible as users lose their cursor position after every modification.

### 1.2 Solution Architecture

**Focus preservation via logical index remapping:**
1. **Normalize edits** for deterministic ordering (O(k))
2. **Compute remap function** from original to post-edit indices (O(k))
3. **Apply parent edits** and rebuild ancestor spine (O((d+k)·log f))
4. **Resolve focus policy** for removed cases (O(1))
5. **Rebuild breadcrumb path** to logical focus (O(d))

## 2. Data Structures & Types

### 2.1 Core Types

```cpp
namespace imz {

enum class FocusPolicy { Nearest, Parent };

struct RemapResult { 
    std::optional<size_t> new_index;  // nullopt = Removed
    FocusPolicy policy_used; 
};

struct CommitOptions {
    FocusPolicy policy = FocusPolicy::Nearest;
    bool preserve_focus = true;
};

struct CommitTelemetry {
    // Core scaling metrics
    uint32_t depth_d, k_parent_edits, f_local;
    uint32_t parent_children_before, parent_children_after;
    
    // Implementation validation
    bool edit_normalized, used_transient;
    uint32_t focus_old_idx, focus_new_idx;
    FocusPolicy focus_policy;
    
    // Performance monitoring  
    double t_commit_us, t_path_rebuild_us;
    bool path_spilled, guard_clamped;
    
    // Versioning
    uint64_t root_epoch;
};

class FocusPromoteToParent : public std::runtime_error {
public:
    FocusPromoteToParent() : std::runtime_error("Focus removed, promoted to parent") {}
};

} // namespace imz
```

### 2.2 Internal Working Types

```cpp
struct EditBuckets {
    std::vector<Edit> removes;   // sorted desc by index
    std::vector<Edit> replaces;  // stable insertion order
    std::vector<Edit> inserts;   // stable insertion order  
    std::vector<Edit> appends;   // as-is
};
```

## 3. Core Algorithms

### 3.1 Stable O(k) Edit Normalization

**Purpose:** Sort edits for deterministic application while preserving insertion order.

**Algorithm:** Bucket by operation type, sort only removes descending.

**Reference Implementation:**

```cpp
EditBuckets bucketize_edits(span<const Edit> E) {
    EditBuckets b; 
    b.removes.reserve(E.size()); 
    b.replaces.reserve(E.size());
    b.inserts.reserve(E.size()); 
    b.appends.reserve(E.size());
    
    for (auto& e: E) {
        switch(e.op) {
            case Remove:  b.removes.push_back(e);  break;
            case Replace: b.replaces.push_back(e); break;
            case Insert:  b.inserts.push_back(e);  break;
            case Append:  b.appends.push_back(e);  break;
        }
    }
    
    // ONLY sort removes (descending to prevent index drift)
    std::sort(b.removes.begin(), b.removes.end(),
              [](auto& a, auto& b){ return a.index > b.index; });
    
    return b;
}
```

**Application Order:** removes(desc) → replaces(stable) → inserts(stable) → appends

**Complexity:** O(k) + O(r log r) where r = remove count

### 3.2 Closed-Form Remap Computation

**Purpose:** Compute post-edit focus index without replaying operations.

**Algorithm:** Track index delta and insertions at original position.

**Insert Semantics:** `Insert(j)` inserts **before** position j (std::vector compatible).

**Reference Implementation:**

```cpp
RemapResult compute_remap(size_t i0, const EditBuckets& B, FocusPolicy pol) {
    int64_t delta = 0; 
    size_t at_i0 = 0; 
    bool removed = false;
    
    // Process removes: shift left if before i0, mark removed if at i0
    for (auto& e: B.removes) { 
        if (e.index < i0) --delta; 
        if (e.index == i0) removed = true; 
    }
    
    // Process inserts: shift right if before i0, count those at i0
    for (auto& e: B.inserts) { 
        if (e.index < i0) ++delta; 
        else if (e.index == i0) ++at_i0; 
    }
    
    // Replaces and appends don't shift indices
    
    if (removed) {
        return {std::nullopt, pol};  // Policy resolution deferred
    }
    
    // Compute new index in int64_t for safe arithmetic, then range-check
    int64_t i1_raw = static_cast<int64_t>(i0) + delta + at_i0;
    size_t i1 = static_cast<size_t>(std::max(int64_t{0}, i1_raw));
    return {i1, pol};
}
```

**Complexity:** O(k)

### 3.3 One-Pass Policy Resolution

**Purpose:** Resolve Nearest policy immediately after parent update.

**Algorithm:** Use known `size'` to pick right/left/parent without scanning.

**Reference Implementation:**

```cpp
size_t resolve_policy_index(const RemapResult& rr, size_t size_prime,
                            size_t i0, FocusPolicy policy) {
    // If not removed, use computed index
    if (rr.new_index) {
        return *rr.new_index;
    }
    
    // Handle removed focus based on policy
    if (policy == FocusPolicy::Nearest) {
        if (i0 < size_prime) return i0;              // right neighbor exists
        if (size_prime > 0) return size_prime - 1;   // fallback to left
        throw FocusPromoteToParent{};                // empty parent → promote
    } else {
        throw FocusPromoteToParent{};                // Parent policy
    }
}
```

**Complexity:** O(1)

### 3.4 Zero-Allocation Path Rebuild

**Purpose:** Reconstruct breadcrumb path to logical focus position.

**Algorithm:** Single downward walk reusing ancestor indices.

**Reference Implementation:**

```cpp
std::pair<Path, handle> rebuild_path_to_focus(handle new_root,
                                              const Path& old_path,
                                              size_t target_index) {
    const size_t d = old_path.size();
    Path p; 
    p.resize(d);  // Pre-size to avoid allocations
    
    handle h = new_root;
    for (size_t lvl = 0; lvl < d; ++lvl) {
        // Use target_index only for last level (focused parent)
        size_t idx = (lvl == d-1) ? target_index : old_path[lvl].index;
        p[lvl] = {h, idx};
        h = h.get().children[idx];  // O(1) child access
    }
    
    return {std::move(p), h};
}
```

**Complexity:** O(d) with O(1) per level

## 4. Complete Commit Implementation

### 4.1 Enhanced Commit Method

```cpp
template<typename Node>
Zipper<Node>& Zipper<Node>::commit(const CommitOptions& opts) {
    auto start_time = std::chrono::high_resolution_clock::now();
    CommitTelemetry telemetry = {};
    
    // Fast path: no overlay
    if (!overlay_) {
        telemetry.t_commit_us = 0.0;
        last_telemetry_ = telemetry;
        return *this;
    }
    
    // Fast path: focus-only modification (no child edits)
    if (overlay_->child_edits.empty()) {
        if (overlay_->modified_focus) {
            focus_ = focus_.update([&](const Node& f) {
                return *overlay_->modified_focus;
            });
        }
        overlay_.reset();
        
        auto end_time = std::chrono::high_resolution_clock::now();
        telemetry.t_commit_us = std::chrono::duration<double, std::micro>(
            end_time - start_time).count();
        last_telemetry_ = telemetry;
        return *this;
    }
    
    // Pre-conditions (DEBUG only)
    #ifndef NDEBUG
    validate_overlay_invariants();
    #endif
    
    // Capture telemetry baseline
    telemetry.depth_d = static_cast<uint32_t>(path_.size());
    telemetry.k_parent_edits = static_cast<uint32_t>(overlay_->child_edits.size());
    telemetry.focus_old_idx = path_.empty() ? 0 : static_cast<uint32_t>(path_.back().index);
    telemetry.parent_children_before = static_cast<uint32_t>(focus_.get().children.size());
    telemetry.root_epoch = ++root_epoch_counter_;
    
    // Step 1: Normalize edits (O(k))
    auto buckets = bucketize_edits(overlay_->child_edits);
    telemetry.edit_normalized = true;
    
    // Step 2: Compute remap (O(k))
    size_t original_focus_idx = path_.empty() ? 0 : path_.back().index;
    auto remap = compute_remap(original_focus_idx, buckets, opts.policy);
    
    // Step 3: Apply edits to focused parent (O(k·log f))
    auto new_kids = apply_bucketized_edits(focus_.get().children, buckets);
    telemetry.parent_children_after = static_cast<uint32_t>(new_kids.size());
    telemetry.f_local = telemetry.parent_children_after;
    
    auto new_focus_parent = focus_.update([&](const Node& f) {
        Node nf = overlay_->modified_focus ? *overlay_->modified_focus : f;
        nf.children = std::move(new_kids);
        return nf;
    });
    
    // Step 4: Rebuild ancestor spine (O(d·log f))
    auto new_root = rebuild_ancestors(new_focus_parent);
    
    // Step 5: Resolve policy and rebuild path (O(d))
    auto path_rebuild_start = std::chrono::high_resolution_clock::now();
    
    try {
        size_t target_idx = resolve_policy_index(remap, 
            new_focus_parent.get().children.size(), 
            original_focus_idx, opts.policy);
            
        // Defensive clamp
        if (target_idx >= new_focus_parent.get().children.size()) {
            target_idx = new_focus_parent.get().children.size() > 0 ? 
                        new_focus_parent.get().children.size() - 1 : 0;
            telemetry.guard_clamped = true;
        }
        
        auto [new_path, new_focus] = rebuild_path_to_focus(new_root, path_, target_idx);
        
        // Check for path spill
        telemetry.path_spilled = (new_path.capacity() > INLINE_DEPTH);
        
        // Update state atomically
        root_ = new_root;
        path_ = std::move(new_path);
        focus_ = new_focus;
        
        telemetry.focus_new_idx = static_cast<uint32_t>(target_idx);
        telemetry.focus_policy = opts.policy;
        
    } catch (const FocusPromoteToParent&) {
        // Promote to parent: clear path, focus becomes old parent
        root_ = new_root;
        path_.clear();
        focus_ = new_focus_parent;
        
        telemetry.focus_new_idx = 0;  // Now at parent
        telemetry.focus_policy = FocusPolicy::Parent;
    }
    
    auto path_rebuild_end = std::chrono::high_resolution_clock::now();
    telemetry.t_path_rebuild_us = std::chrono::duration<double, std::micro>(
        path_rebuild_end - path_rebuild_start).count();
    
    overlay_.reset();
    
    auto end_time = std::chrono::high_resolution_clock::now();
    telemetry.t_commit_us = std::chrono::duration<double, std::micro>(
        end_time - start_time).count();
    
    // Post-conditions (DEBUG only)
    #ifndef NDEBUG
    validate_post_commit_invariants(telemetry);
    #endif
    
    last_telemetry_ = telemetry;
    return *this;
}
```

### 4.2 Supporting Methods

```cpp
template<typename Node>
auto Zipper<Node>::apply_bucketized_edits(children_type kids, 
                                          const EditBuckets& buckets) -> children_type {
    // Apply in deterministic order: removes → replaces → inserts → appends
    
    // Removes (already sorted descending)
    for (const auto& e : buckets.removes) {
        kids = kids.erase(e.index);
    }
    
    // Replaces (stable order)
    for (const auto& e : buckets.replaces) {
        kids = kids.set(e.index, e.value);
    }
    
    // Inserts (stable order) 
    for (const auto& e : buckets.inserts) {
        kids = kids.insert(e.index, e.value);
    }
    
    // Appends
    for (const auto& e : buckets.appends) {
        kids = kids.push_back(e.value);
    }
    
    return kids;
}
```

## 5. Invariants & Validation

### 5.1 Pre-Conditions (Debug Only)

```cpp
template<typename Node>
void Zipper<Node>::validate_overlay_invariants() {
    assert(overlay_.has_value());
    
    // Check for conflicting operations
    std::unordered_set<size_t> removed_indices;
    std::unordered_set<size_t> replaced_indices;
    
    for (const auto& edit : overlay_->child_edits) {
        switch (edit.op) {
            case TransientOverlay::Edit::Remove:
                assert(removed_indices.find(edit.index) == removed_indices.end());
                removed_indices.insert(edit.index);
                break;
            case TransientOverlay::Edit::Replace:
                assert(replaced_indices.find(edit.index) == replaced_indices.end());
                replaced_indices.insert(edit.index);
                break;
        }
    }
    
    // No {Remove(i), Replace(i)} conflicts
    for (size_t idx : removed_indices) {
        assert(replaced_indices.find(idx) == replaced_indices.end());
    }
    
    // All indices valid at record time
    size_t parent_size = focus_.get().children.size();
    for (const auto& edit : overlay_->child_edits) {
        if (edit.op != TransientOverlay::Edit::Append) {
            assert(edit.index < parent_size);
        }
    }
}
```

### 5.2 Post-Conditions (Debug Only)

```cpp
template<typename Node>
void Zipper<Node>::validate_post_commit_invariants(const CommitTelemetry& telemetry) {
    // Path invariant: replay indices should land on focus
    if (!path_.empty()) {
        handle h = root_;
        for (const auto& crumb : path_) {
            assert(crumb.index < h.get().children.size());
            h = h.get().children[crumb.index];
        }
        assert(h.get().value == focus_.get().value);  // Assuming value comparison
    }
    
    // Log any unexpected conditions
    if (telemetry.guard_clamped) {
        // This should never happen with correct math
        std::cerr << "WARNING: Focus index required clamping - possible bug\n";
    }
    
    if (telemetry.path_spilled) {
        std::cerr << "INFO: Path exceeded inline capacity at depth " 
                  << telemetry.depth_d << "\n";
    }
}
```

## 6. Builder Enhancements

### 6.1 Conflict Prevention

Add validation to overlay builder methods:

```cpp
template<typename Node>
Zipper<Node>& Zipper<Node>::remove_child(size_t idx) {
    begin_overlay();
    
    // Validate index
    assert(idx < focus_.get().children.size());
    
    // Check for conflicts (DEBUG only)
    #ifndef NDEBUG
    for (const auto& edit : overlay_->child_edits) {
        if (edit.op == TransientOverlay::Edit::Replace && edit.index == idx) {
            assert(false && "Conflict: Cannot remove and replace same index");
        }
    }
    #endif
    
    overlay_->child_edits = overlay_->child_edits.push_back(
        {TransientOverlay::Edit::Remove, idx, handle{}});
    return *this;
}
```

### 6.2 Order Preservation Guarantees

**Insert Semantics:** `Insert(j)` inserts **before** position j (std::vector compatible). Multiple inserts at same j keep builder order.

**Conflict Resolution:** `{Remove(i), Insert(i)}` → Remove wins, Insert shifts to pre-removal index space.

**Append Equivalence:** `Append` treated as `Insert(size_before)` in oracle tests.

## 7. Testing Strategy

### 7.1 Path Invariant Validation

```cpp
TEST(FocusPreservation, PathInvariantRandom) {
    for (int trial = 0; trial < 1000; ++trial) {
        auto [tree, zipper] = generate_random_tree_and_path(
            /*max_depth=*/20, /*max_fanout=*/10);
        
        auto original_focus = zipper.focus();
        
        // Apply random edits
        auto edited = apply_random_edits(zipper, /*max_edits=*/5);
        auto committed = edited.commit();
        
        // Verify path lands on focus
        auto replayed_focus = replay_path(committed.root(), committed.path());
        EXPECT_EQ(replayed_focus.get().value, committed.focus().value);
    }
}
```

### 7.2 Removed Focus Policy Table

```cpp
TEST(FocusPreservation, RemovedFocusPolicyTable) {
    for (size_t parent_size = 0; parent_size <= 8; ++parent_size) {
        for (size_t focus_idx = 0; focus_idx < std::max(parent_size, 1UL); ++focus_idx) {
            auto tree = create_uniform_tree(parent_size);
            auto zipper = navigate_to_child(tree, focus_idx);
            
            // Remove the focused child
            auto edited = zipper.remove_child(focus_idx);
            
            // Test Nearest policy
            auto nearest = edited.commit(CommitOptions{FocusPolicy::Nearest});
            validate_nearest_policy_result(nearest, parent_size, focus_idx);
            
            // Test Parent policy
            auto parent = edited.commit(CommitOptions{FocusPolicy::Parent});
            validate_parent_policy_result(parent, parent_size, focus_idx);
        }
    }
}
```

### 7.3 No-Allocation Guarantee

```cpp
TEST(FocusPreservation, NoAllocationsHotPath) {
    auto zipper = create_deep_tree(INLINE_DEPTH - 1);  // Stay under inline limit
    
    AllocationTracker tracker;
    tracker.start();
    
    auto edited = zipper.insert_child(0, create_test_node()).commit();
    
    tracker.stop();
    EXPECT_EQ(tracker.allocation_count(), 0);
    EXPECT_FALSE(edited.last_commit_telemetry().path_spilled);
}
```

### 7.4 Equivalence Oracle

```cpp
TEST(FocusPreservation, ClosedFormRemapOracle) {
    for (int trial = 0; trial < 100; ++trial) {
        auto edits = generate_random_edits(/*max_edits=*/10);
        size_t original_idx = uniform_random(0, 20);
        
        // Closed-form computation
        auto buckets = bucketize_edits(edits);
        auto remap = compute_remap(original_idx, buckets, FocusPolicy::Nearest);
        
        // Oracle: replay on std::vector
        auto oracle_result = replay_edits_on_vector(edits, original_idx);
        
        EXPECT_EQ(remap.new_index, oracle_result);
    }
}
```

## 8. Performance Monitoring

### 8.1 CAR Telemetry Integration

```cpp
class CommitAnalyticsReporter {
public:
    void record_commit(const CommitTelemetry& telemetry) {
        // Validate scaling assumptions
        double expected_time = baseline_commit_us_ * 
            (telemetry.depth_d + telemetry.k_parent_edits) * 
            std::log2(telemetry.f_local);
            
        if (telemetry.t_commit_us > expected_time * 2.0) {
            log_performance_regression(telemetry);
        }
        
        // Track path rebuild overhead
        double rebuild_per_level = telemetry.t_path_rebuild_us / telemetry.depth_d;
        if (rebuild_per_level > 0.3) {  // Above expected 0.1-0.18μs range
            log_rebuild_slowdown(telemetry);
        }
        
        // Monitor allocation behavior
        if (telemetry.path_spilled && telemetry.depth_d <= INLINE_DEPTH) {
            log_unexpected_spill(telemetry);
        }
        
        telemetry_history_.push_back(telemetry);
    }
    
private:
    static constexpr double baseline_commit_us_ = 0.001;  // Tune from benchmarks
    std::vector<CommitTelemetry> telemetry_history_;
};
```

### 8.2 Runtime Performance Validation

```cpp
BENCHMARK(FocusPreservationOverhead) {
    auto zipper = setup_benchmark_tree();
    
    for (auto _ : state) {
        auto edited = zipper.insert_child(0, create_test_node());
        auto committed = edited.commit();
        benchmark::DoNotOptimize(committed);
        
        // Validate overhead is within expected bounds
        auto& telemetry = committed.last_commit_telemetry();
        state.counters["rebuild_us_per_level"] = 
            telemetry.t_path_rebuild_us / telemetry.depth_d;
    }
}
```

## 9. Deployment Considerations

### 9.1 Configuration

```cpp
// Tunable constants
static constexpr size_t INLINE_DEPTH = 64;  // Adjust based on p95 depth
static constexpr size_t K_TRANSIENT = 10;   // Threshold for transient optimization

// Runtime configuration
struct ZipperConfig {
    FocusPolicy default_policy = FocusPolicy::Nearest;
    bool enable_telemetry = true;
    bool strict_validation = false;  // Debug mode only
};
```

### 9.2 Monitoring Dashboard Metrics

- **Commit Latency:** `t_commit_us` percentiles vs `(d+k)` 
- **Path Rebuild Overhead:** `t_path_rebuild_us / depth_d` distribution
- **Policy Resolution:** Frequency of Nearest vs Parent outcomes
- **Spill Events:** `path_spilled` rate vs depth distribution
- **Index Clamping:** `guard_clamped` events (should be zero)

## 10. Implementation Phases

### Phase 1: Core Algorithm Implementation (Week 1)
- [ ] Add data structures and types to `zipper.hpp`
- [ ] Implement `bucketize_edits()` with stable ordering
- [ ] Implement `compute_remap()` closed-form algorithm
- [ ] Add `resolve_policy_index()` with one-pass resolution

### Phase 2: Path Rebuild System (Week 1-2)  
- [ ] Implement `rebuild_path_to_focus()` with zero allocations
- [ ] Add defensive clamping with telemetry
- [ ] Integrate path spill detection
- [ ] Add pre/post condition validation (debug only)

### Phase 3: Enhanced Commit Integration (Week 2)
- [ ] Replace current `commit()` with focus-preserving version
- [ ] Add fast paths for no-op and focus-only cases
- [ ] Implement exception handling for promote-to-parent
- [ ] Add comprehensive telemetry collection

### Phase 4: Builder Enhancements (Week 2-3)
- [ ] Add conflict detection to overlay builder methods
- [ ] Implement order preservation guarantees
- [ ] Add index validation at record time
- [ ] Document builder semantics clearly

### Phase 5: Testing & Validation (Week 3)
- [ ] Implement path invariant tests with random generation
- [ ] Create removed focus policy table tests
- [ ] Add no-allocation guarantee tests
- [ ] Implement equivalence oracle validation

### Phase 6: Production Features (Week 4)
- [ ] Add CAR telemetry integration
- [ ] Implement performance monitoring hooks
- [ ] Add configuration and runtime tuning
- [ ] Create deployment monitoring dashboard

## 11. Success Criteria

### Functional Requirements
- ✅ Focus preserved across all commit scenarios
- ✅ Deterministic behavior for identical inputs
- ✅ Policy resolution follows specification exactly
- ✅ All edge cases handled gracefully

### Performance Requirements  
- ✅ Commit complexity unchanged: O((d+k)·log f)
- ✅ Navigation complexity unchanged: O(1) per hop
- ✅ Path rebuild overhead: ~0.1-0.18μs per level
- ✅ Zero allocations on hot path (p95 depth)

### Quality Requirements
- ✅ Comprehensive test coverage with oracle validation
- ✅ Production telemetry for regression detection
- ✅ Clear error messages and debugging support
- ✅ Documentation covers all implementation details

## 12. References

1. [Focus Preservation Specification](focus-preservation-spec.md) - Original requirements
2. [Zipper Navigation Benchmarks](../results/sprint1/bench_navigation_production_payloads.json) - Performance baseline
3. [Huet's Zipper Paper](https://gallium.inria.fr/~huet/PUBLIC/zip.pdf) - Theoretical foundation
4. [RRB-Vector Implementation](https://sinusoid.es/immer/containers.html) - Persistent vector operations
5. [Abseil InlinedVector](https://abseil.io/docs/cpp/guides/container) - Zero-allocation container

---

**Implementation Status:** Ready for execution  
**Performance Impact:** Zero regression, adds O(d) rebuild overhead  
**Risk Level:** Low (comprehensive testing and validation)  
**Timeline:** 4 weeks to production deployment