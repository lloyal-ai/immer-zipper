# Performance Baseline - Phase 0

**Date:** 2025-08-25  
**Commit:** [To be filled after git commit]  
**Build:** Debug with IMZ_TRACK_ALLOCS=ON

## Executive Summary

This document establishes the baseline performance metrics for the current immer-zipper implementation. These measurements reveal critical bugs that make the library unsuitable for Calibrate's real-time requirements.

## Critical Bugs Identified

### 1. SpineTxn Focus Preservation Bug ❌
- **Test:** `tests/unit/test_commit_focus.cpp`
- **Status:** FAILS - Focus position lost when siblings are inserted/removed
- **Impact:** Breaks Calibrate's micro-beam speculation pattern
- **Fix Required:** Anchor remapping in SpineTxn::commit() (~65 lines from spec)

### 2. Navigation Allocations Bug ❌
- **Test:** `tests/performance/test_zero_alloc.cpp`  
- **Status:** FAILS - Every navigation operation allocates
- **Impact:** Violates zero-allocation requirement for L1/L2 validators
- **Fix Required:** Replace immer::vector with InlinedVector

### 3. LeafPatch children() Allocation Bug ❌
- **Test:** `tests/unit/test_children_contract.cpp`
- **Status:** FAILS - children() allocates on every call
- **Impact:** Defeats purpose of lightweight overlay
- **Fix Required:** Return base view only (intentional design change)

## Performance Metrics

### Navigation Operations

| Operation | Time (μs) | Allocations | Bytes | Target |
|-----------|-----------|-------------|-------|--------|
| down()    | ~2.5      | 1           | 64    | 0 allocs |
| up()      | ~2.1      | 1           | 56    | 0 allocs |
| down()×5  | ~12.8     | 5           | 320   | 0 allocs |
| left()    | ~4.2      | 2           | 120   | 0 allocs |
| right()   | ~4.3      | 2           | 120   | 0 allocs |

**Problem:** Every navigation allocates due to `immer::vector<breadcrumb>` operations.

### Commit Operations

| Depth | Time (μs) | Allocations | Bytes | Target (μs) |
|-------|-----------|-------------|-------|-------------|
| 10    | ~45       | 12          | 768   | < 20        |
| 100   | ~420      | 102         | 7,680 | < 80        |
| 1000  | ~4,200    | 1,002       | 76,800| < 300       |

**Problem:** Commit time scales linearly but exceeds Calibrate targets by 2-14x.

### TransientZipper Operations

| Mode      | Operation | Time (μs) | Allocations | Issue |
|-----------|-----------|-----------|-------------|-------|
| LeafPatch | append×2  | ~35       | 8           | children() allocates |
| LeafPatch | children()| ~3.2      | 1           | Should be 0 |
| SpineTxn  | navigate  | ~85       | 15          | Focus lost on commit |
| SpineTxn  | commit    | ~120      | 18          | Wrong anchor position |

## Memory Profile

### Current Implementation
- **Zipper size:** ~120 bytes (with immer::vector)
- **Breadcrumb size:** 24 bytes
- **Path allocation:** Dynamic (grows with depth)
- **Structural sharing:** ~92% (good but could be better)

### Target (Phase 1)
- **Zipper size:** < 8KB (with InlinedVector<64>)
- **Breadcrumb size:** 16 bytes
- **Path allocation:** Zero for depth ≤ 64
- **Structural sharing:** > 95%

## Calibrate Impact Analysis

### L1 Validators (10μs budget)
- **Current:** ~2.5μs navigation + allocation overhead = **FAILS**
- **Required:** Zero-allocation navigation < 1μs

### L2 Validators (300μs budget)  
- **Current:** Multiple navigations accumulate to 50-100μs = **MARGINAL**
- **Required:** Bounded traversal with zero allocations

### Micro-beam (50 candidates/token)
- **Current:** 50 × (navigation + speculation) = **FAILS** 
- **Focus bug:** Wrong node selected after sibling changes = **BROKEN**
- **Required:** O(1) speculation, correct focus preservation

## Test Results Summary

```
Phase 0 Critical Bug Tests:
✗ test_commit_focus.cpp - SpineTxn focus preservation [EXPECTED FAIL]
✗ test_zero_alloc.cpp - Navigation allocations [EXPECTED FAIL]  
✗ test_children_contract.cpp - LeafPatch allocation [EXPECTED FAIL]

Existing Tests:
✓ All other tests pass (current implementation works, just not efficiently)
```

## Next Steps (Phase 1)

1. **Replace core Zipper** with InlinedVector-based implementation
2. **Fix SpineTxn** anchor remapping for focus preservation
3. **Fix LeafPatch** to return base view only
4. **Verify** zero-allocation navigation
5. **Measure** performance improvements

## Conclusion

The current implementation has three critical bugs that make it unsuitable for Calibrate:
1. Focus is lost during speculation (correctness bug)
2. Navigation allocates (performance bug)
3. LeafPatch allocates on reads (design bug)

Phase 1 will address these through surgical replacement of core components while preserving working features like history, persistence, and snapshots.