# ImmerZipper Session Handle Architecture

## Executive Summary

`ImmerZipper` is a **shared mutable session handle**, not a pure immutable data structure. This is an intentional design choice optimized for reactive runtime systems like RemuxCPP where multiple actors need to observe and modify a shared parse state safely and efficiently.

**Key Principle**: Immutability lives at the core `Zipper` level; the facade provides a thread-safe shared session for live state management.

## Architectural Rationale

### Why Shared Session Semantics?

RemuxCPP/ReactiveRuntime requires:
1. **Single live state** that parser loop, UI, and tools can read/write safely
2. **Observable changes** via version tracking
3. **Branching/counterfactuals** without polluting live state
4. **Integrated history/snapshots** for time-travel and persistence
5. **Thread-safe concurrent access** from multiple actors

A pure immutable facade would require external coordination of these concerns. The shared session design integrates them coherently.

### Design Layers

```
┌─────────────────────────────────────┐
│     ImmerZipper (Session Handle)    │ ← Shared mutable session
├─────────────────────────────────────┤
│   SharedState (via shared_ptr)      │ ← All copies share this
├─────────────────────────────────────┤
│     ConcurrentZipper wrapping       │ ← Thread-safe access
├─────────────────────────────────────┤
│    Core Zipper (Immutable Values)   │ ← True persistence here
└─────────────────────────────────────┘
```

## The Five Surgical Fixes (UPDATE: Some Implemented)

### 1. Fix `focus()` Dangling Reference ✅ IMPLEMENTED

**Problem**: Returning `const node_type&` from temporary read causes undefined behavior.

**Solution**: Already provides handle and value methods:

```cpp
// Safe handle access (preserves structural sharing)
handle focus_handle() const {
  std::lock_guard<std::mutex> lock(state_->state_mutex);
  return state_->atomic->read().value.focus_handle();
}

// Value copy for safety when needed
node_type focus_value() const {
  std::lock_guard<std::mutex> lock(state_->state_mutex);
  return state_->atomic->read().value.focus(); // returns by value
}

// Remove dangerous reference-returning focus()
// const node_type& focus() const; // REMOVED
```

### 2. Add Isolation Methods ✅ IMPLEMENTED

**Problem**: No way to get independent copies for counterfactuals.

**Solution**: Already provides both value and session forking:

```cpp
// Get immutable value for pure computation
Z fork_value() const {
  std::lock_guard<std::mutex> lock(state_->state_mutex);
  return state_->atomic->read().value; // copy of persistent zipper
}

// Create independent session (new SharedState)
ImmerZipper fork_session() const {
  std::lock_guard<std::mutex> lock(state_->state_mutex);
  auto z = state_->atomic->read().value;
  size_t hist_size = state_->history.capacity();
  return ImmerZipper{z, hist_size}; // fresh SharedState
}

// Explicit shared handle (documents intent)
ImmerZipper share() const {
  return *this; // same SharedState, clear semantics
}
```

### 3. Fix `best_of` to Use Values ✅ IMPLEMENTED

**Problem**: Candidates mutate shared state, defeating isolation.

**Solution**: Already generates and scores on values, commits winner atomically:

```cpp
template<typename Gen, typename Score>
ImmerZipper best_of(Gen&& gen, Score&& score) const {
  // Work on immutable values
  auto base = fork_value();
  std::vector<Z> candidates = gen(base);
  candidates.insert(candidates.begin(), base);
  
  // Find best candidate
  const Z* best = &candidates.front();
  double best_score = score(*best);
  for (const auto& candidate : candidates) {
    double s = score(candidate);
    if (s > best_score) {
      best = &candidate;
      best_score = s;
    }
  }
  
  // Atomically commit winner
  return apply_([&](Z) { return *best; });
}
```

### 4. Fix `wait_for_change` Polling ⚠️ NEEDS VERIFICATION

**Problem**: Inefficient 1ms polling instead of using condition variable.

**Solution**: Should use predicate wait properly:

```cpp
template<typename Duration>
std::optional<Z> wait_for_change(uint64_t last_version, Duration timeout) const {
  std::unique_lock<std::mutex> lock(state_->state_mutex);
  
  // Predicate-based wait (no polling)
  bool changed = state_->state_changed.wait_for(
    lock, timeout, 
    [&]{ return state_->version.load() != last_version; }
  );
  
  if (!changed) return std::nullopt;
  return state_->atomic->read().value;
}
```

### 5. Template `apply_` for Performance ✅ IMPLEMENTED

**Problem**: `std::function` overhead on hot path.

**Solution**: Already implemented as template:

```cpp
template<class Op>
ImmerZipper apply_(Op&& op) const {
  ImmerZipper result{*this};
  Z new_z;
  
  {
    std::lock_guard<std::mutex> lock(result.state_->state_mutex);
    
    // Apply operation
    result.state_->atomic->update([&](Z z){
      new_z = std::invoke(op, std::move(z));
      return new_z;
    });
    
    // Update shared state
    result.state_->branches[result.state_->current_branch] = new_z;
    result.state_->history.push(new_z);
    result.state_->version.fetch_add(1, std::memory_order_relaxed);
  }
  
  // Notify after unlock
  result.state_->state_changed.notify_all();
  return result;
}
```

## API Semantics

### Shared Session Operations

All navigation and modification methods:
- **Mutate the shared state** that all handles observe
- **Return a new facade value** for fluent chaining
- **Are thread-safe** via internal locking
- **Push to shared history** after changes

```cpp
auto session1 = ImmerZipper::from_root(root);
auto session2 = session1;  // SHARES same state
session2 = session2.down().modify_focus(...);
// session1 now observes the changes made via session2!
```

### Isolation Operations

For independent computation:

```cpp
// Pure value computation
auto value = session.fork_value();
// value is immutable Z, changes don't affect session

// Independent session
auto isolated = session.fork_session();
isolated = isolated.modify_focus(...);
// session is unaffected by isolated's changes
```

## Testing Requirements

### 1. Aliasing Semantics Test
```cpp
void test_shared_session_semantics() {
  auto s1 = ImmerZipper::from_root(root);
  auto s2 = s1;  // Share handle
  
  s2 = s2.down().modify_focus([](auto n) { return modified(n); });
  
  // Both observe the change
  assert(s1.focus_value() == s2.focus_value());
  assert(s1.version() == s2.version());
}
```

### 2. Fork Isolation Test
```cpp
void test_fork_isolation() {
  auto s1 = ImmerZipper::from_root(root);
  
  // Value fork
  auto v = s1.fork_value();
  auto v2 = v.down().modify_focus(...);  // Returns new value
  assert(s1.focus_value() == original);   // s1 unchanged
  
  // Session fork
  auto s2 = s1.fork_session();
  s2 = s2.modify_focus(...);
  assert(s1.focus_value() == original);   // s1 unchanged
}
```

### 3. No Dangling References Test
```cpp
void test_no_dangling() {
  auto session = ImmerZipper::from_root(root);
  
  auto h = session.focus_handle();
  auto v = session.focus_value();
  
  session = session.down().modify_focus(...);
  
  // Previous captures remain valid
  assert(dereference(h) == original);  // handle still valid
  assert(v == original);                // value unchanged
}
```

### 4. Wait/Notify Test
```cpp
void test_concurrent_wait_notify() {
  auto session = ImmerZipper::from_root(root);
  auto v1 = session.version();
  
  std::thread writer([session]() mutable {
    std::this_thread::sleep_for(10ms);
    session = session.modify_focus(...);
  });
  
  auto result = session.wait_for_change(v1, 100ms);
  assert(result.has_value());
  assert(result->version() > v1);
  
  writer.join();
}
```

### 5. Best-of Value Isolation Test
```cpp
void test_best_of_isolation() {
  auto session = ImmerZipper::from_root(root);
  auto original = session.focus_value();
  
  auto best = session.best_of(
    [](Z base) {
      std::vector<Z> candidates;
      candidates.push_back(base.modify_focus(option1));
      candidates.push_back(base.modify_focus(option2));
      return candidates;
    },
    [](const Z& z) { return score(z); }
  );
  
  // Session updated to best option
  assert(best.focus_value() != original);
  // History has exactly one new entry
  assert(best.history_index() == session.history_index() + 1);
}
```

## Integration with RemuxCPP/ReactiveRuntime

### Typical Usage Pattern

```cpp
class ReactiveParser {
  ImmerZipper session_;  // Shared session handle
  
public:
  void on_token(Token t) {
    // Multiple actors can safely update
    session_ = session_.apply_([t](Z z) {
      return process_token(z, t);
    });
  }
  
  uint64_t version() const {
    // Get current version for change detection
    return session_.version();
  }
  
  void try_alternatives() {
    // Counterfactual exploration
    session_ = session_.best_of(
      generate_alternatives,
      score_alternative
    );
  }
  
  void checkpoint() {
    // Snapshot for time-travel
    auto snap = session_.snapshot("checkpoint");
  }
};
```

### Session Lifecycle

1. **Creation**: `ImmerZipper::from_root(initial)`
2. **Sharing**: Copy handle to share session
3. **Isolation**: `fork_value()` or `fork_session()` for independent work
4. **Observation**: `version()` for polling, `wait_for_change()` for blocking
5. **Persistence**: `save()` / `load()` for session continuity (when serialization enabled)

## Performance Considerations

- **Shared state lock**: Single mutex protects all operations
- **Structural sharing**: Core zipper preserves memory efficiency
- **Template apply_**: Avoids std::function overhead
- **Condition variable waits**: No polling overhead
- **History filtering**: Consider no-op detection to avoid history spam

## Migration Notes

If migrating from pure value expectations:

```cpp
// Old (expecting value semantics)
auto z2 = z1;
z2.modify(...);  // Expected: z1 unchanged

// New (session semantics)
auto z2 = z1.fork_session();  // Explicit isolation
z2.modify(...);  // Now z1 is unchanged

// Or work with values
auto v = z1.fork_value();
auto v2 = modify(v);  // Pure transformation
z1 = z1.apply_([v2](auto) { return v2; });  // Commit
```

## Summary

`ImmerZipper` is a **shared mutable session handle** by design, optimized for reactive runtime systems. It provides:

- **Thread-safe shared state** for multiple actors
- **Observable changes** via version tracking only (subscriptions removed)
- **Isolation options** via fork_value/fork_session
- **Integrated history/snapshots** for time-travel
- **Immutable core** via underlying Zipper values

This design enables the "single handle with all features" DX while maintaining immutability guarantees at the value level where they matter for correctness and reasoning.