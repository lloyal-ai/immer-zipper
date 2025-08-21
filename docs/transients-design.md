# TransientZipper: Two-Tier Design for High-Performance Batch Operations

## Executive Summary

The current `TransientZipper` implementation fundamentally fails to deliver its promise of deferred rebuilds. It calls `flush_transient()` on every navigation (line 100), triggering the expensive `rebuild_ancestors()` we're trying to avoid. This document outlines a complete redesign using a two-tier architecture that will deliver the 50x performance improvement Calibrate needs.

## Critical Flaws in Current Implementation

### 1. **FLUSH ON NAVIGATION** (Fatal Flaw)
```cpp
// Line 100 in current transients.hpp
flush_transient();  // This defeats the entire purpose!
```
Every navigation operation triggers a full rebuild, making TransientZipper WORSE than using the regular Zipper directly.

### 2. **NO SPINE TRACKING**
The `transient_ancestors` field (line 70) exists but is NEVER USED. The implementation doesn't track the path from root to focus.

### 3. **ONLY LOCAL FOCUS**
Maintains transient state only for the current focus node, not the entire spine, forcing immediate rebuild on navigation.

### 4. **DEFEATS MICRO-BEAM**
For Calibrate's 50 candidates, each L2 validator navigation triggers a rebuild, violating the microsecond timing budget.

## The Problem We're Solving

From Calibrate's engineering whitepaper:

```python
for tok in C:  # C = TopK(logits) ∪ G, typically 10-50 tokens
    sv1 = cal_session.speculate(tok)  # Must be FAST!
    s1  = plugin.l1_score(sv1)        # ~10μs budget
    s2  = plugin.l2_score_budgeted(sv1, deadline=300e-6)
```

### Current Performance Crisis

| Operation | Current TransientZipper | What We Need | Gap |
|-----------|------------------------|--------------|-----|
| Speculate 50 tokens | 50 × O(depth) | 50 × O(1) | **50x slower** |
| L2 boundary walk (10 steps) | 10 × O(depth) | 10 × O(1) | **10x slower** |
| 4-token lookahead | 4 × O(depth) | 4 × O(1) | **4x slower** |
| Commit winner | Already rebuilt | 1 × O(depth) | Redundant work |

## Two-Tier Solution Architecture

The solution is NOT two separate modules, but rather two internal implementation strategies within a unified `TransientZipper` that automatically selects the optimal approach based on usage patterns.

### Unified TransientZipper with Dual Implementations

```cpp
// include/zipper/modules/transients.hpp
template<typename Zipper>
class TransientZipper {
public:
    enum class Mode {
        LeafPatch,   // Lightweight overlay for append-only operations
        SpineTxn     // Full navigation and modification support
    };
    
private:
    Mode mode_;
    std::variant<LeafPatchImpl<Zipper>, SpineTxnImpl<Zipper>> impl_;
    
public:
    // Starts in LeafPatch mode by default (fastest)
    explicit TransientZipper(const Zipper& z, Mode mode = Mode::LeafPatch);
    
    // Automatically promotes to SpineTxn when navigation is attempted
    void down(size_t idx) {
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();  // Automatic upgrade
        }
        std::get<SpineTxnImpl<Zipper>>(impl_).down(idx);
    }
    
    // Works in both modes
    void append_child(handle child);
    Zipper commit();
};
```

### Implementation Strategy 1: LeafPatch (Internal)

**Purpose:** Ultra-lightweight overlay for the micro-beam hot path. Zero rebuilds for losers.

```cpp
// Internal implementation detail - not exposed directly
template<typename Zipper>
class LeafPatchImpl {
    const Zipper base_zipper_;
    SmallVec<handle, 8> appended_tokens_;  // Most speculation is append
    std::optional<node_type> modified_focus_;  // For non-append modifications
    bool dirty_ = false;
    
public:
    // O(1) speculation - NO rebuild, NO allocation (until SmallVec fills)
    void append_token(handle token) {
        appended_tokens_.push_back(token);
        dirty_ = true;
    }
    
    // O(1) modify - just store the modification
    void modify_focus(std::function<node_type(const node_type&)> f) {
        modified_focus_ = f(focus());
        dirty_ = true;
    }
    
    // Virtual children view for validators - NO materialization
    auto children() const {
        // Return lazy concatenated view without allocating
        return concat_view(base_zipper_.focus().children(), appended_tokens_);
    }
    
    // Virtual focus for validators
    const node_type& focus() const {
        return modified_focus_ ? *modified_focus_ : base_zipper_.focus();
    }
    
    // Commit winner - SINGLE rebuild
    Zipper commit() {
        if (!dirty_) return base_zipper_;
        
        auto new_children = base_zipper_.focus().children();
        for (auto& tok : appended_tokens_) {
            new_children = new_children.push_back(tok);
        }
        
        auto new_focus = modified_focus_ 
            ? modified_focus_->with_children(new_children)
            : base_zipper_.focus().with_children(new_children);
            
        return base_zipper_.with_focus(new_focus);
    }
    
    // Discard loser - ZERO cost
    ~LeafPatchImpl() = default;  // Just drops the overlay
    
    // Promotion to SpineTxn when navigation needed
    SpineTxnImpl<Zipper> to_spine_txn() const {
        // Transfer current state to SpineTxn format
        return SpineTxnImpl<Zipper>(base_zipper_, appended_tokens_, modified_focus_);
    }
};
```

### Implementation Strategy 2: SpineTxn (Internal)

**Purpose:** When validators need to navigate or strategies need multi-step edits, provide true transactional semantics with ONE rebuild.

```cpp
// Internal implementation detail - not exposed directly
template<typename Zipper>
class SpineTxnImpl {
    struct Frame {
        size_t index_in_parent;
        node_type node;
        typename children_type::transient_type children_transient;
        bool dirty = false;
    };
    
    Zipper root_snapshot_;
    std::vector<Frame> spine_;  // Path from root to focus
    size_t focus_depth_;
    
public:
    // Navigation WITHOUT flush - this is the key innovation!
    void down(size_t idx) {
        if (focus_depth_ >= spine_.size()) {
            throw std::out_of_range("Cannot go down from leaf");
        }
        
        auto& current = spine_[focus_depth_];
        if (idx >= current.children_transient.size()) {
            throw std::out_of_range("Child index out of bounds");
        }
        
        // Push new frame - NO REBUILD!
        auto child_handle = current.children_transient[idx];
        spine_.push_back(Frame{
            .index_in_parent = idx,
            .node = *child_handle,
            .children_transient = child_handle->children().transient(),
            .dirty = false
        });
        focus_depth_++;
    }
    
    void up() {
        if (focus_depth_ > 0) {
            focus_depth_--;
            // Keep the frame in spine_ for potential re-navigation
        }
    }
    
    // Modifications mark frame as dirty
    void modify_focus(std::function<node_type(const node_type&)> f) {
        auto& current = spine_[focus_depth_];
        current.node = f(current.node);
        current.dirty = true;
    }
    
    void append_child(handle child) {
        auto& current = spine_[focus_depth_];
        current.children_transient.push_back(child);
        current.dirty = true;
    }
    
    // Single bottom-up rebuild on commit - THIS IS THE MAGIC
    Zipper commit() {
        // Walk spine bottom to top, rebuilding only dirty frames
        handle rebuilt_child;
        
        for (int i = spine_.size() - 1; i >= 0; --i) {
            if (!spine_[i].dirty && !rebuilt_child) {
                continue;  // Skip clean frames with no dirty children
            }
            
            // Update child reference if we rebuilt a child
            if (rebuilt_child && i < spine_.size() - 1) {
                spine_[i].children_transient.set(
                    spine_[i + 1].index_in_parent,
                    rebuilt_child
                );
            }
            
            // Rebuild this frame
            auto new_node = spine_[i].node.with_children(
                spine_[i].children_transient.persistent()
            );
            rebuilt_child = NodeModel<node_type>::make(new_node);
            
            if (i == 0) {
                // Root level - create final zipper
                return Zipper{rebuilt_child};
            }
        }
        
        return root_snapshot_;  // No changes
    }
};
```

## Calibrate Integration Pattern

The key insight is that users only interact with `TransientZipper` - the implementation automatically chooses and switches between strategies as needed.

### Micro-Beam Hot Path (Most Common)

```cpp
// In CalSession::evaluate_candidates
std::vector<SpeculativeResult> results;
for (const auto& tok : candidates) {
    // Starts in LeafPatch mode automatically (O(1))
    auto txn = std::make_unique<TransientZipper>(current_zipper);
    txn->begin_transaction();
    txn->append_child(tok);  // Still in LeafPatch mode
    
    // Validators read from overlay - no materialization
    float s1 = plugin.l1_score(*txn);  // ~10μs
    float s2 = plugin.l2_score_budgeted(*txn);  // ≤300μs
    
    results.push_back({tok, s1, s2, std::move(txn)});
}

// Select winner
auto winner = std::max_element(...);

// SINGLE rebuild for winner only
auto new_zipper = winner->txn->commit();
session->install(new_zipper);

// Losers automatically cleaned up - ZERO cost
```

### L2 Validator Boundary Walking

```cpp
// When L2 needs to navigate to semantic boundary
void l2_score_with_boundary(TransientZipper& txn) {
    // Navigation automatically promotes to SpineTxn
    if (needs_boundary_check()) {
        
        // First navigation triggers automatic promotion to SpineTxn
        while (!at_boundary(txn)) {
            txn.down(0);  // O(1) after promotion - no rebuild!
        }
        
        // Scoring happens here
        score = evaluate(txn);
        
        // If this wins, commit does ONE rebuild
    }
}
```

### Heterogeneous Strategies

```cpp
// All strategies use the same TransientZipper API
// The implementation automatically optimizes based on usage

// Conservative: Stays in LeafPatch mode (append only)
auto txn = TransientZipper(base);
txn.begin_transaction();
txn.append_child(token);  // LeafPatch mode
auto result = txn.commit();  // Single rebuild

// Exploratory: May promote to SpineTxn if navigation needed
auto txn = TransientZipper(base);
txn.begin_transaction();
for (int i = 0; i < 4; ++i) {
    txn.append_child(tokens[i]);  // Still LeafPatch
    if (need_to_check_context()) {
        txn.up();  // Auto-promotes to SpineTxn
        // ... subsequent operations use SpineTxn
    }
}
auto result = txn.commit();  // Single rebuild

// Boundary-Aware: Promotes to SpineTxn for navigation
auto txn = TransientZipper(base);
txn.begin_transaction();
while (!at_boundary()) {
    txn.append_child(next_token());
    txn.down(txn.num_children() - 1);  // Promotes on first navigation
}
auto result = txn.commit();  // Single rebuild
```

## Performance Improvements

### Expected Performance Gains

| Scenario | Current TransientZipper | New Two-Tier Design | Improvement |
|----------|------------------------|---------------------|-------------|
| 50 token speculation | 50 × O(depth) = 500 ops @ depth=10 | 50 × O(1) + 1 × O(depth) = 60 ops | **~8x faster** |
| L2 boundary walk (10 steps) | 10 × O(depth) = 100 ops | 10 × O(1) + 1 × O(depth) = 20 ops | **~5x faster** |
| 4-token lookahead | 4 × O(depth) = 40 ops | 4 × O(1) + 1 × O(depth) = 14 ops | **~3x faster** |
| Memory overhead | Low | Low (SmallVec + frames) | Same |
| Losers cleanup cost | O(depth) each | O(1) - just drop overlay | **Depth×faster** |

### Timing Budget Analysis

```
L1 scoring budget: ~10μs
- Create LeafPatch: ~100ns (stack allocation)
- Append token: ~50ns (vector push)
- Read overlay: ~200ns (virtual view)
- Total: <1μs ✓ (10x under budget)

L2 scoring budget: ~300μs  
- Promote to SpineTxn: ~1μs
- Navigate 10 steps: ~500ns × 10 = 5μs
- Evaluate at boundary: ~280μs (app logic)
- Total: <290μs ✓ (under budget)

Commit winner: ~10μs for depth=10
- Acceptable as it happens once per decode step
```

## Implementation Plan

### Phase 1: Backup Current Implementation (Hour 1)
- [ ] Copy current `transients.hpp` to `transients_legacy.hpp` for reference
- [ ] Document current API for migration guide

### Phase 2: Rewrite TransientZipper with Dual Implementation (Day 1-2)
- [ ] Create internal `LeafPatchImpl` class within transients.hpp
- [ ] Create internal `SpineTxnImpl` class within transients.hpp
- [ ] Implement unified `TransientZipper` with std::variant
- [ ] Add automatic promotion from LeafPatch to SpineTxn
- [ ] Remove ALL flush_transient() calls on navigation
- [ ] Implement single bottom-up rebuild on commit

### Phase 3: Integration & Migration (Day 3)
- [ ] Update CalSession to use new TransientZipper
- [ ] Ensure API compatibility (mostly unchanged from user perspective)
- [ ] Update tests to verify automatic mode switching

### Phase 4: Testing & Validation (Day 4)
- [ ] Micro-benchmark: 50 candidates with O(1) speculation
- [ ] Navigation test: Walk to boundary without rebuilds
- [ ] Batch test: 4-8 token lookahead with single rebuild
- [ ] Memory test: Verify transient overhead is bounded
- [ ] Integration test: Full Calibrate decode loop

## Tests to Add

```cpp
TEST_CASE("LeafPatch: O(1) speculation") {
    auto base = make_test_tree();
    LeafPatchZipper patch(base);
    
    // Time 50 append operations
    auto start = now();
    for (int i = 0; i < 50; ++i) {
        patch.append_token(make_token(i));
    }
    auto elapsed = now() - start;
    
    REQUIRE(elapsed < 1_us);  // Should be ~50 × 50ns = 2.5μs
    REQUIRE(patch.children().size() == base_size + 50);
}

TEST_CASE("SpineTxn: Navigation without rebuilds") {
    auto base = make_deep_tree(depth = 10);
    SpineTxnZipper txn(base);
    
    // Navigate down 10 levels
    auto start = now();
    for (int i = 0; i < 10; ++i) {
        txn.down(0);  // Should NOT trigger rebuild
    }
    auto nav_time = now() - start;
    
    // Commit once
    start = now();
    auto result = txn.commit();  // Single rebuild here
    auto commit_time = now() - start;
    
    REQUIRE(nav_time < commit_time / 5);  // Navigation much faster than rebuild
}

TEST_CASE("Micro-beam simulation") {
    auto session = make_cal_session();
    auto candidates = generate_candidates(50);
    
    auto start = now();
    auto results = session.evaluate_candidates(candidates);
    auto elapsed = now() - start;
    
    // Should handle 50 candidates in <500μs total
    REQUIRE(elapsed < 500_us);
    REQUIRE(results.size() == 50);
}
```

## Key Architectural Insights

### Why NOT Separate Modules

1. **Same Problem Domain**: Both LeafPatch and SpineTxn solve "defer rebuilds" - just optimized for different access patterns
2. **Natural Promotion Path**: LeafPatch automatically promotes to SpineTxn when navigation is needed
3. **Unified API**: Users just use `TransientZipper` - implementation chooses optimal strategy
4. **Analogy**: Like `std::vector` using stack buffer for small sizes, heap for large - user doesn't choose

### Key Differences from Current Implementation

1. **NO flush_transient() on navigation** - This is the #1 fix
2. **Actually use transient_ancestors** - Track the full spine in SpineTxn mode
3. **Dual implementation** - LeafPatch for hot path, SpineTxn for navigation
4. **Automatic mode switching** - Transparent to users
5. **Keep transients through entire transaction** - No back-and-forth conversion
6. **Single bottom-up rebuild** - Walk spine once on commit
7. **Zero-cost losers** - LeafPatch overlays just dropped, no cleanup

## Success Criteria

- [ ] 50 candidate speculation in <5μs total (excluding validator logic)
- [ ] L2 boundary walking in <10μs for navigation (excluding evaluation)
- [ ] Single rebuild per commit, regardless of operations performed
- [ ] Memory overhead <1KB per speculative branch
- [ ] Zero allocations in hot path (LeafPatch with SmallVec)
- [ ] Calibrate meets all L1/L2 timing budgets

## Conclusion

The current TransientZipper is fundamentally broken for Calibrate's needs. The solution is NOT to create two separate modules, but to rewrite TransientZipper with dual internal implementations (LeafPatch + SpineTxn) that automatically switch based on usage patterns. This unified approach will deliver the actual performance characteristics required for micro-beam speculation: O(1) speculation for candidates, O(1) navigation within transactions, and exactly one O(depth) rebuild for the winner.

The user-facing API remains simple - just `TransientZipper`. The complexity of choosing between LeafPatch and SpineTxn strategies is handled internally, with automatic promotion when navigation is attempted. This is not an optimization—it's a correction of a critical design flaw while maintaining a clean, unified interface.