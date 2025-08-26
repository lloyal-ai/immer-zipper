# immer-zipper v2.0 Sprint Planning

**Status**: Active Development  
**Methodology**: Risk-First Agile with Continuous Integration  
**Total Duration**: 3 weeks (6 sprints of 2-3 days each)  
**Philosophy**: De-risk critical path first, validate early, no fake implementations  

---

## Spec Adherence Guardrails

### Single Source of Truth: docs/spec/v2.md

**CRITICAL**: The v2 specification is the contract. Implementation MUST match spec exactly.

### Spec Change Control Process

Any deviation from v2.md requires:
1. **STOP** - Do not continue implementation
2. **DOCUMENT** - Write proposed change with justification
3. **UPDATE** - Modify v2.md FIRST, then implement
4. **REVIEW** - Ensure change doesn't cascade to other components

### Auto-Compact Recovery Protocol

If context loss occurs during development:

```markdown
## RECOVERY CHECKLIST
1. [ ] Re-read docs/spec/v2.md completely
2. [ ] Check current implementation against spec sections:
   - [ ] Memory Policy (lines 148-233)
   - [ ] Thread Safety Model (lines 234-268)
   - [ ] Core Type Definition (lines 270-333)
   - [ ] Navigation Operations (lines 336-369)
   - [ ] Transient Overlay (lines 370-498)
   - [ ] Branching (lines 500-545)
   - [ ] Snapshots (lines 547-632)
3. [ ] Verify no undocumented changes
4. [ ] If divergence found, CREATE DECISION LOG (see below)
```

### Decision Log (MUST MAINTAIN)

Track every spec deviation in `docs/planning/v2-decisions.md`:

```markdown
## Decision Log

### 2025-08-27: O(n) rebuild optimization
- **Spec says**: Transient builder rebuilds entire vector
- **Implementation does**: Added lazy evaluation for large vectors
- **Justification**: n=1000 took 75μs, exceeded budget
- **Spec updated**: Yes, lines 467-470 updated with lazy approach
- **Impact**: None on API, internal optimization only

### 2025-08-XX: [Next decision]
```

### Sprint-Level Spec Compliance Gates

Each sprint MUST pass spec compliance before proceeding:

| Sprint | Spec Section | Compliance Check |
|--------|-------------|------------------|
| 0 | Memory Policy (148-233) | Policies match spec exactly |
| 1 | Navigation (336-369) | API signatures match |
| 2 | Transient Overlay (370-498) | Edit operations as specified |
| 3 | Commit algorithm (442-498) | O(depth) rebuild preserved |
| 4 | Branching (500-545) | Structural sharing maintained |
| 5 | Snapshots (547-632) | Differential storage works |
| 6 | CalSession mapping (78-137) | Integration points align |

### Red Flags for Spec Drift

STOP if you find yourself:
- Adding methods not in the spec
- Changing data structures from spec
- "Simplifying" complex algorithms
- Working around spec requirements
- Adding "temporary" solutions

### Spec Validation Checklist (Per Sprint)

```cpp
// Every sprint must include this test
TEST(SpecCompliance, Sprint_X) {
    // 1. API matches spec
    static_assert(has_method<Zipper, &Zipper::up>);
    static_assert(has_method<Zipper, &Zipper::down>);
    
    // 2. Data structures match
    static_assert(sizeof(TransientOverlay) == expected);
    
    // 3. Algorithms match
    REQUIRE(commit_is_O_depth());
    REQUIRE(navigation_is_zero_alloc());
    
    // 4. Performance contracts met
    REQUIRE(meets_performance_requirements());
}
```

---

## Risk Analysis & Mitigation Strategy

### 🔴 Critical Risks (Must Address First)

1. **Memory Policy Thread Safety** (BLOCKER)
   - Risk: Data races if wrong policy used with immer::atom
   - Mitigation: Sprint 0 - Validate memory policies before any implementation

2. **Performance Regression** (BLOCKER)
   - Risk: O(depth) commit exceeds 300μs at depth 1000
   - Mitigation: Sprint 1 - Build core with benchmarks from day 1

3. **Focus Preservation Algorithm** (HIGH)
   - Risk: Complex index remapping during sibling edits
   - Mitigation: Sprint 2 - Implement with comprehensive tests early

4. **Structural Sharing Loss** (HIGH)
   - Risk: Serialization/branching destroys sharing
   - Mitigation: Sprint 3 - Validate with memory profiling

### 🟡 Medium Risks

5. **CalSession Integration Mismatch** (MEDIUM)
   - Risk: API doesn't align with CalSession needs
   - Mitigation: Continuous validation against cal-session-api.md

6. **Snapshot Ring Memory Pressure** (MEDIUM)
   - Risk: Ring buffer grows unbounded
   - Mitigation: Sprint 4 - Implement with size caps and eviction

---

## Benchmark-Driven Development Strategy

### Core Principle: "Measure First, Build Second"

Every sprint MUST validate performance against CalSession's contracts BEFORE proceeding:

```cpp
// CalSession Performance Contracts (from Extension 3)
L1 validators: p99 ≤ tens of μs
L2 validators: p99 ≤ 300 μs  
Commit @ depth 1000: ≤ 300 μs
Speculation overlay: 0.21-0.53 μs per candidate (K=32-100)
```

### Benchmark Gates (CI Enforced)

Each sprint has **hard exit criteria** that block progression:

| Sprint | Critical Performance Gate | Go/No-Go Threshold |
|--------|---------------------------|-------------------|
| 0 | Memory policy overhead | < 10% penalty for atomics |
| 1 | Navigation allocations | ZERO for depth < 64 |
| 2 | Overlay + O(n) rebuild | < 1μs + n*10ns for n children |
| 3 | Commit at depth 1000 | < 300μs p99 |
| 4 | 100 overlays in flight | < 50μs total overhead |
| 5 | Structural sharing | > 95% node reuse |
| 6 | End-to-end CalSession | Meets ALL SLOs |

### Early Exit Protocol

If any sprint fails its performance gate:
1. **STOP** - Do not proceed to next sprint
2. **ANALYZE** - Profile and identify root cause
3. **DECIDE** - Three options:
   - **FIX**: Optimize algorithm (1 sprint budget)
   - **PIVOT**: Alternative approach (may need spec update)
   - **ABORT**: CalSession requirements cannot be met with immer

---

## Sprint Plan (Risk-Ordered)

### **Sprint 0: Foundation & De-risking** (Days 1-2)
**Goal**: Validate critical immer assumptions and set up CI

#### Deliverables:
```cpp
// 1. Memory policy validation test
test_memory_policies.cpp
- Validate thread-safety with SharedMemoryPolicy
- Confirm unsafe_refcount crashes with atom
- Benchmark atomic vs non-atomic overhead

// 2. Core type scaffolding
include/zipper/zipper.hpp
- Basic Zipper<Node> skeleton
- Memory policy templates
- Handle types (immer::box)

// 3. CI/benchmark infrastructure
CMakeLists.txt updates
bench/v2/bench_baseline.cpp
- Google Benchmark setup
- AllocationTracker utility
- CI gates for performance
```

#### Success Criteria:
- ✅ Memory policies validated with working tests
- ✅ Benchmark infrastructure runs
- ✅ CI pipeline executes (even if no tests yet)

#### Exit Criteria (GO/NO-GO):
```cpp
// MUST PASS before Sprint 1
BENCHMARK(MemoryPolicyOverhead) {
    // Atomic refcount overhead < 10% vs unsafe
    SharedMemoryPolicy vs MemoryPolicy
    REQUIRE(overhead < 1.10x);
}

BENCHMARK(AllocationTracking) {
    // Verify we can detect allocations
    REQUIRE(tracker.works());
}
```

**GO Decision**: Overhead acceptable for concurrent access  
**NO-GO Decision**: If >10% overhead, reconsider threading model

#### Risk Mitigation:
- **BLOCKS EVERYTHING** if memory policy assumptions wrong
- Discovers immer limitations before deep implementation

---

### **Sprint 1: Core Navigation & Performance Validation** (Days 3-4)
**Goal**: Implement zero-allocation navigation with hard performance gates

#### Deliverables:
```cpp
// 1. Navigation implementation
Zipper::up(), down(), left(), right()
- Use InlinedVector for path
- Zero heap allocations for depth < 64

// 2. Performance tests
test_navigation_performance.cpp
bench_navigation.cpp
- Verify zero allocations
- Measure navigation latency
- Hard CI gates
```

#### Success Criteria:
- ✅ Navigation passes zero-allocation tests
- ✅ Benchmarks show < 1μs per navigation op
- ✅ CI fails if performance degrades

#### Risk Mitigation:
- Validates core performance assumption immediately
- Can pivot early if InlinedVector doesn't work

---

### **Sprint 2: Transient Overlay & Focus Preservation** (Days 5-7)
**Goal**: Implement speculation with focus preservation (highest complexity)

#### Deliverables:
```cpp
// 1. TransientOverlay implementation
class TransientOverlay {
    Edit log with index remapping
    Focus preservation algorithm
    Pending appends optimization
}

// 2. Overlay operations
begin_overlay(), insert_child(), remove_child()
Focus index remapping during edits

// 3. Comprehensive tests
test_focus_preservation.cpp
- Insert before/at/after focus
- Remove at focus
- Batch operations
```

#### Success Criteria:
- ✅ Focus preserved correctly across all edit types
- ✅ Overlay creation < 1μs
- ✅ No allocations until commit

#### Exit Criteria (GO/NO-GO):
```cpp
// CRITICAL: O(n) rebuild performance
BENCHMARK(InsertChildPerformance) {
    // Test with varying children counts
    for (size_t n : {10, 100, 1000}) {
        auto z = create_zipper_with_n_children(n);
        z.begin_overlay();
        
        auto start = now();
        z.insert_child(n/2, child);  // Middle insert (worst case)
        auto elapsed = now() - start;
        
        // MUST be < 1μs + n*10ns
        REQUIRE(elapsed < 1000ns + n * 10ns);
        // For n=1000: must be < 11μs total
    }
}

BENCHMARK(KOverlaysInFlight) {
    // CalSession needs K=32-100 overlays
    for (size_t k : {32, 64, 100}) {
        auto start = now();
        for (int i = 0; i < k; ++i) {
            overlays[i] = z.begin_overlay();
        }
        auto elapsed = now() - start;
        
        // Total overhead < 50μs for K=100
        REQUIRE(elapsed < 50'000ns);
    }
}
```

**GO Decision**: O(n) rebuild fast enough for CalSession  
**NO-GO Decision**: If n=1000 takes >50μs, need different approach:
- Option 1: Limit max children per node
- Option 2: Use B-tree style nodes
- Option 3: Lazy evaluation of edits

#### Risk Mitigation:
- Most complex algorithm done early
- Extensive test coverage for edge cases
- Can iterate without affecting other components

---

### **Sprint 3: Commit & Structural Sharing** (Days 8-10)
**Goal**: Implement O(depth) commit with structural sharing validation

#### Deliverables:
```cpp
// 1. Commit implementation
commit() with ancestor rebuild
Transient builders for efficiency
Structural sharing preservation

// 2. Validation tools
test_structural_sharing.cpp
- Verify 95%+ node reuse
- Memory profiling
- Pointer identity checks

// 3. Performance benchmarks
bench_commit.cpp
- Depth 10: < 20μs
- Depth 100: < 80μs  
- Depth 1000: < 300μs
```

#### Success Criteria:
- ✅ All commit benchmarks pass
- ✅ Structural sharing verified at 95%+
- ✅ No memory leaks

#### Exit Criteria (GO/NO-GO):
```cpp
// THE MOST CRITICAL GATE - CalSession's hard requirement
BENCHMARK(CommitAtDepth) {
    for (size_t depth : {10, 100, 1000}) {
        auto z = create_tree_depth(depth);
        z.begin_overlay();
        z.insert_child(0, new_node);
        
        // Warm up
        for (int i = 0; i < 100; ++i) {
            volatile auto _ = z.commit();
        }
        
        // Measure p50, p95, p99
        vector<duration> times;
        for (int i = 0; i < 1000; ++i) {
            auto start = now();
            auto result = z.commit();
            times.push_back(now() - start);
        }
        
        sort(times);
        auto p50 = times[500];
        auto p99 = times[990];
        
        // HARD REQUIREMENTS
        if (depth == 10)   REQUIRE(p50 < 20μs);
        if (depth == 100)  REQUIRE(p50 < 80μs);
        if (depth == 1000) REQUIRE(p99 < 300μs);  // CalSession SLO
    }
}

BENCHMARK(StructuralSharing) {
    auto z1 = create_large_tree(10000_nodes);
    auto z2 = z1.down(0).with_focus(modified);
    
    size_t shared = count_shared_nodes(z1, z2);
    size_t total = count_total_nodes(z2);
    
    // MUST maintain 95%+ sharing
    REQUIRE(shared / total > 0.95);
}
```

**GO Decision**: Meets CalSession's ≤300μs @ depth 1000  
**NO-GO Decision**: FULL STOP - Cannot proceed if this fails
- Option 1: Profile and optimize hot paths
- Option 2: Reduce depth limit for boundaries
- Option 3: ABORT - immer cannot meet requirements

#### Risk Mitigation:
- Performance validated against CalSession requirements
- Memory efficiency confirmed early
- Can optimize algorithms if needed

---

### **Sprint 4: Branching & Snapshots** (Days 11-13)
**Goal**: Add branching and differential snapshots with memory bounds

#### Deliverables:
```cpp
// 1. Branching implementation
branch(), checkout(), merge()
Structural sharing across branches

// 2. Snapshot ring
Ring buffer with eviction
Differential snapshots
Our own tree diff implementation

// 3. Memory pressure tests
test_memory_bounds.cpp
- Ring buffer limits
- Branch proliferation
- Eviction policies
```

#### Success Criteria:
- ✅ Branches share 95%+ structure
- ✅ Snapshots truly differential
- ✅ Memory bounded under pressure

#### Risk Mitigation:
- Memory pressure handled before CalSession integration
- Differential storage validated with tests
- Ring buffer prevents unbounded growth

---

### **Sprint 5: Serialization & Thread Safety** (Days 14-16)
**Goal**: Implement persistence and multi-threaded access

#### Deliverables:
```cpp
// 1. Serialization
save() with immer::persist
load() preserving structure
Deterministic output

// 2. Thread safety
immer::atom integration
SharedMemoryPolicy usage
Concurrent reader tests

// 3. Integration tests
test_persistence.cpp
test_concurrent_access.cpp
```

#### Success Criteria:
- ✅ Serialization preserves structural sharing
- ✅ Concurrent readers don't crash
- ✅ Deterministic save/load

#### Risk Mitigation:
- Thread safety validated before CalSession integration
- Persistence tested with large trees
- No surprises for production use

---

### **Sprint 6: CalSession Integration & Polish** (Days 17-21)
**Goal**: Validate against CalSession API and production readiness

#### Deliverables:
```cpp
// 1. CalSession integration tests
test_calsession_integration.cpp
- Mock CalSession scenarios
- K=100 speculation overlays
- Boundary snapshots

// 2. Production hardening
- API documentation
- Error handling
- Resource cleanup

// 3. Performance validation
- End-to-end benchmarks
- Memory profiling
- Stress tests
```

#### Success Criteria:
- ✅ All CalSession use cases supported
- ✅ Performance meets all SLOs
- ✅ Zero memory leaks
- ✅ API matches cal-session-api.md requirements

---

## Common Pitfalls & Spec Guardrails

### DO NOT Let Implementation Details Drive Design

❌ **BAD**: "immer::vector_transient doesn't support insert, so let's remove insert from API"  
✅ **GOOD**: "Spec requires insert, so we rebuild with transient as specified"

❌ **BAD**: "This is simpler, let's do it this way instead"  
✅ **GOOD**: "Spec says X, implement X exactly or update spec with justification"

❌ **BAD**: "Performance isn't good enough, let's add caching"  
✅ **GOOD**: "Performance failed gate, document decision and update spec"

### Spec Sections Most Vulnerable to Drift

1. **TransientOverlay (lines 370-498)**
   - Risk: Simplifying to direct modifications
   - Guard: Edit log MUST exist as specified

2. **Focus Preservation (lines 723-748)**
   - Risk: "Best effort" instead of correct algorithm
   - Guard: Test every edge case in spec

3. **Differential Snapshots (lines 578-629)**
   - Risk: Storing full copies (v1 mistake)
   - Guard: Verify actual delta storage

4. **Thread Safety (lines 234-268)**
   - Risk: Mixing memory policies
   - Guard: Compile-time policy enforcement

### Implementation Must Match Spec Comments

```cpp
// Spec line 469: "Cost: O(n) element copies + one transient allocation"
// Implementation MUST:
// - Actually use transient builder
// - Actually copy n elements
// - NOT use in-place modification
// - NOT add undocumented optimizations

// If this needs to change:
// 1. Benchmark proves it's too slow
// 2. Update spec FIRST with new approach
// 3. Then implement new approach
```

---

## Definition of Done (DoD)

Each sprint must meet these criteria:

### Code Quality
- [ ] Implementation matches v2.md specification exactly
- [ ] No fake implementations or approximations
- [ ] All claims backed by benchmarks

### Testing
- [ ] Unit tests pass with actual validation (no SUCCEED() hacks)
- [ ] Performance benchmarks meet hard gates
- [ ] Memory leak detection clean

### Documentation
- [ ] Public API documented
- [ ] Performance characteristics documented
- [ ] Known limitations explicit

### CI/CD
- [ ] All tests run in CI
- [ ] Performance gates enforced
- [ ] Coverage > 80% for core components

---

## Velocity Tracking

| Sprint | Story Points | Completed | Velocity | Notes |
|--------|-------------|-----------|----------|-------|
| 0 | 8 | - | - | Foundation |
| 1 | 13 | - | - | Core navigation |
| 2 | 21 | - | - | Complex algorithm |
| 3 | 13 | - | - | Performance critical |
| 4 | 13 | - | - | Memory management |
| 5 | 8 | - | - | Integration features |
| 6 | 8 | - | - | Polish & validation |

---

## Risk Burndown

Track risk mitigation progress:

| Risk | Sprint 0 | Sprint 1 | Sprint 2 | Sprint 3 | Sprint 4 | Sprint 5 | Sprint 6 |
|------|----------|----------|----------|----------|----------|----------|----------|
| Memory Policy | 🔴 | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Performance | 🔴 | 🔴 | 🟡 | ✅ | ✅ | ✅ | ✅ |
| Focus Preservation | 🔴 | 🔴 | 🔴 | ✅ | ✅ | ✅ | ✅ |
| Structural Sharing | 🔴 | 🔴 | 🔴 | 🔴 | ✅ | ✅ | ✅ |
| Memory Pressure | 🟡 | 🟡 | 🟡 | 🟡 | 🟡 | ✅ | ✅ |
| Thread Safety | 🟡 | 🟡 | 🟡 | 🟡 | 🟡 | 🟡 | ✅ |

---

## Success Metrics

### Sprint Health
- ✅ Each sprint has working, tested code
- ✅ No sprint ends with "in progress" work
- ✅ Performance gates never relaxed

### Project Health
- ✅ All critical risks addressed by Sprint 3
- ✅ Performance validated continuously
- ✅ No technical debt accumulated

### Quality Metrics
- Zero fake implementations
- 100% of performance claims validated
- Zero memory leaks
- API matches CalSession requirements exactly

---

## Communication Plan

### Daily
- **SPEC CHECK**: Compare implementation to v2.md
- Update velocity in this document
- Run CI/benchmarks
- Update risk burndown
- Log any spec deviations immediately

### Per Sprint
- Demo working features
- **SPEC COMPLIANCE REVIEW**: Full audit against v2.md
- Review performance metrics
- Update Decision Log if any changes made
- Adjust plan based on findings

### Checkpoints
- **Sprint 2 Complete**: Core algorithm risk retired
- **Sprint 3 Complete**: Performance risk retired  
- **Sprint 5 Complete**: Ready for integration

---

## Contingency Plans

### If Performance Fails
1. Profile and identify bottlenecks
2. Consider alternative algorithms
3. Engage immer community for guidance
4. Last resort: Adjust CalSession SLOs with justification

### If Memory Policy Issues
1. Implement custom memory policy
2. Use separate instances for hot/cold paths
3. Avoid immer::atom if necessary

### If Focus Preservation Too Complex
1. Simplify to "best effort" with documented limitations
2. Provide manual focus restoration API
3. Let CalSession handle focus tracking

---

## Benchmark-Driven Development Summary

### Why This Approach?

The O(n) rebuild in comments like `"// This rebuilds the entire vector (not in-place mutation)"` is exactly why we need benchmark gates:

1. **Early Validation**: We'll know by Sprint 2 if O(n) rebuilds are too slow
2. **Data-Driven Decisions**: No guessing - we measure actual performance
3. **Clear Go/No-Go**: Each sprint has objective exit criteria
4. **Risk Mitigation**: Can pivot early if performance isn't achievable

### Critical Performance Inflection Points

| Sprint | Risk | Measurement | Decision Point |
|--------|------|-------------|----------------|
| 2 | O(n) rebuild speed | Insert at n=1000 | If >50μs, need alternative |
| 2 | K overlays overhead | 100 overlays created | If >50μs total, reduce K |
| 3 | Commit @ depth 1000 | p99 latency | If >300μs, ABORT |
| 4 | Memory pressure | 100 branches + snapshots | If >100MB, add limits |

### What If Performance Fails?

**Sprint 2 Failure (O(n) too slow):**
- Limit max children to 100 per node
- Use B-tree style nodes with higher branching
- Implement lazy evaluation of edits

**Sprint 3 Failure (Commit too slow):**
- This is a **STOP** condition
- Cannot proceed without meeting CalSession SLO
- Must either optimize or abandon immer

**Key Insight**: By measuring early and often, we avoid building a beautiful architecture that's too slow for production.

## Notes

- **No Shortcuts**: Every feature must be real and tested
- **Performance First**: Gates are hard requirements, not goals  
- **Risk First**: Always tackle hardest/riskiest items first
- **Continuous Validation**: Every sprint produces working code
- **Measure Everything**: No assumptions about performance

This plan front-loads risk, validates assumptions early, and ensures we don't discover blockers late in development. The benchmark gates ensure we're building something that actually meets CalSession's microsecond budgets, not just something that works correctly.