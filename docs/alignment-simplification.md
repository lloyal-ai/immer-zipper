# ImmerZipper Alignment & Simplification Plan

## Executive Summary

This document comprehensively outlines the architectural alignment of ImmerZipper with RemuxCPP/ReactiveRuntime and details the complete plan to remove all reactive/subscription mechanisms from ImmerZipper. The core insight: **ImmerZipper is a shared mutable session handle over immutable `Zipper` values**, while **RPP (Reactive Plus Plus) handles all reactive orchestration**.

## Table of Contents

1. [Architectural Context](#architectural-context)
2. [Current Misalignment](#current-misalignment)
3. [Simplification Plan](#simplification-plan)
4. [Integration Patterns](#integration-patterns)
5. [Migration Guide](#migration-guide)
6. [Benefits Analysis](#benefits-analysis)
7. [Implementation Checklist](#implementation-checklist)

---

## Architectural Context

### The Three-Layer Stack

```
┌─────────────────────────────────────────────────────────────┐
│                   ReactiveRuntime                            │
│         (Innovation Plays, Learning, Tool Orchestration)     │
├─────────────────────────────────────────────────────────────┤
│                      RemuxCPP                                │
│     (Grammar-Driven Parser, KPN Composition, Constraints)    │
├─────────────────────────────────────────────────────────────┤
│                    ImmerZipper                               │
│        (Immutable Zipper, Structural Sharing, Versions)      │
└─────────────────────────────────────────────────────────────┘
```

### ImmerZipper's Core Purpose

From RemuxCPP Technical Specification:
> "The immutable AST zipper enables:
> - Complete structural awareness at any parse point
> - Unbounded lookback through breadcrumbs to root
> - Structural lookahead via children and siblings
> - All with O(1) navigation and safe concurrent access
> - Critical for shadow parser constraint generation"

**Key Architecture**: ImmerZipper provides a **shared mutable session handle** (facade) over immutable core `Zipper` values. All copies of an `ImmerZipper` share the same `SharedState`, making it ideal for reactive systems where multiple actors observe/modify shared parse state.

### ReactiveRuntime's Requirements

From "Decoding Innovation" playbook, ImmerZipper enables:

- **Play 1**: Zipper Time-Travel (Deterministic Parse State)
- **Play 2**: Persistent Zipper Across Sessions
- **Play 3**: Long-Form Ontological Snapshots (Checkpoint, Branch, Merge)
- **Play 14**: Counterfactual Rollouts at Serving Time

All these are **state management** capabilities, NOT reactive features.

### RemuxCPP's Reactive Layer

RemuxCPP already has comprehensive reactive infrastructure via RPP:

```cpp
// From RemuxCPP Technical Specification
class RemuxRuntime {
    rpp::schedulers::run_loop rl;  // Single event loop
    rpp::subjects::publish_subject<Token> token_subject;  // Hot streams
    rpp::subjects::behavior_subject<AstZipper> zipper_state;  // State
    
    void setupPipeline() {
        token_subject
            | blockLexer(grammar)
            | blockParser(grammar)  
            | eventDecoder(grammar)
            | kpnComposer(registry);  // KPN determinism via concatMap
    }
};
```

---

## Current Misalignment

### Problem 1: Duplicate Reactive Mechanisms

ImmerZipper currently has:
- `SubscriptionHandle` class with background threads
- `subscribe()` method creating worker threads
- `change_listeners_` in ConcurrentZipper
- `notify_listeners()` with detached threads

While RemuxCPP already uses:
- RPP subjects and observables
- Single `run_loop` scheduler
- Deterministic KPN composition

### Problem 2: Package Boundary Violations

ImmerZipper violates the principle that it "shouldn't know about client specifics":
- Forces specific threading model (background workers)
- Assumes async callback patterns
- Couples state management with event delivery
- Makes assumptions about how changes should be observed

### Problem 3: Complexity Without Benefit

The subscription mechanism adds:
- ~120 lines of threading code
- RAII cleanup complexity
- Thread lifecycle management
- Synchronization overhead

Without providing value that RPP doesn't already offer better.

---

## Simplification Plan

### Phase 1: Remove Subscription Infrastructure

#### A. Facade Layer (`include/zipper/facade/immer_zipper.hpp`)

**Remove completely:**
```cpp
// Lines 56-90: SubscriptionHandle class
template<typename T>
class SubscriptionHandle {
    // ... ENTIRE CLASS TO BE REMOVED ...
};

// Lines 600-616: subscribe() method  
SubscriptionHandle<Z> subscribe(std::function<void(const Z&)> callback) const {
    // ... ENTIRE METHOD TO BE REMOVED ...
}

// Line 30: Thread header no longer needed
#include <thread>  // REMOVE
```

**Keep but clarify:**
```cpp
// Line 126: Update comment
mutable std::condition_variable state_changed;  // For wait_for_change() ONLY

// Lines 594-597: Keep version()
uint64_t version() const {
    return state_->version.load();
}

// Lines 574-592: Keep wait_for_change()
template<typename Duration>
std::optional<Z> wait_for_change(uint64_t last_version, Duration timeout) const {
    // ... KEEP AS IS ...
}
```

#### B. ConcurrentZipper (`include/zipper/modules/concurrency.hpp`)

**Remove completely:**
```cpp
// Line 70: Listener vector
std::vector<std::function<void(const Zipper&, uint64_t)>> change_listeners_;

// Line 71: Listener mutex
mutable std::mutex listeners_mutex_;

// Lines 269-278: Notify method
void notify_listeners(const Zipper& z, uint64_t version) {
    // ... ENTIRE METHOD TO BE REMOVED ...
}

// Lines 396-407: Add/remove listener methods
size_t add_listener(...) { /* REMOVE */ }
void remove_listener(size_t index) { /* REMOVE */ }
```

**Remove all notify_listeners() calls:**
- Line 135: After LastWrite strategy
- Line 163: After FirstWrite strategy  
- Line 191: After Merge strategy
- Line 221: After merge completion
- Line 256: After Retry strategy
- Line 349: After compare_and_swap
- Line 430: After batch_update

**Decision on condition variable:**
```cpp
// OPTION A (Recommended): Remove CV from ConcurrentZipper entirely
// Since facade's SharedState::state_changed handles all waits
mutable std::condition_variable_any state_changed_;  // REMOVE THIS

// OPTION B: If keeping for direct ConcurrentZipper users
// Must add notify_all() inside update() method:
void update(...) {
    // ... perform write ...
    state_changed_.notify_all();  // ADD if keeping CV
}

// Keep version tracking regardless:
std::atomic<uint64_t> global_version_{0};
```

### Phase 2: Update Tests

#### `tests/test_fixes.cpp`

**Remove lines 45-76:**
```cpp
TEST(FixesTest, SubscribeReceivesChanges) {
    // ... ENTIRE TEST TO BE REMOVED ...
}
```

**Replace with:**
```cpp
TEST(FixesTest, WaitForChangeDetectsModifications) {
    auto root = zipper::NodeModel<TestNode>::make(TestNode{"root", {}});
    auto session = IZ::from_root(root);
    auto initial_version = session.version();
    
    std::thread modifier([session]() mutable {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        session = session.modify_focus([](const TestNode& n) {
            return TestNode{"modified", n.children_};
        });
    });
    
    auto result = session.wait_for_change(initial_version, 
                                          std::chrono::milliseconds(100));
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->focus().value, "modified");
    
    modifier.join();
}
```

#### `tests/integration/test_session_semantics.cpp`

**Remove lines 283-324:**
```cpp
TEST_F(SessionSemanticsTest, SubscribeToChanges) {
    // ... ENTIRE TEST TO BE REMOVED ...
}
```

**Replace with comprehensive tests:**
```cpp
TEST_F(SessionSemanticsTest, VersionTrackingAcrossOperations) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    
    auto v1 = session.version();
    
    session = session.down().modify_focus([](const TestNode& n) {
        return TestNode{"modified", n.children_};
    });
    
    auto v2 = session.version();
    EXPECT_GT(v2, v1);
    
    // No-op shouldn't change version
    session = session.modify_focus([](const TestNode& n) {
        return n;  // No change
    });
    
    auto v3 = session.version();
    EXPECT_EQ(v3, v2);  // Version unchanged for no-op
}

TEST_F(SessionSemanticsTest, NoOpStructuralEqualityDoesntBumpVersion) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    auto v1 = session.version();
    
    // Create structurally equal node with different handle
    session = session.modify_focus([](const TestNode& n) {
        return TestNode{n.value, n.children_};  // New box, same content
    });
    
    auto v2 = session.version();
    EXPECT_EQ(v2, v1);  // Version unchanged for structural no-op
}

TEST_F(SessionSemanticsTest, ForkSessionIsolation) {
    auto root = make_test_tree();
    auto session1 = IZ::from_root(root);
    auto v1 = session1.version();
    
    // Fork creates independent session
    auto session2 = session1.fork_session();
    session2 = session2.modify_focus([](const TestNode& n) {
        return TestNode{"forked", n.children_};
    });
    
    // Original session unchanged
    EXPECT_EQ(session1.version(), v1);
    EXPECT_EQ(session1.focus_value().value, "root");
    
    // share() creates aliased session
    auto session3 = session1.share();
    session3 = session3.modify_focus([](const TestNode& n) {
        return TestNode{"shared", n.children_};
    });
    
    // Both see the change
    EXPECT_GT(session1.version(), v1);
    EXPECT_EQ(session1.focus_value().value, "shared");
}

TEST_F(SessionSemanticsTest, WaitForChangeWakesOnce) {
    auto root = make_test_tree();
    auto session = IZ::from_root(root);
    auto v1 = session.version();
    
    std::atomic<int> wake_count{0};
    
    std::thread waiter([&session, v1, &wake_count]() {
        auto result = session.wait_for_change(v1, std::chrono::seconds(1));
        if (result) {
            wake_count++;
        }
    });
    
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    
    // Modify once
    session = session.modify_focus([](const TestNode& n) {
        return TestNode{"changed", n.children_};
    });
    
    waiter.join();
    EXPECT_EQ(wake_count.load(), 1);  // Woke exactly once
}
```

### Phase 3: Documentation Updates

#### Update `docs/session-handle.md`

**Line 337, change from:**
```markdown
4. **Observation**: `version()`, `wait_for_change()`, `subscribe()`
```

**To:**
```markdown
4. **Observation**: `version()` for polling, `wait_for_change()` for blocking
```

**Remove subscription examples, add:**
```markdown
## Observation Without Subscriptions

ImmerZipper provides two mechanisms for change detection:

1. **Polling via version()**:
   ```cpp
   auto v1 = session.version();
   // ... operations ...
   auto v2 = session.version();
   if (v2 != v1) {
       // State changed
   }
   ```

2. **Blocking wait**:
   ```cpp
   auto changed = session.wait_for_change(
       last_version, 
       std::chrono::milliseconds(100)
   );
   if (changed) {
       // Process new state
   }
   ```

For reactive patterns, integrate with RPP at the client layer.
```

#### Update `docs/facade_usage.md`

Add new section:
```markdown
## Integration with RPP

ImmerZipper doesn't provide subscriptions directly. Instead, integrate with RPP:

```cpp
// Create version observable
auto version$ = rpp::source::interval(10ms, scheduler)
    | rpp::ops::map([&]() { return session.version(); })
    | rpp::ops::distinct_until_changed();

// React to changes
version$ | rpp::ops::subscribe([&](uint64_t v) {
    auto state = session.fork_value();
    processStateChange(state);
});
```
```

---

## Integration Patterns

### Pattern 1: RPP Version Polling

```cpp
class ReactiveZipperWrapper {
    ImmerZipper<Node> zipper;
    rpp::subjects::behavior_subject<uint64_t> version$;
    rpp::schedulers::run_loop scheduler;
    
public:
    void startPolling() {
        rpp::source::interval(10ms, scheduler.get_scheduler())
            | rpp::ops::map([this]() { return zipper.version(); })
            | rpp::ops::distinct_until_changed()
            | rpp::ops::subscribe(version$.get_observer());
    }
    
    auto changes() {
        return version$.get_observable()
            | rpp::ops::map([this](uint64_t) { 
                return zipper.fork_value(); 
            });
    }
};
```

### Pattern 2: RemuxCPP Integration

```cpp
class RemuxParserState {
    ImmerZipper<AstNode> zipper;
    
    // RPP handles all reactivity
    rpp::subjects::behavior_subject<AstZipper> state$;
    
    void onCharacter(char c) {
        // Update zipper
        zipper = zipper.apply_([c](auto z) {
            return processChar(z, c);
        });
        
        // Emit new state via RPP
        state$.get_observer().on_next(zipper.fork_value());
    }
};
```

### Pattern 3: Synchronous Wait in Worker Thread

```cpp
void workerThread(ImmerZipper<Node> session) {
    uint64_t last_version = session.version();
    
    while (running) {
        // Block until change or timeout
        auto result = session.wait_for_change(
            last_version, 
            std::chrono::seconds(1)
        );
        
        if (result) {
            processUpdate(*result);
            last_version = session.version();
        }
    }
}
```

---

## Migration Guide

### For Code Using subscribe()

**OLD (to be removed):**
```cpp
auto subscription = session.subscribe([](const auto& z) {
    std::cout << "Changed: " << z.focus().value << std::endl;
});
// subscription destructor stops worker thread
```

**NEW Option 1 - RPP Integration:**
```cpp
// Set up version polling
auto version$ = rpp::source::interval(10ms)
    | rpp::ops::map([&]() { return session.version(); })
    | rpp::ops::distinct_until_changed();

// Subscribe via RPP
auto sub = version$.subscribe([&](uint64_t) {
    auto z = session.fork_value();
    std::cout << "Changed: " << z.focus().value << std::endl;
});
```

**NEW Option 2 - Manual Polling:**
```cpp
uint64_t last_version = session.version();

// In your update loop
void update() {
    uint64_t current = session.version();
    if (current != last_version) {
        auto z = session.fork_value();
        std::cout << "Changed: " << z.focus().value << std::endl;
        last_version = current;
    }
}
```

**NEW Option 3 - Blocking Wait:**
```cpp
std::thread watcher([session]() mutable {
    uint64_t last = session.version();
    while (running) {
        if (auto z = session.wait_for_change(last, 100ms)) {
            std::cout << "Changed: " << z->focus().value << std::endl;
            last = session.version();
        }
    }
});
```

---

## Benefits Analysis

### Code Simplification

**Lines Removed:**
- Facade: ~52 lines (SubscriptionHandle + subscribe())
- ConcurrentZipper: ~38 lines (listeners + notify)  
- Tests: ~80 lines (subscription tests)
- **Total: ~170 lines removed**

### Performance Improvements

**Eliminated:**
- Background worker threads per subscription
- Thread creation/destruction overhead
- Mutex contention on listener vector
- Detached threads in notify_listeners

**Gained:**
- Zero overhead when not observing
- Client controls observation granularity
- Better cache locality (no thread hops)
- RPP's optimized scheduling (80-3000x faster than RxCpp)

### Architectural Benefits

**Clear Separation:**
- ImmerZipper: Shared mutable session handle over immutable values
- RPP: All reactive patterns and orchestration
- RemuxCPP: Grammar and parsing logic

**Better Composability:**
- RPP operators can transform state streams
- Multiple observation strategies possible
- No forced threading model
- Integrates with existing RPP pipelines

### Maintenance Benefits

**Simpler Mental Model:**
- No subscription lifecycle to manage
- No RAII cleanup concerns
- No thread safety beyond core operations
- Clear ownership of reactivity (RPP layer)

**Easier Testing:**
- No async callbacks to test
- Deterministic version increments
- Simple polling or blocking waits
- No thread synchronization in tests

---

## Technical Implementation Details

### Improved No-Op Filtering

The current `apply_checked_` method needs enhancement to properly detect structural no-ops:

```cpp
// In ImmerZipper facade - improved no-op detection
bool is_same_state(const Z& z1, const Z& z2) const {
    // Fast path: same handle and depth
    if (z1.focus_handle() == z2.focus_handle() && 
        z1.depth() == z2.depth()) {
        return true;
    }
    
    // Structural equality check if available
    if constexpr (NodeTraits<node_type>::has_structural_equality) {
        return z1.depth() == z2.depth() &&
               NodeTraits<node_type>::structurally_equal(
                   z1.focus(), z2.focus());
    }
    
    // Optional: Fast hash comparison before full equality
    if constexpr (NodeTraits<node_type>::has_structural_hash) {
        if (z1.depth() != z2.depth()) return false;
        auto h1 = NodeTraits<node_type>::structural_hash(z1.focus());
        auto h2 = NodeTraits<node_type>::structural_hash(z2.focus());
        if (h1 != h2) return false;
        // Still need equality check since hashes can collide
        return NodeTraits<node_type>::structurally_equal(
            z1.focus(), z2.focus());
    }
    
    return false;
}
```

### Reentrancy Safety

**Critical Rule**: The `Op` function passed to `apply_` MUST NOT call back into the facade:

```cpp
// WRONG - causes deadlock
session = session.apply_([&session](Z z) {
    session.version();  // DEADLOCK: already holding mutex!
    return z.modify_focus(/*...*/);
});

// CORRECT - pure transformation
session = session.apply_([](Z z) {
    return z.modify_focus(/*...*/);
});
```

Document this in method comments:
```cpp
// IMPORTANT: Op must be pure w.r.t. the facade (no reentrant facade calls)
template<class Op>
ImmerZipper apply_(Op&& op) const { /*...*/ }
```

### Session Alias for Clarity

Add type alias to emphasize session semantics:

```cpp
// In zipper.hpp or facade header
template<typename Node>
using IZSession = ImmerZipper<Node>;

// Usage in examples
IZSession<MyNode> session = IZSession<MyNode>::from_root(root);
auto shared_session = session.share();     // Same SharedState
auto isolated = session.fork_session();    // New SharedState
auto value = session.fork_value();         // Pure Zipper value
```

### Deep Nesting Escape Hatch

For trees with 100k+ depth, document the GC memory policy:

```cpp
// In docs/facade_usage.md - add section
## Handling Deep Trees

For extremely deep trees (>100k depth), default refcounting can cause
stack overflow during destruction. Use GC memory policy:

```cpp
using memory_policy = immer::gc_heap_policy<immer::gc_transience_policy>;
using deep_vector = immer::vector<T, memory_policy>;

struct DeepNode {
    deep_vector<immer::box<DeepNode>> children_;
    // ...
};
```

---

## Implementation Checklist

### Phase 1: Core Changes
- [ ] Remove SubscriptionHandle class from facade
- [ ] Remove subscribe() method from facade
- [ ] Remove #include <thread> from facade
- [ ] Update state_changed comment in facade
- [ ] Remove change_listeners_ from ConcurrentZipper
- [ ] Remove listeners_mutex_ from ConcurrentZipper
- [ ] Remove notify_listeners() from ConcurrentZipper
- [ ] Remove add_listener() from ConcurrentZipper
- [ ] Remove remove_listener() from ConcurrentZipper
- [ ] Remove all 7 notify_listeners() calls
- [ ] Decide on ConcurrentZipper CV (remove entirely OR add notify_all in update)
- [ ] Implement improved is_same_state() with structural equality

### Phase 2: Test Updates
- [ ] Remove SubscribeReceivesChanges test from test_fixes.cpp
- [ ] Add WaitForChangeDetectsModifications test
- [ ] Remove SubscribeToChanges from test_session_semantics.cpp
- [ ] Add VersionTrackingAcrossOperations test
- [ ] Add NoOpStructuralEqualityDoesntBumpVersion test
- [ ] Add ForkSessionIsolation test
- [ ] Add WaitForChangeWakesOnce test
- [ ] Remove subscription compile test

### Phase 3: Documentation
- [ ] Update docs/session-handle.md observation section
- [ ] Update docs/facade_usage.md with RPP examples
- [ ] Add "Working with Values" sidebar
- [ ] Replace all "subscribe" examples with RPP adapters
- [ ] Emphasize "session" terminology throughout
- [ ] Document reentrancy rule for apply_
- [ ] Add deep nesting GC policy note
- [ ] Remove subscription examples from all docs
- [ ] Add migration guide section

### Phase 4: Validation
- [ ] All tests pass
- [ ] No references to subscribe() remain
- [ ] No references to SubscriptionHandle remain
- [ ] Structural equality no-op detection works
- [ ] ConcurrentZipper CV decision implemented consistently
- [ ] Example code compiles with RPP integration
- [ ] Performance benchmarks show improvement
- [ ] Reentrancy documented and tested

---

## Conclusion

This simplification aligns ImmerZipper perfectly with its role in the RemuxCPP/ReactiveRuntime stack:

1. **ImmerZipper** provides the immutable, persistent zipper substrate with O(1) operations
2. **RPP** handles all reactive patterns and streaming orchestration  
3. **RemuxCPP** uses both to implement grammar-driven parsing with KPN determinism
4. **ReactiveRuntime** leverages all three for its innovation plays

By removing subscriptions from ImmerZipper, we:
- Eliminate 170+ lines of complex threading code
- Remove architectural redundancy with RPP
- Enable better performance through RPP's optimizations
- Create cleaner, more maintainable boundaries
- Preserve all capabilities needed for the innovation plays

The result is a focused, efficient, and architecturally sound library that excels at its core purpose: providing an immutable zipper with structural sharing for deterministic parse state management.