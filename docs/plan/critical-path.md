# Critical Path: Incremental Calibrate-Ready Implementation

**Status:** Implementation Plan  
**Created:** 2025-08-24  
**Purpose:** Risk-mitigated incremental path from current state to Calibrate-ready  

> **Note:** This document focuses on execution phases and project management. For technical implementation details, see `immer-zipper-calibrate-ready.md` (the spec). References to specific spec sections are provided throughout.
>
> **Implementation Note:** Analysis has revealed that the current implementation has critical bugs that make incremental updates impossible for core components. This plan maintains the incremental principle at the system level while acknowledging that Phase 1-2 require surgical replacement of broken foundations.  

## Executive Summary

Transform the existing immer-zipper implementation to meet Calibrate-ready requirements through 5 incremental phases. Each phase de-risks specific aspects, includes comprehensive testing, and must be fully closed before proceeding.

**Key Principle:** Each phase produces a working, tested system that's strictly better than the previous phase.

---

## Calibrate's Critical Requirements

From the Calibrate whitepaper, immer-zipper must support:
1. **Micro-beam speculation**: Create multiple O(1) overlays per token (50+ candidates)
2. **Focus preservation**: Maintain position despite sibling insertions/removals  
3. **Zero-allocation reads**: L1/L2 validators have microsecond budgets (tens of μs for L1, ≤300μs for L2)
4. **Single-writer commit**: One O(depth) rebuild per token (≤300μs at depth≈1000)
5. **Cheap forks**: Heterogeneous strategies need parallel branches

Without these, Calibrate's real-time semantic validation cannot function.

---

## Current State Assessment

Analysis of the existing implementation reveals:

### Critical Bugs (Blockers for Calibrate):
1. **SpineTxn Focus Preservation Bug**: When siblings are inserted/removed, the focus position is lost because it uses stale indices. This breaks micro-beam speculation.
2. **LeafPatch Allocation Issue**: The `children()` method allocates a new vector on every call, violating microsecond budgets.
3. **Navigation Allocations**: Every `down()` allocates via `immer::vector`, breaking the "no allocation in hot path" rule.
4. **No Anchor Remapping**: Missing logic to maintain focus on the same logical node after structural changes.

### Working Features (To Preserve):
- History module with undo/redo
- Persistence/serialization module  
- Snapshots with structural sharing analysis
- Branching utilities
- Comprehensive benchmarks
- Extensive test suite

### Verdict:
The core Zipper and TransientZipper need **surgical replacement** while preserving the valuable modules built on top.

---

## Phase 0: Baseline Assessment & Infrastructure (2 days)

### Objective
Establish measurement infrastructure and baseline performance metrics without changing functionality.

### Deliverables
1. **Critical Bug Documentation with Test Mapping**
   - `unit/test_commit_focus.cpp` → SpineTxn anchor remapping bug
   - `performance/test_zero_alloc.cpp` → Navigation allocation issues
   - `unit/test_children_contract.cpp` → LeafPatch children() no-copy contract
   - Document these as Calibrate blockers
   - Note: Zero-alloc guarantees apply to **const navigation**, not handle factories

2. **Allocation Tracking Infrastructure**
   - Implement tracking allocator with Abseil-friendly traits (see spec section 2.5)
   - Use IMZ_TRACK_ALLOCS macro for conditional compilation
   - Track both allocation count and bytes allocated
   - Ensure allocator works with path storage (InlinedVector)

3. **Performance Baseline Tests**
   ```cpp
   // tests/performance/test_baseline.cpp
   TEST_CASE("Baseline - Current allocation behavior") {
       // Use std::steady_clock for all timing (avoid frequency scaling)
       auto start = std::chrono::steady_clock::now();
       // Measure current allocations during navigation
       // Document as baseline for comparison
   }
   ```

4. **Benchmark Harness**
   - Add allocation tracking to existing benchmarks
   - Record baseline timings for all operations
   - Create performance regression detection

### Testing Gates
- [ ] Critical bugs documented with failing tests
- [ ] Allocation tracker correctly counts all allocations
- [ ] Baseline metrics recorded for: navigation, modification, commit
- [ ] Existing tests still pass with tracking enabled
- [ ] Performance within 5% of non-tracked version

### Exit Criteria
- Measurement infrastructure operational
- Baseline documented in `docs/performance/baseline.md`
- CI can detect performance regressions

---

## Phase 1: Core Zipper Replacement (3 days)

### Objective
Replace the entire core Zipper implementation to fix critical bugs and achieve zero-allocation navigation. This is a **surgical replacement**, not an incremental update.

### Deliverables
1. **InlinedVector Implementation**
   - Add Abseil's InlinedVector support (see spec section 2.3)
   - Configure IMZ_INLINE_PATH_CAP with default 64
   - Ensure allocator support for tracking

2. **Replacement Zipper Core**
   - **Complete replacement** of `core/zipper.hpp` with spec version
   - New internal structure with unified State
   - Replace `immer::vector<breadcrumb>` with `inlined_vector`
   - Confirm `path_allocator` properly rebound in InlinedVector
   - **Breaking change**: Remove State/Context template parameters
   - Ensure `children()` returns const ref to avoid copies
   - Add size check in tests (not header): `sizeof(Zipper) ≤ 8 KiB`
   - Preserve public API surface where possible
   - Add migration aliases if needed (e.g., `with_focus_modified()`)

3. **Zero-Allocation Tests**
   - Verify zero allocations for depth < IMZ_INLINE_PATH_CAP
   - Test allocation behavior when exceeding inline capacity (should allocate)
   - Guard tests with `#ifdef IMZ_TRACK_ALLOCS`
   - Use `std::steady_clock` for all performance measurements

4. **API Compatibility Aliases**
   - Add method aliases for TransientZipper compatibility (see spec section 2.4)
   - `modify_focus()` → `modify()`
   - `is_dirty()` → `is_modified()`

### Risk Mitigation
- Keep old implementation for reference/comparison only
- Test both implementations side-by-side during development
- Start with cap=64, optionally increase for special builds
- No backward compatibility layer - clean break is better

### Testing Gates
- [ ] Zero allocations for navigation at depth < IMZ_INLINE_PATH_CAP
- [ ] Allocations only when exceeding inline capacity
- [ ] All existing navigation tests pass
- [ ] Performance improvement measurable (>10% faster)
- [ ] **`sizeof(Zipper) ≤ 8 KiB` (default build)**
- [ ] Zipper copies remain <0.5 μs p50

### Exit Criteria
- Navigation is allocation-free for typical depths
- No regression in functionality
- Performance improvement documented

---

## Phase 2: TransientZipper Complete Replacement (2 days)

### Objective
Replace the entire TransientZipper implementation to fix critical bugs, especially the SpineTxn focus preservation issue.

### Deliverables
1. **TransientZipper Complete Replacement**
   - **Replace** `modules/transients.hpp` entirely with spec version
   - Implement SpineTxn **anchor-remapping** for focus preservation
   - Implement **frame-based edit tracking** to fix navigation bugs
   - Fix LeafPatch `children()` to return base view (no allocation)
     - Document this intentional behavior in code comments
   - Ensure promotion from LeafPatch to SpineTxn works
   - **Critical**: Add comprehensive focus invariant tests:
     - Insert-before/remove-before around anchor
     - Multi-level edits (root + parent + focus)

2. **Allocation Budget Tests**
   ```cpp
   TEST_CASE("TransientZipper allocation budget") {
       // LeafPatch: only allocates on commit
       // SpineTxn: allocates for transient vectors
       // Verify each mode meets budget
   }
   ```

3. **Microbeam Performance Goal**
   ```cpp
   TEST_CASE("Microbeam with zero-alloc navigation") {
       // 50 candidates, 100 steps
       // Goal: 2-3x speedup (record baseline vs post-Phase-2)
       // Not a hard gate, but track improvement
   }
   ```

### Testing Gates
- [ ] **Focus invariant preserved**: Focus stays on same logical node after sibling changes
- [ ] LeafPatch `children()` returns in < 1μs (no allocation)
- [ ] SpineTxn navigation doesn't trigger base allocations
- [ ] Promotion from LeafPatch to SpineTxn works
- [ ] Commit produces correct tree at correct focus position
- [ ] Microbeam benchmark shows improvement

### Exit Criteria
- TransientZipper fully compatible with zero-alloc base
- Performance gains realized in speculation patterns
- All transient tests passing

---

## Component Strategy

### Must Replace (Critical Bugs):
- **Core Zipper**: Navigation allocates, wrong storage structure
- **TransientZipper**: Focus preservation bug, allocation issues
- **Breadcrumb type**: Incompatible structure between versions

### Can Keep (Working Features):
- **History module**: Works with any Zipper that has the right API
- **Persistence/serialization module**: Valuable feature, minor adaptation needed
- **Snapshots module**: Structural sharing analysis working
- **Branching module**: Simple utilities, easily adapted
- **Benchmarks**: Mostly reusable with minor updates
- **Test suite**: Update for new API but logic remains valid

---

## Phase 3: Performance Gates & Hard Guarantees (2 days)

### Objective
Implement hard performance gates that enforce Calibrate requirements.

### Deliverables
1. **Performance Contract Tests**
   - Implement commit depth timing tests (see spec section 4.4)
   - Test depths: 10μs, 100μs, 1000μs with 10% CI slack
   - Measure median of 200 runs with 20 warm-up iterations
   - Use `[hard_gates]` tag for CI filtering

2. **CI Integration**
   - Configure performance-gates job with full matrix:
     - Linux + Clang with libstdc++
     - Linux + Clang with libc++
     - Linux + GCC
     - macOS + Clang
     - Windows + MSVC (use /O2, not -O3)
   - Add exception-free lane: `-DIMZ_NO_EXCEPTIONS=ON`
   - Add Immer lane: `-DIMZ_WITH_IMMER=ON` for sharing tests
   - Enable IMZ_TRACK_ALLOCS for allocation testing
   - Use `ctest` with tag filters:
     - `[hard_gates]` for timing + zero-alloc
     - `[ci-gate]` for determinism (always run)

3. **Memory Sharing Verification**
   - Test structural sharing > 95% after commits
   - Compute ratio: unchanged_handles / total_handles
   - Use HandleAccessImpl::equal for identity comparison

4. **Determinism Gate**
   - Implement fixed-seed determinism test (see spec section 4.5)
   - Verify identical results with same seed (0xDEADBEEF)
   - Avoid system-dependent operations in test

### Testing Gates
- [ ] All timing requirements met on CI hardware
- [ ] Gates fail appropriately when limits exceeded
- [ ] No flakiness in measurements (use percentiles)
- [ ] Gates run on every PR

### Exit Criteria
- Hard gates enforced in CI
- Performance guarantees documented
- Calibrate-ready badge can be displayed

---

## Phase 4: API Alignment & Polish (1 day)

### Objective
Align API with blueprint specification and add missing utilities.

### Deliverables
1. **API Compatibility Layer**
   - Ensure all blueprint API methods are available
   - Method aliases already added in Phase 1 (see spec section 2.4)

2. **Persistence Utilities**
   - Generic set_child utility for container compatibility (see spec section 2.7)
   - Support both mutable (std::vector) and persistent (immer::vector) containers

3. **Documentation Updates**
   - Thread-safety guarantees
   - Performance contracts
   - Migration guide from v1

### Testing Gates
- [ ] All blueprint API methods available
- [ ] Generic child setter works with both container types
- [ ] Documentation examples compile and run
- [ ] No breaking changes to existing API

### Exit Criteria
- Full API compatibility with blueprint
- Clean separation of concerns
- Documentation complete

---

## Phase 5: Validation & Release (1 day)

### Objective
Final validation and release preparation.

### Deliverables
1. **Calibrate Integration Test**
   ```cpp
   // tests/integration/test_calibrate_ready.cpp
   TEST_CASE("Full Calibrate simulation") {
       // Use stub Frontier + stub Reducer (no CalSession deps)
       // Simulate actual Calibrate workload pattern
       // Verify all requirements met
   }
   ```

2. **Performance Report**
   ```markdown
   # Performance Validation Report
   - Navigation: 0 allocations ✓
   - Commit@10: 18μs (< 20μs) ✓
   - Commit@100: 72μs (< 80μs) ✓
   - Commit@1000: 285μs (< 300μs) ✓
   - Sharing: 96.3% (> 95%) ✓
   ```

3. **Release Artifacts**
   - Git tag: `v0.1.0-calibrate-ready`
   - Green CI badge
   - Updated README with achievements

### Testing Gates
- [ ] All phases complete and tested
- [ ] No performance regressions from baseline
- [ ] Calibrate team sign-off
- [ ] Documentation reviewed

### Exit Criteria
- Library meets all Calibrate requirements
- Performance guarantees enforced
- Ready for production use

---

## Phase Gate Checklist

Each phase must satisfy before proceeding:
- [ ] All phase tests green (unit + integration + relevant perf tags)
- [ ] Benchmarks recorded in `docs/performance/baseline.md`
- [ ] CI matrix all green (Linux/macOS/Windows + special lanes)
- [ ] CHANGELOG entry for phase
- [ ] No regression from previous phase baseline

---

## Risk Management

### Technical Risks
1. **Stack size with InlinedVector**
   - Mitigation: Start with smaller size (64), increase gradually
   - Fallback: Use heap allocation for very deep trees
   - Monitor: Static assert on sizeof(Zipper)

2. **Performance regression in other operations**
   - Mitigation: Comprehensive benchmarking at each phase
   - Fallback: Compile-time switch between implementations

3. **API compatibility issues**
   - Mitigation: Extensive testing with existing code
   - Fallback: Compatibility shim layer

4. **Core replacement compatibility**
   - Risk: Tests/benchmarks depend on old API
   - Mitigation: Update tests/benchmarks directly for new API
   - Fallback: Reference old implementation if behavior questions arise

5. **Allocator edge cases**
   - Risk: Abseil containers probe allocator traits
   - Mitigation: Add proper traits (is_always_equal, propagate_on_*)
   - Monitor: Test on MSVC/AppleClang specifically

### Schedule Risks
1. **Phase dependencies**
   - Mitigation: Each phase independently valuable
   - Fallback: Can ship partial improvements

2. **Testing discovers issues**
   - Mitigation: Fix-forward approach
   - Fallback: Revert to previous phase

---

## Success Metrics

### Quantitative
- Zero allocations for navigation (depth < IMZ_INLINE_PATH_CAP)
- Commit performance within envelopes (median with CI slack)
- 95%+ structural sharing (handle identity ratio)
- **Focus invariant preserved**: After any sibling insertion/removal, focus remains on same logical node
- **LeafPatch read performance**: children() returns in < 1μs (no allocation)
- Goal: 2-3x speedup in microbeam pattern (track but not gate)

### Qualitative
- Clean, maintainable code
- Comprehensive test coverage
- Clear documentation
- Calibrate team satisfaction

---

## Timeline

| Phase | Duration | Dependencies | Risk Level |
|-------|----------|--------------|------------|
| Phase 0 | 2 days | None | Low |
| Phase 1 | 3 days | Phase 0 | High |
| Phase 2 | 2 days | Phase 1 | Medium |
| Phase 3 | 2 days | Phase 2 | Low |
| Phase 4 | 1 day | Phase 3 | Low |
| Phase 5 | 1 day | Phase 4 | Low |

**Total: 11 days** with buffer for discoveries and fixes.

**Reality Check:** While presented as incremental, Phase 1-2 are effectively a surgical replacement of broken core components. The "incremental" nature is preserved at the module level - we keep working features while replacing the broken foundation.

---

## Migration Notes

### Behavior Changes
- LeafPatch `children()` no longer includes appended children pre-commit (by design)
- State/Context template parameters removed from Zipper
- Navigation methods now guaranteed zero-allocation within inline capacity

### Thread Safety
- Immutable operations: Safe to share across threads
- TransientZipper: NOT thread-safe (single-threaded use only)
- See `docs/thread_safety.md` for detailed guarantees

---

## Decision Points

After each phase, evaluate:
1. Should we continue to next phase?
2. Are there discovered issues to address?
3. Is the improvement worth the complexity?
4. Should we adjust the approach?

**Key principle:** It's better to ship Phase 1-3 improvements than to get stuck trying to achieve perfection in Phase 5.