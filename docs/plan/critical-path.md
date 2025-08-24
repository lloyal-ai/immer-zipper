# Critical Path: Incremental Calibrate-Ready Implementation

**Status:** Implementation Plan  
**Created:** 2025-08-24  
**Purpose:** Risk-mitigated incremental path from current state to Calibrate-ready  

> **Note:** This document focuses on execution phases and project management. For technical implementation details, see `immer-zipper-calibrate-ready.md` (the spec). References to specific spec sections are provided throughout.  

## Executive Summary

Transform the existing immer-zipper implementation to meet Calibrate-ready requirements through 5 incremental phases. Each phase de-risks specific aspects, includes comprehensive testing, and must be fully closed before proceeding.

**Key Principle:** Each phase produces a working, tested system that's strictly better than the previous phase.

---

## Phase 0: Baseline Assessment & Infrastructure (2 days)

### Objective
Establish measurement infrastructure and baseline performance metrics without changing functionality.

### Deliverables
1. **Allocation Tracking Infrastructure**
   - Implement tracking allocator (see spec section 2.4: zipper_config.hpp)
   - Use IMZ_TRACK_ALLOCS macro for conditional compilation
   - Track both allocation count and bytes allocated

2. **Performance Baseline Tests**
   ```cpp
   // tests/performance/test_baseline.cpp
   TEST_CASE("Baseline - Current allocation behavior") {
       // Measure current allocations during navigation
       // Document as baseline for comparison
   }
   ```

3. **Benchmark Harness**
   - Add allocation tracking to existing benchmarks
   - Record baseline timings for all operations
   - Create performance regression detection

### Testing Gates
- [ ] Allocation tracker correctly counts all allocations
- [ ] Baseline metrics recorded for: navigation, modification, commit
- [ ] Existing tests still pass with tracking enabled
- [ ] Performance within 5% of non-tracked version

### Exit Criteria
- Measurement infrastructure operational
- Baseline documented in `docs/performance/baseline.md`
- CI can detect performance regressions

---

## Phase 1: Zero-Allocation Navigation Core (3 days)

### Objective
Replace breadcrumb storage with Abseil InlinedVector; **default inline cap = 64 (configurable IMZ_INLINE_PATH_CAP)**; zero-alloc nav guaranteed for depth ≤ cap.

### Deliverables
1. **InlinedVector Implementation**
   - Add Abseil's InlinedVector support (see spec section 2.3)
   - Configure IMZ_INLINE_PATH_CAP with default 64
   - Ensure allocator support for tracking

2. **Modified Zipper Core**
   - Replace `immer::vector<breadcrumb>` with `inlined_vector` (see spec section 2.6)
   - Use traits allocator with proper rebind
   - Ensure `children()` returns const ref to avoid copies
   - Add size check in tests: `sizeof(Zipper) ≤ 8 KiB`

3. **Zero-Allocation Tests**
   - Verify zero allocations for depth < IMZ_INLINE_PATH_CAP
   - Test allocation behavior when exceeding inline capacity
   - Guard tests with `#ifdef IMZ_TRACK_ALLOCS` (see spec section 5.1)

4. **API Compatibility Aliases**
   - Add method aliases for TransientZipper compatibility (see spec section 2.4)
   - `modify_focus()` → `modify()`
   - `is_dirty()` → `is_modified()`

### Risk Mitigation
- Keep old implementation available via compile flag
- Test both implementations in parallel
- Start with cap=64, optionally increase for special builds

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

## Phase 2: TransientZipper Compatibility (2 days)

### Objective
Ensure TransientZipper works correctly with zero-allocation base.

### Deliverables
1. **TransientZipper Validation**
   - **Pre-requisite**: Ensure LeafPatchImpl/SpineTxnImpl have real bodies (no TODOs)
   - Verify LeafPatch mode with new zipper
   - Verify SpineTxn mode with new zipper
   - Ensure promotion still works correctly
   - **Critical**: Verify commit() returns zipper at same logical focus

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
- [ ] LeafPatch operations remain O(1)
- [ ] SpineTxn navigation doesn't trigger base allocations
- [ ] Promotion from LeafPatch to SpineTxn works
- [ ] Commit produces correct tree
- [ ] Microbeam benchmark shows improvement

### Exit Criteria
- TransientZipper fully compatible with zero-alloc base
- Performance gains realized in speculation patterns
- All transient tests passing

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
   - Configure performance-gates job with Windows and Linux matrix (see spec section 5.1)
   - Build with Release mode and -O3 optimization
   - Enable IMZ_TRACK_ALLOCS for allocation testing
   - Use `ctest` for cross-platform compatibility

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

---

## Decision Points

After each phase, evaluate:
1. Should we continue to next phase?
2. Are there discovered issues to address?
3. Is the improvement worth the complexity?
4. Should we adjust the approach?

**Key principle:** It's better to ship Phase 1-3 improvements than to get stuck trying to achieve perfection in Phase 5.