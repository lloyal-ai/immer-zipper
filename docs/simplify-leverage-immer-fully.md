# Simplifying immer-zipper by Fully Leveraging Immer

## Executive Summary

This document outlines a high-fidelity plan to simplify immer-zipper's architecture by fully leveraging immer's built-in features, while ensuring no current features are dropped and maintaining support for Calibrate's engineering requirements.

**Key Principle**: Stop reinventing what immer already provides. Focus on what we uniquely add: tree navigation and the zipper pattern.

## Current State Analysis

### What We Have

1. **Three Facade Types** (~1200 lines total)
   - `ImmutableImmerZipper` - Simple wrapper (~150 lines)
   - `ImmerZipper` - Full-featured with everything (~670 lines)
   - `SharedImmerZipper` - Broken shared state attempt (~390 lines)

2. **Custom Concurrency** (~400 lines)
   - `ConcurrentZipper` - Manual mutex management, versioning, conflict resolution
   - Duplicates what `immer::atom` already provides

3. **Features That Must Be Preserved**
   - ✅ O(1) navigation with auto-commit
   - ✅ Structural sharing (95%+ memory reuse)
   - ✅ Time travel (undo/redo/goto)
   - ✅ Snapshots (full and incremental)
   - ✅ Branching for counterfactuals
   - ✅ Thread-safe concurrent operations
   - ✅ Batch operations (3x performance)
   - ✅ Persistence (save/load)
   - ✅ Version tracking for change detection

### What Immer Already Provides

1. **Structural Sharing** - Automatic, no manual tracking needed
2. **Thread Safety** - Via `immer::atom<T>` for atomic updates
3. **Memory Management** - Configurable policies, reference counting
4. **Transients** - Efficient batch modifications
5. **Persistence** - Pointer-based deduplication

### What We're Duplicating

1. **Concurrency** - ConcurrentZipper vs immer::atom
2. **Version Tracking** - Manual atomics vs immer's built-in
3. **Conflict Resolution** - Custom strategies vs immer::atom's update()
4. **Memory Policies** - Wrapper configs vs direct immer usage

## Proposed Architecture

### Core Design: Single Unified Type

```cpp
template<typename T>
class ImmerZipper {
private:
    // Core immutable zipper (always present)
    Zipper<T> zipper_;
    
    // Optional session state (lazy-initialized)
    std::shared_ptr<SessionState> session_;
    
public:
    // Simple immutable mode (default)
    static ImmerZipper from_root(handle root);
    
    // With session features (history, snapshots, branches)
    static ImmerZipper with_session(handle root);
};
```

### Usage Modes

#### Mode 1: Simple Immutable (Zero Overhead)
```cpp
auto z = ImmerZipper<Node>::from_root(tree);
auto z2 = z.down().modify([](auto n) { return n.with_value(42); });
// Pure immutability, no session overhead
```

#### Mode 2: Session Features (Pay for What You Use)
```cpp
auto z = ImmerZipper<Node>::with_session(tree);
z = z.modify([](auto n) { return n.with_value(42); });
z = z.undo();  // History available
z = z.snapshot("checkpoint");  // Snapshots available
```

#### Mode 3: Thread-Safe Sharing (Compose with immer::atom)
```cpp
// User controls sharing semantics
auto shared = std::make_shared<immer::atom<ImmerZipper<Node>>>(
    ImmerZipper<Node>::from_root(tree)
);

// Thread-safe updates
shared->update([](auto z) { 
    return z.down().modify(...); 
});
```

## Migration Plan

### Phase 1: Consolidation (Week 1)

1. **Mark Deprecated**
   ```cpp
   [[deprecated("Use ImmerZipper instead")]]
   class SharedImmerZipper { ... };
   
   [[deprecated("Use ImmerZipper instead")]]
   class ImmutableImmerZipper { ... };
   ```

2. **Update ImmerZipper**
   - Add `from_root()` and `with_session()` factory methods
   - Make SessionState optional (nullptr check)
   - Lazy-initialize session features

3. **Remove ConcurrentZipper Usage**
   - Replace with documentation on using `immer::atom`
   - Move version tracking to SessionState

### Phase 2: Feature Preservation (Week 2)

1. **Ensure All Features Work**
   - Navigation: ✅ Core zipper unchanged
   - History: ✅ In SessionState when present
   - Snapshots: ✅ In SessionState when present
   - Branching: ✅ In SessionState when present
   - Batch ops: ✅ Use immer::transients properly
   - Persistence: ✅ Leverage immer's deduplication

2. **Performance Validation**
   - Benchmark simple mode (should be faster)
   - Benchmark session mode (should match current)
   - Benchmark with immer::atom (should be cleaner)

### Phase 3: Calibrate Integration (Week 3)

1. **CalSession Requirements**
   ```cpp
   // CalSession needs these guarantees:
   class CalSession {
       ImmerZipper<ParseNode> zipper_;  // Simple mode for speed
       
       // O(1) operations - ✅ Preserved
       void navigate() { zipper_ = zipper_.down(0); }
       
       // Cheap snapshots - ✅ Via structural sharing
       auto snapshot() { return zipper_; }
       
       // Time travel - ✅ Add session if needed
       void enable_history() { 
           zipper_ = ImmerZipper<ParseNode>::with_session(zipper_.root());
       }
   };
   ```

2. **Heterogeneous Branching Support**
   ```cpp
   // Multiple branches with different strategies
   struct Branch {
       ImmerZipper<Node> zipper;  // Each branch is independent
       Strategy strategy;
   };
   
   // Cheap forking via structural sharing
   branches.push_back({session.fork(), Strategy::Explorer});
   ```

3. **Validator Integration**
   ```cpp
   // Validators work on immutable snapshots
   Result validate(const ImmerZipper<Node>& z) {
       // Pure function, no side effects
       return check_semantics(z.focus());
   }
   ```

## Implementation Details

### SessionState Structure

```cpp
struct SessionState {
    // Only allocate what's actually used
    std::unique_ptr<History<Zipper<T>>> history;
    std::unique_ptr<SnapshotManager<Zipper<T>>> snapshots;
    std::unique_ptr<BranchManager<Zipper<T>>> branches;
    
    // Lazy initialization
    History<Zipper<T>>& get_history() {
        if (!history) history = std::make_unique<History<Zipper<T>>>();
        return *history;
    }
};
```

### API Compatibility

```cpp
// Old API still works via type aliases
template<typename T>
using ImmutableImmerZipper [[deprecated]] = ImmerZipper<T>;

template<typename T>
using SharedImmerZipper [[deprecated]] = ImmerZipper<T>;

// New recommended API
using IZ = ImmerZipper<Node>;  // Simple, clean, unified
```

### Performance Optimizations

1. **Batch Operations Using Transients**
   ```cpp
   template<typename Fn>
   ImmerZipper batch_modify(Fn&& fn) const {
       if constexpr (has_transient_v<T>) {
           auto transient = zipper_.to_transient();
           fn(transient);
           return ImmerZipper{transient.persistent()};
       } else {
           return modify(fn);  // Fallback
       }
   }
   ```

2. **Zero-Cost Simple Mode**
   ```cpp
   ImmerZipper modify_focus(Fn&& fn) const {
       if (session_) {
           // Track in history
           auto result = ImmerZipper{zipper_.modify_focus(fn), session_};
           session_->get_history().push(result.zipper_);
           return result;
       } else {
           // Zero overhead path
           return ImmerZipper{zipper_.modify_focus(fn)};
       }
   }
   ```

## Benefits

### Immediate Benefits

1. **Simpler Codebase** - Remove ~600 lines of redundant code
2. **Better Performance** - Less indirection, better cache locality
3. **Clearer Semantics** - One type, multiple modes
4. **Leverages Immer** - Use battle-tested implementations

### Long-term Benefits

1. **Easier Maintenance** - Less code to maintain
2. **Better Documentation** - Single API to document
3. **Composability** - Users choose how to compose with concurrency
4. **Future-Proof** - Can adopt new immer features easily

## Risk Mitigation

### Backward Compatibility

```cpp
// Compatibility shim for existing code
namespace compat {
    template<typename T>
    class SharedImmerZipper {
        std::shared_ptr<immer::atom<ImmerZipper<T>>> atom_;
    public:
        // Forward all operations through atom
        auto modify_focus(auto fn) {
            atom_->update([&](auto z) { return z.modify_focus(fn); });
            return *this;
        }
    };
}
```

### Feature Parity Checklist

- [x] O(1) Navigation - Core zipper unchanged
- [x] Auto-commit - Core zipper feature
- [x] Structural sharing - Immer built-in
- [x] History/Undo - SessionState when needed
- [x] Snapshots - SessionState when needed
- [x] Branching - SessionState when needed
- [x] Thread-safety - via immer::atom
- [x] Batch ops - via immer::transients
- [x] Persistence - via immer's serialization
- [x] Version tracking - SessionState when needed

### Performance Validation

```cpp
// Benchmark suite to ensure no regressions
BENCHMARK(SimpleMode_Navigation);      // Should be faster
BENCHMARK(SimpleMode_Modification);    // Should be faster
BENCHMARK(SessionMode_WithHistory);    // Should match current
BENCHMARK(AtomicSharing_Concurrent);   // Should be cleaner
BENCHMARK(BatchOperations_Transient);  // Should be 3x faster
```

## Calibrate Requirements Mapping

### CalSession Requirements

| Requirement | Current Solution | New Solution | Status |
|------------|-----------------|--------------|--------|
| O(1) navigation | Core zipper | Core zipper unchanged | ✅ |
| Cheap snapshots | Structural sharing | Immer structural sharing | ✅ |
| Time travel | History module | SessionState (optional) | ✅ |
| Thread-safe | ConcurrentZipper | immer::atom composition | ✅ |
| Heterogeneous branching | Fork methods | Simple copying (cheap) | ✅ |
| L0/L1/L2 validators | Read-only access | Immutable snapshots | ✅ |
| Emit buffer | Version tracking | SessionState versioning | ✅ |
| Deterministic | Pure operations | Pure operations | ✅ |

### Performance Budgets

| Operation | Current | Target | Method |
|-----------|---------|--------|--------|
| Navigation | 60-70ns | <50ns | Remove indirection |
| Modification | 2μs | <2μs | Direct zipper use |
| Branch fork | 100ns | <50ns | Simple copy |
| Snapshot | 10ns | 10ns | Pointer copy |
| History push | 50ns | 30ns | Lazy allocation |

## Timeline

### Week 1: Core Refactoring
- Day 1-2: Consolidate to single ImmerZipper type
- Day 3-4: Implement lazy SessionState
- Day 5: Update benchmarks

### Week 2: Feature Validation
- Day 1-2: Migrate tests to new API
- Day 3-4: Performance validation
- Day 5: Documentation update

### Week 3: Integration
- Day 1-2: Update Calibrate integration
- Day 3-4: Compatibility testing
- Day 5: Final benchmarks and sign-off

## Success Criteria

1. **Code Reduction** - Remove >500 lines of redundant code
2. **Performance** - No regressions, improvements in simple mode
3. **API Simplicity** - Single type with clear modes
4. **Feature Parity** - All current features preserved
5. **Calibrate Support** - Full requirements met
6. **Documentation** - Clear migration guide

## Conclusion

By fully leveraging immer's built-in features and focusing on what makes immer-zipper unique (the zipper pattern itself), we can achieve a simpler, faster, more maintainable library that better serves Calibrate's needs while being easier for new users to adopt.

The key insight: **We don't need to manage sharing, concurrency, or memory ourselves - immer already does this excellently. We just need to provide great tree navigation.**